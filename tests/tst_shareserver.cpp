#include "GamelistFixture.h"
#include "QtPrinters.h"
#include "ShareClient.h"
#include "ShareDiscovery.h"
#include "ShareServer.h"
#include "Sync.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTimer>
#include <QUdpSocket>

#include <functional>

namespace {

struct Answer
{
   int status = 0;
   QByteArray body;
};

// The server lives on this thread, so the client runs on the event loop beside it.
Answer request( const ShareServer& aServer, quint16 aPort, const QString& aPath,
                const QByteArray& aCode, const QByteArray& aMethod = "GET" )
{
   Q_UNUSED( aServer )
   QNetworkAccessManager manager;
   manager.setProxy( QNetworkProxy::NoProxy );
   QNetworkRequest req(
      QUrl( QStringLiteral( "http://127.0.0.1:%1%2" ).arg( aPort ).arg( aPath ) ) );
   if ( !aCode.isEmpty() )
      req.setRawHeader( "Authorization", "Bearer " + aCode );

   QNetworkReply* reply = manager.sendCustomRequest( req, aMethod );
   QEventLoop loop;
   QTimer::singleShot( 10000, &loop, &QEventLoop::quit );
   QObject::connect( reply, &QNetworkReply::finished, &loop, &QEventLoop::quit );
   loop.exec();

   Answer answer;
   answer.status = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
   answer.body = reply->readAll();
   reply->deleteLater();
   return answer;
}

struct Share
{
   Fixture fixture;
   ShareServer server;
   quint16 port = 0;

   Share() : server( { fixture.snes } )
   {
      const Result<quint16> started = server.start( QHostAddress::LocalHost );
      EXPECT_TRUE( started ) << started.error().toStdString();
      port = started ? started.value() : 0;
   }

