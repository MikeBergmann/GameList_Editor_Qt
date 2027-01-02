#include "SnapshotSource.h"

#include "PathUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

bool isDiscDescription( const QString& aPath )
{
   const QString suffix = QFileInfo( aPath ).suffix().toLower();
   return suffix == QLatin1String( "cue" ) || suffix == QLatin1String( "m3u" ) ||
          suffix == QLatin1String( "gdi" );
}

}  // namespace

Result<std::shared_ptr<SnapshotSource>> SnapshotSource::open( const SystemSnapshot& aSnapshot,
                                                              const Fetcher& aFetch )
{
   std::shared_ptr<SnapshotSource> source( new SnapshotSource );
   if ( !source->FDir.isValid() )
      return Error{ QStringLiteral( "Cannot make a temporary folder." ) };

   const QString root = source->FDir.path();
   const QString romDir = root + QStringLiteral( "/roms" );
   const QString mediaDir = root + QStringLiteral( "/media" );
   const QString gamelist = root + QStringLiteral( "/gamelist/gamelist.xml" );

   source->FSnapshot = aSnapshot;
   source->FFetch = aFetch;
   const bool ownMediaDir = aSnapshot.layout != SystemLayout::Legacy;
   source->FSystem = { aSnapshot.folderName, aSnapshot.kind, gamelist, romDir,
                       ownMediaDir ? mediaDir : QString() };
   source->FSystem.layout = aSnapshot.layout;
   source->FSystem.romMap = { aSnapshot.romDevice, romDir };

   if ( !QDir().mkpath( QFileInfo( gamelist ).path() ) )
      return Error{ QStringLiteral( "Cannot make a temporary folder." ) };
   if ( const Result<> written = writeFileAtomically( gamelist, aSnapshot.gamelist ); !written )
      return written;
   source->FFoldsCase = volumeFoldsCase( gamelist );

   for ( int i = 0; i < aSnapshot.files.size(); ++i ) {
      const SnapshotFile& file = aSnapshot.files.at( i );
      const QString base = file.kind != SnapshotFile::Rom && ownMediaDir ? mediaDir : romDir;
      const QString path = QDir::cleanPath( base + QLatin1Char( '/' ) + file.path );
      if ( !isInsideDir( base, path ) )
         continue;  // a master path that climbs out of its folder is never mirrored

      if ( !QDir().mkpath( QFileInfo( path ).path() ) )
         return Error{ QStringLiteral( "Cannot make a temporary folder." ) };
      if ( const Result<> made = writeFileAtomically( path, QByteArray() ); !made )
         return made;
      source->FIndex.insert( fileKey( path, source->FFoldsCase ), i );

      if ( file.kind == SnapshotFile::Rom && isDiscDescription( path ) ) {
         if ( const Result<> fetched = aFetch( i, path ); !fetched )
            return fetched;
      }
   }
   return source;
}

int SnapshotSource::indexOf( const QString& aPath ) const
{
   return FIndex.value( fileKey( QDir::cleanPath( aPath ), FFoldsCase ), -1 );
}

qint64 SnapshotSource::size( const QString& aPath ) const
{
   const int index = indexOf( aPath );
   return index < 0 ? 0 : FSnapshot.files.at( index ).size;
}

QString SnapshotSource::md5( const QString& aPath ) const
{
   const int index = indexOf( aPath );
   return index < 0 ? QString() : FSnapshot.files.at( index ).md5;
}

Result<QString> SnapshotSource::materialize( const QString& aPath )
{
   const int index = indexOf( aPath );
   if ( index < 0 )
      return Error{ QStringLiteral( "%1 is not in the master's snapshot." ).arg( aPath ) };

   const QString key = fileKey( QDir::cleanPath( aPath ), FFoldsCase );
   if ( FFetched.contains( key ) )
      return FFetched.value( key );

   // A folder per download keeps the file name, which the progress text shows.
   const QString destination = FDir.filePath(
      QStringLiteral( "fetch/%1/%2" ).arg( index ).arg( QFileInfo( aPath ).fileName() ) );
   if ( !QDir().mkpath( QFileInfo( destination ).path() ) )
      return Error{ QStringLiteral( "Cannot make a temporary folder." ) };

   if ( const Result<> fetched = FFetch( index, destination ); !fetched ) {
      QFile::remove( destination );
      return fetched;
   }
   FFetched.insert( key, destination );
   return destination;
}

void SnapshotSource::release( const QString& aPath )
{
   const QString key = fileKey( QDir::cleanPath( aPath ), FFoldsCase );
   if ( const QString destination = FFetched.take( key ); !destination.isEmpty() )
      QFile::remove( destination );
}
