#include "ShareClient.h"

#include "PathUtil.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace {

constexpr int Cst_StallTimeoutMs = 30000;

}  // namespace

ShareClient::ShareClient( QString aHost, quint16 aPort, QString aPairingCode )
   : FHost( std::move( aHost ) ), FPort( aPort ),
     FCode( aPairingCode.trimmed().toUpper().toLatin1() )
{}

Result<QByteArray> ShareClient::get( const QString& aPath, const QString& aSinkPath,
                                     qint64 aExpectedSize ) const
{
   QUrl url;
   url.setScheme( QStringLiteral( "http" ) );
   url.setHost( FHost );
   url.setPort( FPort );
   url.setPath( aPath );

   QNetworkAccessManager manager;
   manager.setProxy( QNetworkProxy::NoProxy );
   QNetworkRequest request( url );
   request.setRawHeader( "Authorization", "Bearer " + FCode );
   request.setTransferTimeout( Cst_StallTimeoutMs );

   QFile sink( aSinkPath );
   if ( !aSinkPath.isEmpty() ) {
      if ( !QDir().mkpath( QFileInfo( aSinkPath ).path() ) ||
           !sink.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
         return Error{ QStringLiteral( "Cannot write %1." ).arg( aSinkPath ) };
   }

   QNetworkReply* reply = manager.get( request );
   QByteArray body;
   qint64 written = 0;
   bool writeFailed = false;
   QObject::connect( reply, &QNetworkReply::readyRead, [&] {
      const QByteArray data = reply->readAll();
      const bool ok = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt() == 200;
      if ( aSinkPath.isEmpty() || !ok ) {
         body += data;
         return;
      }
      if ( sink.write( data ) != data.size() ) {
         writeFailed = true;
         reply->abort();
      }
      written += data.size();
   } );

   QEventLoop loop;
   QObject::connect( reply, &QNetworkReply::finished, &loop, &QEventLoop::quit );
   loop.exec();

   const int status = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
   const QNetworkReply::NetworkError error = reply->error();
   const QString errorText = reply->errorString();
   body += reply->readAll();
   reply->deleteLater();
   sink.close();

   const auto fail = [&]( const QString& aMessage ) -> Result<QByteArray> {
      if ( !aSinkPath.isEmpty() )
         QFile::remove( aSinkPath );
      return Error{ aMessage };
   };

   if ( writeFailed )
      return fail( QStringLiteral( "Cannot write %1." ).arg( aSinkPath ) );
   if ( status == 401 )
      return fail( QStringLiteral( "The host refused the pairing code." ) );
   if ( status != 0 && status != 200 )
      return fail( QStringLiteral( "The host answered %1: %2" )
                      .arg( status )
                      .arg( QString::fromUtf8( body ) ) );
   if ( error != QNetworkReply::NoError )
      return fail(
         QStringLiteral( "Cannot reach %1:%2: %3" ).arg( FHost ).arg( FPort ).arg( errorText ) );
   if ( !aSinkPath.isEmpty() && aExpectedSize >= 0 && written != aExpectedSize )
      return fail( QStringLiteral( "%1 arrived with %2 bytes, %3 were expected." )
                      .arg( QFileInfo( aSinkPath ).fileName() )
                      .arg( written )
                      .arg( aExpectedSize ) );
   return body;
}

Result<QVector<ShareClient::RemoteSystem>> ShareClient::systems() const
{
   const Result<QByteArray> answer = get( QStringLiteral( "/systems" ) );
   if ( !answer )
      return answer;

   const QJsonDocument document = QJsonDocument::fromJson( answer.value() );
   if ( !document.isArray() )
      return Error{ QStringLiteral( "The host sent a system list this version cannot read." ) };

   QVector<RemoteSystem> systems;
   for ( const QJsonValue& value : document.array() ) {
      const QJsonObject object = value.toObject();
      const QString folder = object.value( QStringLiteral( "folder" ) ).toString();
      // The server's index is the protocol's key, so a bad entry fails the list rather than
      // shifting it.
      if ( !isSafeFolderName( folder ) )
         return Error{ QStringLiteral(
            "The host sent a system folder that is not a plain folder name." ) };
      systems.append(
         { folder, systemKindFromIndex( object.value( QStringLiteral( "kind" ) ).toInt( skOther ) ),
           object.value( QStringLiteral( "esde" ) ).toBool() } );
   }
   return systems;
}

Result<SystemSnapshot> ShareClient::snapshot( int aSystem ) const
{
   const Result<QByteArray> answer = get( QStringLiteral( "/systems/%1/snapshot" ).arg( aSystem ) );
   if ( !answer )
      return answer;
   return SystemSnapshot::fromJson( answer.value() );
}

Result<> ShareClient::download( int aSystem, int aFile, const QString& aDestination,
                                qint64 aExpectedSize ) const
{
   const Result<QByteArray> answer =
      get( QStringLiteral( "/systems/%1/files/%2" ).arg( aSystem ).arg( aFile ), aDestination,
           aExpectedSize );
   if ( !answer )
      return answer;
   return {};
}

Result<std::shared_ptr<SnapshotSource>> openRemoteSource( const ShareClient& aClient, int aSystem )
{
   const Result<SystemSnapshot> snapshot = aClient.snapshot( aSystem );
   if ( !snapshot )
      return snapshot;

   const auto sizes = std::make_shared<SystemSnapshot>( snapshot.value() );
   return SnapshotSource::open( *sizes, [&aClient, aSystem, sizes]( int aIndex,
                                                                    const QString& aDestination ) {
      return aClient.download( aSystem, aIndex, aDestination, sizes->files.at( aIndex ).size );
   } );
}

RemotePlan planRemote( const ShareClient& aClient, const QString& aTargetRoot,
                       const SyncProgress& aProgress )
{
   RemotePlan result;
   const Result<QVector<ShareClient::RemoteSystem>> systems = aClient.systems();
   if ( !systems ) {
      result.error = systems.error();
      return result;
   }
   if ( systems.value().isEmpty() ) {
      result.error = QStringLiteral( "The other device shares no systems." );
      return result;
   }

   QVector<SystemEntry> masters;
   for ( int index = 0; index < systems.value().size(); ++index ) {
      const QString& folder = systems.value().at( index ).folder;
      if ( !aProgress( QStringLiteral( "Reading %1 from the other device" ).arg( folder ) ) ) {
         result.plan.canceled = true;
         return result;
      }
      const Result<std::shared_ptr<SnapshotSource>> source = openRemoteSource( aClient, index );
      if ( !source ) {
         result.error = QStringLiteral( "%1: %2" ).arg( folder, source.error() );
         return result;
      }
      masters.append( source.value()->system() );
      result.sources.insert( source.value()->system().folderName, source.value() );
   }

   for ( const SystemPair& pair : pairSystems( masters, aTargetRoot ) ) {
      SystemPlan system =
         planSystem( pair, aProgress, *result.sources.value( pair.source.folderName ) );
      if ( system.canceled ) {
         result.plan = SyncPlan();
         result.plan.canceled = true;
         return result;
      }
      if ( !system.isEmpty() || !system.problems.isEmpty() || !system.targetOnly.isEmpty() )
         result.plan.systems.append( std::move( system ) );
   }
   return result;
}
