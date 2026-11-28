#include "GamelistFixture.h"
#include "QtPrinters.h"
#include "ShareServer.h"

#include <gtest/gtest.h>

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace {

struct Answer
{
   int status = 0;
   QByteArray body;
};

// The server lives on this thread, so the client runs on the event loop beside it.
Answer request( const ShareServer& aServer, quint16 aPort, const QString& aPath, const QByteArray& aCode,
                const QByteArray& aMethod = "GET" )
{
   Q_UNUSED( aServer )
   QNetworkAccessManager manager;
   manager.setProxy( QNetworkProxy::NoProxy );
   QNetworkRequest req( QUrl( QStringLiteral( "http://127.0.0.1:%1%2" ).arg( aPort ).arg( aPath ) ) );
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

   Answer get( const QString& aPath ) { return request( server, port, aPath, server.pairingCode().toLatin1() ); }
};

TEST( ShareServer, AnswersOnlyWithTheRightPairingCode )
{
   Share share;
   EXPECT_EQ( request( share.server, share.port, "/systems", {} ).status, 401 ) << "no code";
   EXPECT_EQ( request( share.server, share.port, "/systems", "WRONGCODE" ).status, 401 );
   EXPECT_EQ( share.get( "/systems" ).status, 200 );
   EXPECT_EQ( share.server.pairingCode().size(), 8 );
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

   const Result<SystemSnapshot> snapshot = SystemSnapshot::fromJson( share.get( "/systems/0/snapshot" ).body );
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

TEST( ShareServer, IsReadOnly )
{
   Share share;
   EXPECT_EQ( request( share.server, share.port, "/systems", share.server.pairingCode().toLatin1(), "POST" ).status,
              405 );
   EXPECT_EQ( request( share.server, share.port, "/systems/0/files/0", share.server.pairingCode().toLatin1(), "DELETE" ).status,
              405 );
}

TEST( ShareServer, AFileRewrittenSinceTheSnapshotIsRefused )
{
   Share share;
   ASSERT_EQ( share.get( "/systems/0/snapshot" ).status, 200 );
   writeFile( share.fixture.path( "snes/Sonic.zip" ), "longer than it was" );

   bool conflict = false;
   for ( int i = 0; i < 5; ++i )
      conflict = conflict || share.get( QStringLiteral( "/systems/0/files/%1" ).arg( i ) ).status == 409;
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