   Answer get( const QString& aPath )
   {
      return request( server, port, aPath, server.pairingCode().toLatin1() );
   }
};

TEST( ShareServer, AnswersOnlyWithTheRightPairingCode )
{
   Share share;
   EXPECT_EQ( request( share.server, share.port, "/systems", {} ).status, 401 ) << "no code";
   EXPECT_EQ( request( share.server, share.port, "/systems", "WRONGCODE" ).status, 401 );
   EXPECT_EQ( share.get( "/systems" ).status, 200 );
   EXPECT_EQ( share.server.pairingCode().size(), 6 );
}

TEST( ShareServer, ListsTheSystemsAndServesASnapshotWithItsFiles )
{
   Share share;
   const QJsonArray systems = QJsonDocument::fromJson( share.get( "/systems" ).body ).array();
   ASSERT_EQ( systems.size(), 1 );
   EXPECT_EQ( systems.at( 0 ).toObject().value( "folder" ).toString(), QStringLiteral( "snes" ) );

   const Answer answer = share.get( "/systems/0/snapshot" );
   ASSERT_EQ( answer.status, 200 );
   const Result<SystemSnapshot> snapshot = SystemSnapshot::fromJson( answer.body );
   ASSERT_TRUE( snapshot ) << snapshot.error().toStdString();
   EXPECT_EQ( snapshot.value().gamelist, Cst_Gamelist );

   for ( int i = 0; i < snapshot.value().files.size(); ++i ) {
      const Answer file = share.get( QStringLiteral( "/systems/0/files/%1" ).arg( i ) );
      ASSERT_EQ( file.status, 200 );
      EXPECT_EQ( file.body.size(), snapshot.value().files.at( i ).size );
   }
}

TEST( ShareServer, ServesBigFilesInFull )
{
   Share share;
   const QByteArray big( 3 * 1024 * 1024 + 17, 'x' );
   writeFile( share.fixture.path( "snes/Sonic.zip" ), big );

   const Result<SystemSnapshot> snapshot =
      SystemSnapshot::fromJson( share.get( "/systems/0/snapshot" ).body );
   ASSERT_TRUE( snapshot );
   int index = -1;
   for ( int i = 0; i < snapshot.value().files.size(); ++i ) {
      if ( snapshot.value().files.at( i ).path == QStringLiteral( "Sonic.zip" ) )
         index = i;
   }
   ASSERT_GE( index, 0 );
   EXPECT_EQ( share.get( QStringLiteral( "/systems/0/files/%1" ).arg( index ) ).body, big );
}

TEST( ShareServer, NeverTakesAPathAndRefusesWhatIsNotListed )
{
   Share share;
   ASSERT_EQ( share.get( "/systems/0/snapshot" ).status, 200 );
   EXPECT_EQ( share.get( "/systems/0/files/999" ).status, 404 );
   EXPECT_EQ( share.get( "/systems/0/files/-1" ).status, 404 );
   EXPECT_EQ( share.get( "/systems/0/files/../../gamelist.xml" ).status, 404 );
   EXPECT_EQ( share.get( "/systems/7/snapshot" ).status, 404 );
   EXPECT_EQ( share.get( "/elsewhere" ).status, 404 );
}

// A sender names the folder the receiver will create, so a hostile name must never become a path.
TEST( ShareServer, AReceiverRefusesASystemFolderThatClimbsOutOfItsLibrary )
{
   QTemporaryDir parent;
   const QString targetRoot = parent.filePath( QStringLiteral( "library" ) );
   ASSERT_TRUE( QDir().mkpath( targetRoot ) );

   Fixture fixture;
   SystemEntry hostile = fixture.snes;
   hostile.folderName = QStringLiteral( "../escape" );
   ShareServer server( { hostile } );
   const Result<quint16> started = server.start( QHostAddress::LocalHost );
   ASSERT_TRUE( started ) << started.error().toStdString();

   const ShareClient client( QStringLiteral( "127.0.0.1" ), started.value(), server.pairingCode() );
   const RemotePlan remote =
      planRemote( client, targetRoot, []( const QString& ) { return true; } );

   EXPECT_FALSE( remote.error.isEmpty() );
   EXPECT_TRUE( remote.plan.systems.isEmpty() );
   EXPECT_FALSE( QFileInfo::exists( parent.filePath( QStringLiteral( "escape" ) ) ) );
   EXPECT_TRUE( QDir( targetRoot ).isEmpty() ) << "nothing may be created in the library either";
}

TEST( ShareServer, AReceiverTreatsAnUnknownKindAsOther )
{
   Fixture fixture;
   SystemEntry odd = fixture.snes;
   odd.kind = skCount;  // one past the table
   ShareServer server( { odd } );
   const Result<quint16> started = server.start( QHostAddress::LocalHost );
   ASSERT_TRUE( started ) << started.error().toStdString();

   const ShareClient client( QStringLiteral( "127.0.0.1" ), started.value(), server.pairingCode() );
   const auto systems = client.systems();
   ASSERT_TRUE( systems ) << systems.error().toStdString();
   ASSERT_EQ( systems.value().size(), 1 );
   EXPECT_EQ( systems.value().first().kind, skOther );
}

TEST( ShareServer, IsReadOnly )
{
   Share share;
   EXPECT_EQ( request( share.server, share.port, "/systems", share.server.pairingCode().toLatin1(),
                       "POST" )
                 .status,
              405 );
   EXPECT_EQ( request( share.server, share.port, "/systems/0/files/0",
                       share.server.pairingCode().toLatin1(), "DELETE" )
                 .status,
              405 );
}

TEST( ShareServer, AFileRewrittenSinceTheSnapshotIsRefused )
{
   Share share;
   ASSERT_EQ( share.get( "/systems/0/snapshot" ).status, 200 );
   writeFile( share.fixture.path( "snes/Sonic.zip" ), "longer than it was" );

   bool conflict = false;
   for ( int i = 0; i < 5; ++i )
      conflict =
         conflict || share.get( QStringLiteral( "/systems/0/files/%1" ).arg( i ) ).status == 409;
   EXPECT_TRUE( conflict );
}

TEST( ShareServer, StopsItselfAfterTooManyWrongCodes )
{
   Share share;
   bool locked = false;
   QObject::connect( &share.server, &ShareServer::locked, [&] { locked = true; } );

   for ( int i = 0; i < 10 && share.server.isListening(); ++i )
      request( share.server, share.port, "/systems", "WRONGCODE" );

   EXPECT_TRUE( locked );
   EXPECT_FALSE( share.server.isListening() );
}

TEST( ShareServer, EachStartMakesANewCode )
{
   Share share;
   const QString first = share.server.pairingCode();
   ASSERT_TRUE( share.server.start( QHostAddress::LocalHost ) );
   EXPECT_NE( share.server.pairingCode(), first );
   share.server.stop();
   EXPECT_FALSE( share.server.isListening() );
}

}  // namespace

QByteArray readAll( const QString& aPath )
{
   QFile file( aPath );
   return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
}

TEST( ShareClient, ListsSystemsAndReadsASnapshotWithTheCode )
{
   Share share;
   const ShareClient client( QStringLiteral( "127.0.0.1" ), share.port,
                             share.server.pairingCode() );

   const Result<QVector<ShareClient::RemoteSystem>> systems = client.systems();
   ASSERT_TRUE( systems ) << systems.error().toStdString();
   ASSERT_EQ( systems.value().size(), 1 );
   EXPECT_EQ( systems.value().first().folder, QStringLiteral( "snes" ) );

   const Result<SystemSnapshot> snapshot = client.snapshot( 0 );
   ASSERT_TRUE( snapshot ) << snapshot.error().toStdString();
   EXPECT_EQ( snapshot.value().gamelist, Cst_Gamelist );
}

TEST( ShareClient, ReportsAWrongCodeAndAnUnreachableHost )
{
   Share share;
   const Result<QVector<ShareClient::RemoteSystem>> refused =
      ShareClient( QStringLiteral( "127.0.0.1" ), share.port, QStringLiteral( "WRONGCOD" ) )
         .systems();
   ASSERT_FALSE( refused );
   EXPECT_NE( refused.error().indexOf( QStringLiteral( "pairing code" ) ), -1 );

   const QString code = share.server.pairingCode();
   share.server.stop();
   EXPECT_FALSE( ShareClient( QStringLiteral( "127.0.0.1" ), share.port, code ).systems() );
}

