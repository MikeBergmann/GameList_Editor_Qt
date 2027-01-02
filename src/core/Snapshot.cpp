#include "Snapshot.h"

#include "Gamelist.h"
#include "LaunchBoxLibrary.h"
#include "PathUtil.h"
#include "RomFiles.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace {

const QString Cst_KeyFolder = QStringLiteral( "folder" );
const QString Cst_KeyKind = QStringLiteral( "kind" );
const QString Cst_KeyEsde = QStringLiteral( "esde" );  // what version 1 reads instead of layout
const QString Cst_KeyLayout = QStringLiteral( "layout" );
const QString Cst_KeyRomDevice = QStringLiteral( "romDevice" );
const QString Cst_KeyGamelist = QStringLiteral( "gamelist" );
const QString Cst_KeyFiles = QStringLiteral( "files" );
const QString Cst_KeyPath = QStringLiteral( "path" );
const QString Cst_KeySize = QStringLiteral( "size" );
const QString Cst_KeyMd5 = QStringLiteral( "md5" );

QString baseDirOf( const SystemEntry& aSystem, SnapshotFile::Kind aKind )
{
   return aKind != SnapshotFile::Rom && aSystem.layout != SystemLayout::Legacy
             ? aSystem.mediaDir
             : romDirOf( aSystem );
}

}  // namespace

QByteArray SystemSnapshot::toJson() const
{
   QJsonArray list;
   for ( const SnapshotFile& file : files ) {
      list.append( QJsonObject{ { Cst_KeyKind, static_cast<int>( file.kind ) },
                                { Cst_KeyPath, file.path },
                                { Cst_KeySize, file.size },
                                { Cst_KeyMd5, file.md5 } } );
   }
   return QJsonDocument( QJsonObject{ { Cst_KeyFolder, folderName },
                                      { Cst_KeyKind, static_cast<int>( kind ) },
                                      { Cst_KeyEsde, layout == SystemLayout::Esde },
                                      { Cst_KeyLayout, static_cast<int>( layout ) },
                                      { Cst_KeyRomDevice, romDevice },
                                      { Cst_KeyGamelist, QString::fromUtf8( gamelist ) },
                                      { Cst_KeyFiles, list } } )
      .toJson( QJsonDocument::Compact );
}

Result<SystemSnapshot> SystemSnapshot::fromJson( const QByteArray& aJson )
{
   const QJsonDocument document = QJsonDocument::fromJson( aJson );
   if ( !document.isObject() )
      return Error{ QStringLiteral( "The snapshot is not valid." ) };

   const QJsonObject object = document.object();
   if ( !object.value( Cst_KeyFiles ).isArray() || !object.value( Cst_KeyGamelist ).isString() )
      return Error{ QStringLiteral( "The snapshot is incomplete." ) };

   SystemSnapshot snapshot;
   snapshot.folderName = object.value( Cst_KeyFolder ).toString();
   if ( !isSafeFolderName( snapshot.folderName ) )
      return Error{ QStringLiteral(
         "The snapshot names a system folder that is not a plain folder name." ) };
   snapshot.kind = systemKindFromIndex( object.value( Cst_KeyKind ).toInt( skOther ) );
   const SystemLayout old =
      object.value( Cst_KeyEsde ).toBool() ? SystemLayout::Esde : SystemLayout::Legacy;
   const int layout = object.value( Cst_KeyLayout ).toInt( static_cast<int>( old ) );
   if ( layout < 0 || layout > static_cast<int>( SystemLayout::LaunchBox ) )
      return Error{ QStringLiteral(
         "The snapshot is of a kind of library this version does not know." ) };
   snapshot.layout = static_cast<SystemLayout>( layout );
   snapshot.romDevice = object.value( Cst_KeyRomDevice ).toString();
   snapshot.gamelist = object.value( Cst_KeyGamelist ).toString().toUtf8();

   for ( const QJsonValue& value : object.value( Cst_KeyFiles ).toArray() ) {
      const QJsonObject entry = value.toObject();
      const int kind = entry.value( Cst_KeyKind ).toInt( -1 );
      const QString path = entry.value( Cst_KeyPath ).toString();
      if ( kind < SnapshotFile::Rom || kind > SnapshotFile::Video || path.isEmpty() )
         return Error{ QStringLiteral( "The snapshot lists a file it cannot describe." ) };
      snapshot.files.append( { static_cast<SnapshotFile::Kind>( kind ), path,
                               static_cast<qint64>( entry.value( Cst_KeySize ).toDouble() ),
                               entry.value( Cst_KeyMd5 ).toString() } );
   }
   return snapshot;
}

Result<SystemSnapshot> buildSnapshot( const SystemEntry& aSystem, bool aHashRoms,
                                      const std::function<bool()>& aKeepGoing )
{
   Gamelist list;
   if ( const Result<> loaded = list.load( aSystem, true ); !loaded )
      return loaded;

   QFile gamelistFile( aSystem.gamelistPath );
   if ( !gamelistFile.open( QIODevice::ReadOnly ) )
      return Error{ QStringLiteral( "Cannot read %1." ).arg( aSystem.gamelistPath ) };

   SystemSnapshot snapshot;
   snapshot.folderName = aSystem.folderName;
   snapshot.kind = aSystem.kind;
   snapshot.layout = aSystem.layout;
   // The mapping may name this folder itself, and it maps only what lies below.
   if ( aSystem.layout == SystemLayout::LaunchBox )
      snapshot.romDevice =
         toDevicePath( aSystem.romMap, romDirOf( aSystem ) + QLatin1Char( '/' ) ).chopped( 1 );
   snapshot.gamelist = gamelistFile.readAll();

   QSet<QString> seen;
   bool canceled = false;
   const bool foldsCase = list.foldsCase();
   const auto add = [&]( SnapshotFile::Kind aKind, const QString& aPhysical ) {
      if ( canceled || ( aKeepGoing && !aKeepGoing() ) ) {
         canceled = true;
         return;
      }
      const QFileInfo info( aPhysical );
      const QString key = fileKey( aPhysical, foldsCase );
      if ( !info.isFile() || seen.contains( key ) )
         return;
      seen.insert( key );
      const QString relative = QDir( baseDirOf( aSystem, aKind ) ).relativeFilePath( aPhysical );
      const bool hash = aKind != SnapshotFile::Rom || aHashRoms;
      snapshot.files.append(
         { aKind, relative, info.size(),
           hash ? fileHash( aPhysical, QCryptographicHash::Md5 ) : QString() } );
   };

   for ( int i = 0; i < list.count(); ++i ) {
      const Game& game = list.at( i );
      if ( !game.isOrphan ) {
         for ( const QString& part : romParts( game.physicalRomPath ) )
            add( SnapshotFile::Rom, part );
      }
      if ( !game.missingImage )
         add( SnapshotFile::Image, game.physicalImagePath );
      if ( !game.missingVideo )
         add( SnapshotFile::Video, game.physicalVideoPath );
   }
   if ( canceled )
      return Error{ QStringLiteral( "Canceled." ) };
   return snapshot;
}

QString snapshotFilePath( const SystemEntry& aSystem, const SystemSnapshot& aSnapshot, int aIndex )
{
   if ( aIndex < 0 || aIndex >= aSnapshot.files.size() )
      return {};

   const SnapshotFile& file = aSnapshot.files.at( aIndex );
   const QString path = physicalPath( baseDirOf( aSystem, file.kind ), file.path );
   return QFileInfo( path ).isFile() ? path : QString();
}
