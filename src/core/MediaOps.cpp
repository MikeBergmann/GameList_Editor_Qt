#include "MediaOps.h"

#include "LaunchBoxLibrary.h"
#include "PathUtil.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QSet>
#include <QtEndian>

namespace {

// Media already on disk is looked for in the gamelist's own folder, then in these:
// ES writes ./media/..., older setups and ScummVM keep plain ./images.
const QStringList Cst_ImageSearchFolders = { QStringLiteral( "./media/images/" ),
                                             QStringLiteral( "./images/" ) };
const QStringList Cst_VideoSearchFolders = { QStringLiteral( "./media/videos/" ),
                                             QStringLiteral( "./videos/" ) };

// What scrapers append to the ROM name, in order of preference: the plain name first.
const QStringList Cst_ImageStems = { QString(), Cst_ImageDash };
const QStringList Cst_VideoStems = { QString(), Cst_VideoDash };
// LaunchBox numbers the files of games with the same title.
const QStringList Cst_LaunchBoxStems = { QString(), QStringLiteral( "-01" ) };

// Kind of file by MIME type, so no extension list to keep.
const QString Cst_ImageMime = QStringLiteral( "image/" );
const QString Cst_VideoMime = QStringLiteral( "video/" );

// The files of aDir whose MIME type starts with aMimePrefix, by lower-cased name
// without the extension ("x.scummvm.png" is "x.scummvm") -> the real name. Judged
// by file name alone: nothing is opened. Of several files with the same name
// (Sonic.png, Sonic.jpg) the first in name order wins.
QHash<QString, QString> mediaIndex( const QDir& aDir, const QString& aMimePrefix )
{
   const QMimeDatabase mimes;
   QHash<QString, QString> index;
   for ( const QString& name : aDir.entryList( QDir::Files ) ) {
      if ( !mimes.mimeTypeForFile( name, QMimeDatabase::MatchExtension )
               .name()
               .startsWith( aMimePrefix ) )
         continue;

      const QString key = QFileInfo( name ).completeBaseName().toLower();
      if ( !index.contains( key ) )
         index.insert( key, name );
   }
   return index;
}

// The file name for the first base+stem that aIndex holds, or empty.
QString findMedia( const QHash<QString, QString>& aIndex, const QStringList& aBases,
                   const QStringList& aStems )
{
   for ( const QString& base : aBases ) {
      for ( const QString& stem : aStems ) {
         const QString name = aIndex.value( base + stem );
         if ( !name.isEmpty() )
            return name;
      }
   }
   return {};
}

}  // namespace

QVector<int> orphanIndexes( const Gamelist& aList )
{
   QVector<int> found;
   for ( int index = 0; index < aList.count(); ++index ) {
      if ( aList.at( index ).isOrphan )
         found.append( index );
   }
   return found;
}

QVector<int> duplicateIndexes( const Gamelist& aList )
{
   QHash<QString, QStringList> seen;
   QVector<int> found;
   for ( int index = 0; index < aList.count(); ++index ) {
      const QString& path = aList.at( index ).physicalRomPath;
      if ( path.isEmpty() )
         continue;

      QStringList& bucket = seen[QFileInfo( path ).fileName().toLower()];
      const bool repeated =
         std::any_of( bucket.cbegin(), bucket.cend(), [&]( const QString& aSeen ) {
            return sameFileOnDisk( aSeen, path, aList.foldsCase() );
         } );
      if ( repeated )
         found.append( index );
      else
         bucket.append( path );
   }
   return found;
}