TEST( ShareClient, ADownloadWithTheWrongSizeLeavesNoFile )
{
   Share share;
   const ShareClient client( QStringLiteral( "127.0.0.1" ), share.port,
                             share.server.pairingCode() );
   const Result<SystemSnapshot> snapshot = client.snapshot( 0 );
   ASSERT_TRUE( snapshot );

   QTemporaryDir out;
   const QString destination = out.filePath( QStringLiteral( "a/b.bin" ) );
   EXPECT_TRUE( client.download( 0, 0, destination, snapshot.value().files.at( 0 ).size ) );
   EXPECT_TRUE( QFileInfo::exists( destination ) );

   EXPECT_FALSE( client.download( 0, 0, destination, snapshot.value().files.at( 0 ).size + 1 ) );
   EXPECT_FALSE( QFileInfo::exists( destination ) );
}

TEST( ShareClient, ASyncOverTheNetworkPutsTheMastersGamesRomsAndMediaOnTheTarget )
{
   Share share;
   QTemporaryDir targetRoot;
   const SystemEntry target = systemAt( targetRoot.path(), QStringLiteral( "snes" ) );
   ASSERT_TRUE( createGamelist( target.gamelistPath ) );

   const ShareClient client( QStringLiteral( "127.0.0.1" ), share.port,
                             share.server.pairingCode() );
   const Result<std::shared_ptr<SnapshotSource>> source = openRemoteSource( client, 0 );
   ASSERT_TRUE( source ) << source.error().toStdString();

   SystemPair pair;
   pair.source = source.value()->system();
   pair.target = target;
   pair.targetExists = true;
   const SystemPlan plan = planSystem( pair, {}, *source.value() );
   const SystemReport report = applySystem( plan, {}, source.value().get() );

   EXPECT_TRUE( report.ok() ) << report.error.toStdString();
   EXPECT_EQ( report.added, 2 ) << "Sonic and Sonic in sub/; Vanished has no ROM";
   EXPECT_EQ( report.mediaCopied, 2 );
   EXPECT_EQ( readAll( targetRoot.filePath( QStringLiteral( "snes/Sonic.zip" ) ) ),
              QByteArray( "rom" ) );

   Gamelist synced;
   ASSERT_TRUE( synced.load( target ) );
   EXPECT_EQ( synced.at( 0 ).name, QStringLiteral( "Sonic The Hedgehog" ) );
   EXPECT_FALSE( synced.at( 0 ).missingImage );
   EXPECT_FALSE( synced.at( 0 ).missingVideo );
   EXPECT_EQ( readAll( synced.at( 0 ).physicalVideoPath ), QByteArray( "mp4" ) );
}

namespace {

bool waitUntil( const std::function<bool()>& aDone, int aMs = 5000 )
{
   QEventLoop loop;
   QTimer poll;
   QTimer::singleShot( aMs, &loop, &QEventLoop::quit );
   QObject::connect( &poll, &QTimer::timeout, &loop, [&] {
      if ( aDone() )
         loop.quit();
   } );
   poll.start( 20 );
   loop.exec();
   return aDone();
}

}  // namespace

TEST( ShareDiscovery, AFinderListsAnAnnouncedShareAndForgetsItWhenItStops )
{
   ShareFinder finder;
   const Result<quint16> port = finder.start( 0 );
   ASSERT_TRUE( port ) << port.error().toStdString();

   ShareAnnouncer announcer( QStringLiteral( "Retroid" ), 4242, port.value(),
                             { QHostAddress::LocalHost } );
   announcer.start();
   ASSERT_TRUE( waitUntil( [&] { return !finder.shares().isEmpty(); } ) );
   const FoundShare found = finder.shares().first();
   EXPECT_EQ( found.name, QStringLiteral( "Retroid" ) );
   EXPECT_EQ( found.host, QStringLiteral( "127.0.0.1" ) );
   EXPECT_EQ( found.port, 4242 );

   announcer.stop();
   EXPECT_TRUE( waitUntil( [&] { return finder.shares().isEmpty(); }, 8000 ) )
      << "expires after a few seconds";
}

TEST( ShareDiscovery, AFinderIgnoresDatagramsThatAreNotAnnouncements )
{
   ShareFinder finder;
   const Result<quint16> port = finder.start( 0 );
   ASSERT_TRUE( port );

   QUdpSocket sender;
   sender.writeDatagram( "hello", QHostAddress::LocalHost, port.value() );
   sender.writeDatagram( R"({"gle":1,"port":0,"name":"x"})", QHostAddress::LocalHost,
                         port.value() );
   sender.writeDatagram( R"({"gle":2,"port":80,"name":"x"})", QHostAddress::LocalHost,
                         port.value() );
   waitUntil( [] { return false; }, 300 );
   EXPECT_TRUE( finder.shares().isEmpty() );
}
