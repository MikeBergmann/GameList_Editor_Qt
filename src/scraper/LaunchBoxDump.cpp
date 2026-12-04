#include "LaunchBoxDump.h"

#include "NetUtil.h"
#include "Resources.h"
#include "Unzip.h"
#include "Worker.h"

#include <QDir>
#include <QFile>

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <memory>

namespace {

const QLatin1String Cst_ZipUrl( "https://gamesdb.launchbox-app.com/Metadata.zip" );
const QLatin1String Cst_ZipName( "Metadata.zip" );

}  // namespace

LaunchBoxDump::LaunchBoxDump( const QString& aCacheDir, QObject* aParent )
   : QObject( aParent ), FCacheDir( aCacheDir ), FUrl( Cst_ZipUrl )
{}

LaunchBoxDump::~LaunchBoxDump()
{
   FCancel = true;
   if ( FThread )
      FThread->wait();
}

QString LaunchBoxDump::defaultCacheDir()
{
   return QStandardPaths::writableLocation( QStandardPaths::CacheLocation ) +
          QStringLiteral( "/launchbox" );
}

QStringList LaunchBoxDump::fileNames()
{
   return { QStringLiteral( "Metadata.xml" ), QStringLiteral( "Files.xml" ),
            QStringLiteral( "Mame.xml" ) };
}

QString LaunchBoxDump::filePath( const QString& aName ) const
{
   return FCacheDir + QLatin1Char( '/' ) + aName;
}

bool LaunchBoxDump::isCached() const
{
   const QStringList names = fileNames();
   return std::all_of( names.begin(), names.end(), [this]( const QString& aName ) {
      return QFile::exists( filePath( aName ) );
   } );
}

void LaunchBoxDump::refresh()
{
   if ( FBusy )
      return;
   FBusy = true;
   if ( !QDir().mkpath( FCacheDir ) ) {
      fail( QStringLiteral( "Cannot create %1." ).arg( FCacheDir ) );
      return;
   }

   QNetworkRequest request( FUrl );
   request.setTransferTimeout( QNetworkRequest::DefaultTransferTimeoutConstant );
   request.setAttribute( QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy );
   // Validators only count while the files they describe are there.
   if ( isCached() ) {
      QSettings settings;
      settings.beginGroup( Cst_IniOptions );
      const QByteArray etag = settings.value( Cst_IniLaunchBoxETag ).toString().toUtf8();
      const QByteArray modified = settings.value( Cst_IniLaunchBoxModified ).toString().toUtf8();
      if ( !etag.isEmpty() )
         request.setRawHeader( "If-None-Match", etag );
      if ( !modified.isEmpty() )
         request.setRawHeader( "If-Modified-Since", modified );
   }

   FWriteError.clear();
   FReply = FManager.get( request );
   connect( FReply, &QNetworkReply::downloadProgress, this, &LaunchBoxDump::downloadProgress );
   connect( FReply, &QNetworkReply::readyRead, this, [this] {
      const QByteArray chunk = FReply->readAll();
      if ( FReply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt() != 200 ||
           !FWriteError.isEmpty() )
         return;
      if ( !FZip ) {
         FZip = std::make_unique<QSaveFile>( filePath( Cst_ZipName ) );
         if ( !FZip->open( QIODevice::WriteOnly ) ) {
            FWriteError =
               QStringLiteral( "Cannot write %1: %2" ).arg( FZip->fileName(), FZip->errorString() );
            FReply->abort();
            return;
         }
      }
      if ( FZip->write( chunk ) != chunk.size() ) {
         FWriteError =
            QStringLiteral( "Cannot write %1: %2" ).arg( FZip->fileName(), FZip->errorString() );
         FReply->abort();
      }
   } );
   connect( FReply, &QNetworkReply::finished, this, [this] { onDownloaded( FReply ); } );
}

void LaunchBoxDump::onDownloaded( QNetworkReply* aReply )
{
   FReply = nullptr;
   aReply->deleteLater();
   const int status = aReply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();

   if ( !FWriteError.isEmpty() ) {
      fail( FWriteError );
      return;
   }
   if ( aReply->error() != QNetworkReply::NoError ) {
      fail( QStringLiteral( "Download failed: %1" ).arg( describeError( aReply ) ) );
      return;
   }
   if ( status == 304 ) {
      FBusy = false;
      emit finished( false );
      return;
   }
   if ( status != 200 || !FZip ) {
      fail( QStringLiteral( "Download failed: unexpected reply (HTTP %1)" ).arg( status ) );
      return;
   }
   if ( !FZip->commit() ) {
      fail( QStringLiteral( "Cannot write %1: %2" ).arg( FZip->fileName(), FZip->errorString() ) );
      return;
   }
   FZip.reset();

   FETag = QString::fromLatin1( aReply->rawHeader( "ETag" ) );
   FModified = QString::fromLatin1( aReply->rawHeader( "Last-Modified" ) );
   unpack();
}

void LaunchBoxDump::withIndex( const QString& aPlatform, IndexDone aDone )
{
   if ( aPlatform.isEmpty() ) {
      aDone( Error{ QStringLiteral( "LaunchBox has no platform for this system." ) } );
      return;
   }
   if ( !isCached() ) {
      aDone(
         Error{ QStringLiteral( "The LaunchBox DB is not downloaded yet. Use \"Refresh LaunchBox "
                                "DB\" first." ) } );
      return;
   }
   if ( FIndex && FIndexPlatform == aPlatform ) {
      aDone( FIndex );
      return;
   }
   if ( FBusy ) {
      aDone( Error{ QStringLiteral( "The LaunchBox DB is busy. Try again in a moment." ) } );
      return;
   }

   FBusy = true;
   const QString metadata = filePath( QStringLiteral( "Metadata.xml" ) );
   const QString files = filePath( QStringLiteral( "Files.xml" ) );
   const QString mame = filePath( QStringLiteral( "Mame.xml" ) );
   const auto db = std::make_shared<LaunchBoxDb>();
   const auto result = std::make_shared<Result<>>();
   const auto keepGoing = [this] { return !FCancel.load(); };
   FThread = runOnWorker(
      this, [=] { *result = db->loadDump( metadata, files, mame, aPlatform, keepGoing ); },
      [this, db, result, aPlatform, aDone] {
         FThread = nullptr;
         FBusy = false;
         if ( !*result ) {
            aDone( Error{ result->error() } );
            return;
         }
         FIndex = db;
         FIndexPlatform = aPlatform;
         aDone( FIndex );
      } );
}

void LaunchBoxDump::unpack()
{
   emit unpacking();

   const QString zipPath = filePath( Cst_ZipName );
   const QStringList names = fileNames();
   const QString dir = FCacheDir;
   const auto result = std::make_shared<Result<>>();
   const auto keepGoing = [this] { return !FCancel.load(); };
   FThread = runOnWorker(
      this, [=] { *result = unzipEntries( zipPath, names, dir, keepGoing ); },
      [this, result, zipPath] {
         FThread = nullptr;
         if ( !*result ) {
            fail( result->error() );
            return;
         }

         QFile::remove( zipPath );
         FIndex.reset();
         FIndexPlatform.clear();
         // Stored only now: a failed unpack must make the next refresh download again.
         QSettings settings;
         settings.beginGroup( Cst_IniOptions );
         settings.setValue( Cst_IniLaunchBoxETag, FETag );
         settings.setValue( Cst_IniLaunchBoxModified, FModified );
         FBusy = false;
         emit finished( true );
      } );
}

void LaunchBoxDump::fail( const QString& aMessage )
{
   FZip.reset();
   FBusy = false;
   emit failed( aMessage );
}