QStringList unlistedRoms( const Gamelist& aList )
{
   QSet<QString> listed;
   for ( int index = 0; index < aList.count(); ++index ) {
      if ( !aList.at( index ).physicalRomPath.isEmpty() )
         listed.insert( fileKey( aList.at( index ).physicalRomPath, aList.foldsCase() ) );
      for ( const QString& variant : aList.at( index ).variantRoms )
         listed.insert( fileKey( variant, aList.foldsCase() ) );
   }

   // Media is not a ROM: skip the folders the gamelist keeps its art in (when
   // they are subfolders at all) and the usual non-ROM extensions.
   QSet<QString> mediaDirs;
   for ( const QString& folder : { aList.imageFolder(), aList.videoFolder() } ) {
      const QString top = QDir::cleanPath( folder ).split( QLatin1Char( '/' ) ).value( 0 );
      if ( !top.isEmpty() && top != QLatin1String( "." ) )
         mediaDirs.insert( top.toLower() );
   }

   // Limitation: a denylist, since the per-system ROM extensions live in
   // EmulationStation's config, not here. A stray odd file shows up in the
   // list and gets unticked; Browse covers anything this hides.
   static const QSet<QString> notRoms = {
      QStringLiteral( "xml" ), QStringLiteral( "txt" ),   QStringLiteral( "png" ),
      QStringLiteral( "jpg" ), QStringLiteral( "jpeg" ),  QStringLiteral( "gif" ),
      QStringLiteral( "bmp" ), QStringLiteral( "mp4" ),   QStringLiteral( "avi" ),
      QStringLiteral( "mkv" ), QStringLiteral( "pdf" ),   QStringLiteral( "srm" ),
      QStringLiteral( "sav" ), QStringLiteral( "state" ), QStringLiteral( "cfg" ),
      QStringLiteral( "ini" ), QStringLiteral( "nfo" ),   QStringLiteral( "bak" ),
   };

   const QDir systemDir( aList.romDir() );
   QStringList found;
   QStringList pending{ aList.romDir() };
   while ( !pending.isEmpty() ) {
      for ( const QFileInfo& info :
            QDir( pending.takeLast() )
               .entryInfoList( QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot ) ) {
         const QString path = info.filePath();
         const QString suffix = info.suffix().toLower();
         const QString relative = systemDir.relativeFilePath( path );

         if ( notRoms.contains( suffix ) ||
              mediaDirs.contains( relative.section( QLatin1Char( '/' ), 0, 0 ).toLower() ) )
            continue;

         // Limitation: a folder named like a file ("dig.scummvm") is one ROM, any other is
         // entered. Without ES's extension list "Vol.2" looks like one too; untick it.
         if ( info.isDir() && ( suffix.isEmpty() || suffix.contains( QLatin1Char( ' ' ) ) ) ) {
            if ( !info.isSymLink() )
               pending << path;
            continue;
         }

         if ( !listed.contains( fileKey( path, aList.foldsCase() ) ) )
            found << path;
      }
   }

   found.sort( Qt::CaseInsensitive );
   return found;
}

QStringList gamelistBackups( const Gamelist& aList )
{
   const QFileInfo gamelist( aList.system().gamelistPath );
   QStringList found = gamelist.dir().entryList( { Gamelist::backupFilter( gamelist.fileName() ) },
                                                 QDir::Files, QDir::Name | QDir::Reversed );
   for ( QString& name : found )
      name = gamelist.dir().filePath( name );
   return found;
}

Result<int> deleteOldBackups( const Gamelist& aList, int aKeep )
{
   const QStringList backups = gamelistBackups( aList );
   int removed = 0;
   QStringList stuck;
   for ( int index = std::max( aKeep, 0 ); index < backups.size(); ++index ) {
      if ( discardFile( backups.at( index ) ) )
         ++removed;
      else
         stuck << backups.at( index );
   }

   if ( !stuck.isEmpty() )
      return Error{
         QStringLiteral( "Could not delete:\n%1" ).arg( stuck.join( QLatin1Char( '\n' ) ) )
      };
   return removed;
}

QString mediaActionNotice( const Gamelist& aList, bool aRename )
{
   if ( aList.conventionalMedia() )
      return QStringLiteral(
         "ES-DE finds media by the ROM's name, so there is nothing to do here." );
   if ( aRename && aList.system().layout == SystemLayout::LaunchBox )
      return QStringLiteral(
         "LaunchBox names media after the game's title, so there is nothing to do here." );
   return {};
}

QVector<MediaLink> unlinkedMedia( const Gamelist& aList )
{
   const bool launchBox = aList.system().layout == SystemLayout::LaunchBox;

   struct Kind
   {
      bool isImage;
      const QString& mime;
      QStringList folders;  // the gamelist's own first, then the usual ones
      const QStringList& stems;
   };
   const Kind kinds[] = {
      { true, Cst_ImageMime, QStringList( aList.imageFolder() ) + Cst_ImageSearchFolders,
        launchBox ? Cst_LaunchBoxStems : Cst_ImageStems },
      { false, Cst_VideoMime, QStringList( aList.videoFolder() ) + Cst_VideoSearchFolders,
        launchBox ? Cst_LaunchBoxStems : Cst_VideoStems },
   };

   QVector<MediaLink> found;
   for ( const Kind& kind : kinds ) {
      // One index per folder: the match is case-blind but the link keeps the
      // file's real case, which a case-sensitive FS needs.
      struct Folder
      {
         QDir dir;
         QHash<QString, QString> index;
      };
      QVector<Folder> folders;
      QStringList seen;
      for ( const QString& link : kind.folders ) {
         // An empty folder (a link with no '/') would be QDir(""): the working directory.
         const QString path = physicalPath( aList.mediaBaseDir(), link );
         if ( path.isEmpty() || seen.contains( path ) )
            continue;
         seen << path;

         Folder folder{ QDir( path ), {} };
         folder.index = mediaIndex( folder.dir, kind.mime );
         if ( !folder.index.isEmpty() )
            folders.append( folder );
      }
      if ( folders.isEmpty() )
         continue;

      for ( int index = 0; index < aList.count(); ++index ) {
         const Game& game = aList.at( index );
         if ( !( kind.isImage ? game.missingImage : game.missingVideo ) || game.romPath.isEmpty() )
            continue;

         // "Sonic" for Sonic.zip, and "Sonic.zip" itself: ES names the media of a
         // ScummVM "game" folder, wetlands-us.scummvm, after the whole name.
         QStringList bases = { game.romNameWoExt().toLower(), game.romName().toLower() };
         if ( launchBox && !game.name.isEmpty() )
            bases.prepend( launchBoxFileName( game.name ).toLower() );
         for ( const Folder& folder : folders ) {
            const QString name = findMedia( folder.index, bases, kind.stems );
            if ( !name.isEmpty() ) {
               found.append( { index, kind.isImage, folder.dir.filePath( name ) } );
               break;
            }
         }
      }
   }

   return found;
}

