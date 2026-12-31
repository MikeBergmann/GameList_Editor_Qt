#include "PathUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>

#include <zlib.h>

namespace {
bool GTrashEnabled = true;
constexpr int Cst_ChunkSize = 64 * 1024;
}  // namespace

// Gamelist paths are relative to the system folder and start with "./", which
// cleanPath folds away. Always joined with '/', which Qt accepts on every platform.
QString physicalPath( const QString& aSystemDir, const QString& aRelative )
{
   if ( aRelative.isEmpty() )
      return {};

   return resolvePath( QDir::cleanPath( QDir( aSystemDir ).filePath( aRelative ) ) );
}

QString resolvePath( const QString& aPath )
{
   if ( aPath.isEmpty() || QFileInfo::exists( aPath ) )
      return aPath;

   QStringList parts = QDir::cleanPath( aPath ).split( QLatin1Char( '/' ) );
   if ( parts.isEmpty() )
      return aPath;

   // An absolute path splits with an empty first component; that one is "/".
   QString resolved = parts.takeFirst();
   if ( resolved.isEmpty() )
      resolved = QStringLiteral( "/" );
   // "C:" alone is the drive's current directory on Windows, not its root.
   else if ( resolved.size() == 2 && resolved.at( 1 ) == QLatin1Char( ':' ) )
      resolved += QLatin1Char( '/' );

   // Limitation: a miss re-lists the containing directory for each component, so a
   // ROM folder that is absent altogether costs one listing per game. That
   // only happens on the orphan path; cache listings per directory if it shows.
   for ( int index = 0; index < parts.size(); ++index ) {
      const QString& part = parts.at( index );
      QDir dir( resolved );
      if ( QFileInfo::exists( dir.filePath( part ) ) ) {
         resolved = dir.filePath( part );
         continue;
      }

      QString match;
      for ( const QString& name : dir.entryList( QDir::AllEntries | QDir::NoDotAndDotDot ) ) {
         if ( name.compare( part, Qt::CaseInsensitive ) == 0 ) {
            match = name;
            break;
         }
      }

      // Genuinely missing: keep the case found so far and the rest as written,
      // so a file about to be created lands in the existing "Media/", not a new
      // "media/". Still does not exist, so the caller still reports it.
      if ( match.isEmpty() )
         return dir.filePath( parts.mid( index ).join( QLatin1Char( '/' ) ) );

      resolved = dir.filePath( match );
   }

   return resolved;
}

bool discardFile( const QString& aPath )
{
   if ( GTrashEnabled && QFile::moveToTrash( aPath ) )
      return true;

   return QFile::remove( aPath );
}

QStringList discardFiles( const QStringList& aPaths )
{
   QStringList stuck;
   for ( const QString& path : aPaths ) {
      if ( !discardFile( path ) )
         stuck << path;
   }
   return stuck;
}

void setTrashEnabled( bool aEnabled )
{
   GTrashEnabled = aEnabled;
}

Result<> writeFileAtomically( const QString& aPath, const QByteArray& aContent )
{
   QSaveFile file( aPath );
   if ( !file.open( QIODevice::WriteOnly ) || file.write( aContent ) != aContent.size() ||
        !file.commit() )
      return Error{ QStringLiteral( "Cannot write %1: %2" ).arg( aPath, file.errorString() ) };

   return {};
}

Result<QString> swapIn( const QString& aStaged, const QString& aTarget )
{
   QString backup;

   if ( QFileInfo( aTarget ).isDir() ) {
      QFile::remove( aStaged );
      return Error{ QStringLiteral( "Cannot replace %1: it is a folder." ).arg( aTarget ) };
   }

   if ( QFileInfo::exists( aTarget ) ) {
      backup = aTarget + QStringLiteral( ".gle-bak" );
      QFile::remove( backup );
      if ( !QFile::rename( aTarget, backup ) ) {
         QFile::remove( aStaged );
         return Error{ QStringLiteral( "Cannot replace %1." ).arg( aTarget ) };
      }
   }

   if ( !QFile::rename( aStaged, aTarget ) ) {
      QFile::remove( aStaged );
      if ( !backup.isEmpty() && !QFile::rename( backup, aTarget ) )
         return Error{
            QStringLiteral( "Cannot write %1; the original is kept as %2." ).arg( aTarget, backup )
         };
      return Error{ QStringLiteral( "Cannot write %1." ).arg( aTarget ) };
   }

   return backup;
}

Result<QString> stageAndSwap( const QString& aTarget, const QString& aFailure,
                              const std::function<bool( const QString& )>& aWrite )
{
   const QString staged = aTarget + QStringLiteral( ".gle-new" );
   QFile::remove( staged );
   if ( !aWrite( staged ) ) {
      QFile::remove( staged );
      return Error{ aFailure };
   }

   return swapIn( staged, aTarget );
}

bool volumeFoldsCase( const QString& aGamelistPath )
{
   const QFileInfo info( aGamelistPath );
   const QString upper = info.fileName().toUpper();
   const QString probe = upper != info.fileName() ? upper : info.fileName().toLower();
   return probe != info.fileName() && QFileInfo::exists( info.dir().filePath( probe ) );
}