QVector<MediaRename> misnamedMedia( const Gamelist& aList, bool aStrict )
{
   QVector<MediaRename> found;
   QSet<QString> claimed;  // lower-cased new paths, so two games cannot take one name

   for ( int index = 0; index < aList.count(); ++index ) {
      const Game& game = aList.at( index );
      if ( game.romPath.isEmpty() )
         continue;

      for ( const bool isImage : { true, false } ) {
         if ( isImage ? game.missingImage : game.missingVideo )
            continue;

         const QString path = isImage ? game.physicalImagePath : game.physicalVideoPath;
         const QFileInfo info( path );
         const QString stem = info.completeBaseName();

         bool named = false;
         const QStringList lenient = isImage ? Cst_ImageStems : Cst_VideoStems;
         for ( const QString& base : { game.romNameWoExt(), game.romName() } ) {
            for ( const QString& suffix : aStrict ? QStringList( QString() ) : lenient )
               named = named || stem == base + suffix;
         }
         if ( named )
            continue;

         MediaRename rename{ index, isImage, path, {}, {} };
         rename.newPath = info.dir().filePath(
            info.suffix().isEmpty() ? game.romNameWoExt()
                                    : game.romNameWoExt() + QLatin1Char( '.' ) + info.suffix() );

         // Limitation: a case-only rename on a case-folding filesystem is offered but
         // QFile::rename may refuse it; the whole batch then rolls back. Upgrade: two
         // steps through a temporary name.
         if ( aList.fileShared( index, path, isImage ) ) {
            rename.problem = QStringLiteral( "shared with another game" );
         } else if ( QFileInfo::exists( rename.newPath ) &&
                     QFileInfo( rename.newPath ).canonicalFilePath() != info.canonicalFilePath() ) {
            rename.problem = QStringLiteral( "a file with that name exists" );
         } else if ( claimed.contains( rename.newPath.toLower() ) ) {
            rename.problem = QStringLiteral( "another game is renamed to that name" );
         } else {
            claimed.insert( rename.newPath.toLower() );
         }

         found.append( rename );
      }
   }

   return found;
}

QVector<OversizedImage> oversizedImages( const Gamelist& aList, qint64 aMaxBytes )
{
   QVector<OversizedImage> found;
   QSet<QString> seen;

   for ( int index = 0; index < aList.count(); ++index ) {
      const QString& path = aList.at( index ).physicalImagePath;
      if ( path.isEmpty() || seen.contains( path ) )
         continue;
      seen.insert( path );

      const qint64 size = QFileInfo( path ).size();
      if ( size > aMaxBytes )
         found.append( { index, path, size } );
   }

   return found;
}

QString videoCodecName( const QString& aPath )
{
   struct Codec
   {
      const char* fourcc;
      const char* name;
   };
   static const Codec codecs[] = { { "av01", "AV1" },   { "hvc1", "H.265" }, { "hev1", "H.265" },
                                   { "avc1", "H.264" }, { "avc3", "H.264" }, { "vp09", "VP9" } };
   constexpr qint64 Cst_MaxMoov = 16 * 1024 * 1024;

   QFile file( aPath );
   if ( !file.open( QIODevice::ReadOnly ) )
      return {};

   // Limitation: MP4 / MOV only, and the sample-entry name only, not profile or level.
   while ( !file.atEnd() ) {
      const qint64 start = file.pos();
      const QByteArray head = file.read( 16 );
      if ( head.size() < 8 )
         break;

      qint64 size = qFromBigEndian<quint32>( head.constData() );
      qint64 headerLength = 8;
      if ( size == 1 && head.size() == 16 ) {
         size = static_cast<qint64>( qFromBigEndian<quint64>( head.constData() + 8 ) );
         headerLength = 16;
      } else if ( size == 0 ) {
         size = file.size() - start;
      }
      if ( size < headerLength )
         break;

      if ( head.mid( 4, 4 ) == "moov" ) {
         if ( size - headerLength > Cst_MaxMoov || !file.seek( start + headerLength ) )
            break;
         const QByteArray moov = file.read( size - headerLength );
         for ( const Codec& codec : codecs )
            if ( moov.contains( codec.fourcc ) )
               return QString::fromLatin1( codec.name );
         break;
      }
      if ( !file.seek( start + size ) )
         break;
   }
   return {};
}