QString fileKey( const QString& aPath, bool aFoldsCase )
{
   const QString clean = QDir::cleanPath( aPath );
   return aFoldsCase ? clean.toLower() : clean;
}

bool sameFile( const QString& aA, const QString& aB, bool aFoldsCase )
{
   return aA.compare( aB, aFoldsCase ? Qt::CaseInsensitive : Qt::CaseSensitive ) == 0;
}

bool sameFileOnDisk( const QString& aA, const QString& aB, bool aFoldsCase )
{
   if ( sameFile( aA, aB, aFoldsCase ) )
      return true;
   if ( aA.isEmpty() || aB.isEmpty() )
      return false;

   const QFileInfo infoA( aA );
   const QFileInfo infoB( aB );
   if ( infoA.fileName().compare( infoB.fileName(), Qt::CaseInsensitive ) != 0 )
      return false;

   const QString canonical = infoA.canonicalFilePath();
   return !canonical.isEmpty() && sameFile( canonical, infoB.canonicalFilePath(), aFoldsCase );
}

bool isInsideDir( const QString& aDir, const QString& aPath )
{
   // Another drive yields an absolute path, not "../".
   const QString relative = QDir( aDir ).relativeFilePath( aPath );
   return relative != QLatin1String( ".." ) && !relative.startsWith( QLatin1String( "../" ) ) &&
          !QDir::isAbsolutePath( relative );
}

bool isSafeFolderName( const QString& aName )
{
   // Windows drops trailing dots and spaces (".. " opens "..", "..." the base itself) and opens a
   // device for a reserved name ("NUL", "com1.txt"). ':' covers a drive ("C:x") and an NTFS stream;
   // on Linux it is a legal but never wanted name.
   static const QRegularExpression separator( QStringLiteral( "[/\\\\:\\x00]" ) );
   static const QRegularExpression device( QStringLiteral(
                                              "^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\\..*)?$" ),
                                           QRegularExpression::CaseInsensitiveOption );
   return !aName.isEmpty() && !aName.endsWith( QLatin1Char( '.' ) ) &&
          !aName.endsWith( QLatin1Char( ' ' ) ) && !aName.contains( separator ) &&
          !device.match( aName ).hasMatch();
}

bool sameLocation( const QString& aA, const QString& aB )
{
   const QString a = QFileInfo( aA ).canonicalFilePath();
   return !a.isEmpty() && a == QFileInfo( aB ).canonicalFilePath();
}

QByteArray wrapInRoot( const QByteArray& aXml, QLatin1StringView aRoot )
{
   qsizetype at = aXml.startsWith( "\xEF\xBB\xBF" ) ? 3 : 0;
   if ( aXml.mid( at ).startsWith( "<?xml" ) ) {
      const qsizetype end = aXml.indexOf( "?>", at );
      if ( end >= 0 )
         at = end + 2;
   }

   const QByteArray root( aRoot.data(), aRoot.size() );
   return aXml.left( at ) + '<' + root + '>' + aXml.mid( at ) + "</" + root + '>';
}

QString fileHash( const QString& aPath, QCryptographicHash::Algorithm aAlgorithm )
{
   QFile file( aPath );
   if ( !file.open( QIODevice::ReadOnly ) )
      return {};

   QCryptographicHash hash( aAlgorithm );
   if ( !hash.addData( &file ) )
      return {};

   return QString::fromLatin1( hash.result().toHex() ).toUpper();
}

std::optional<FileHashes> fileHashes( const QString& aPath,
                                      const std::function<bool()>& aKeepGoing )
{
   QFile file( aPath );
   if ( !file.open( QIODevice::ReadOnly ) )
      return FileHashes();

   // Qt has no CRC32, so this is zlib's - already a dependency of Qt6Core.
   QCryptographicHash md5( QCryptographicHash::Md5 );
   QCryptographicHash sha1( QCryptographicHash::Sha1 );
   uLong crc = crc32( 0, nullptr, 0 );
   QByteArray chunk( Cst_ChunkSize, '\0' );
   for ( qint64 read = file.read( chunk.data(), chunk.size() ); read > 0;
         read = file.read( chunk.data(), chunk.size() ) ) {
      if ( aKeepGoing && !aKeepGoing() )
         return std::nullopt;
      md5.addData( QByteArrayView( chunk.constData(), read ) );
      sha1.addData( QByteArrayView( chunk.constData(), read ) );
      crc = crc32( crc, reinterpret_cast<const Bytef*>( chunk.constData() ),
                   static_cast<uInt>( read ) );
   }

   if ( file.error() != QFileDevice::NoError )
      return FileHashes();

   return FileHashes{ QString::number( crc, 16 ).toUpper().rightJustified( 8, QLatin1Char( '0' ) ),
                      QString::fromLatin1( md5.result().toHex() ).toUpper(),
                      QString::fromLatin1( sha1.result().toHex() ).toUpper() };
}
