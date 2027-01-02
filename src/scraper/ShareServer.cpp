#include "ShareServer.h"

#include "LaunchBoxLibrary.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace {

constexpr int Cst_MaxHeadBytes = 8192;
constexpr int Cst_HeadTimeoutMs = 30000;
constexpr int Cst_MaxWrongCodes = 10;
constexpr qint64 Cst_Chunk = 64 * 1024;
constexpr qint64 Cst_HighWater = 256 * 1024;

QString makeCode()
{
   // Digits only, so a gamepad can type it; Cst_MaxWrongCodes keeps 10^6 guesses out of reach.
   return QStringLiteral( "%1" ).arg( QRandomGenerator::system()->bounded( 1000000 ), 6, 10,
                                      QLatin1Char( '0' ) );
}

bool sameBytes( const QByteArray& aA, const QByteArray& aB )
{
   if ( aA.size() != aB.size() )
      return false;
   unsigned char diff = 0;
   for ( qsizetype i = 0; i < aA.size(); ++i )
      diff |= static_cast<unsigned char>( aA.at( i ) ^ aB.at( i ) );
   return diff == 0;
}

QByteArray statusText( int aStatus )
{
   switch ( aStatus ) {
      case 200: return "OK";
      case 400: return "Bad Request";
      case 401: return "Unauthorized";
      case 404: return "Not Found";
      case 405: return "Method Not Allowed";
      case 409: return "Conflict";
      case 431: return "Request Header Fields Too Large";
      default: return "Internal Server Error";
   }
}

// The value of a header, case-insensitive on the name; empty when absent.
QByteArray headerValue( const QList<QByteArray>& aLines, const QByteArray& aName )
{
   for ( const QByteArray& line : aLines ) {
      const qsizetype colon = line.indexOf( ':' );
      if ( colon > 0 && line.left( colon ).trimmed().toLower() == aName )
         return line.mid( colon + 1 ).trimmed();
   }
   return {};
}

// -1 unless aText is a plain non-negative number.
int toIndex( const QByteArray& aText )
{
   bool ok = false;
   const int value = aText.toInt( &ok );
   return ok && value >= 0 && !aText.startsWith( '+' ) ? value : -1;
}

}  // namespace

ShareServer::ShareServer( QVector<SystemEntry> aSystems, QObject* aParent )
   : QObject( aParent ), FSystems( std::move( aSystems ) )
{
   connect( &FServer, &QTcpServer::newConnection, this, &ShareServer::accept );
}

ShareServer::~ShareServer()
{
   FStopping = true;
   stop();
   for ( QThread* thread : std::as_const( FThreads ) ) {
      thread->wait();
      delete thread;
   }
}

Result<quint16> ShareServer::start( const QHostAddress& aAddress, quint16 aPort )
{
   stop();
   if ( !FServer.listen( aAddress, aPort ) )
      return Error{ QStringLiteral( "Cannot listen: %1" ).arg( FServer.errorString() ) };

   FCode = makeCode();
   FWrongCodes = 0;
   FSlots = QVector<Slot>( FSystems.size() );
   FLibrary = std::make_shared<Library>();
   FLibrary->systems = FSystems;
   return FServer.serverPort();
}

void ShareServer::stop()
{
   ++FGeneration;
   FServer.close();
   const QList<QTcpSocket*> sockets =
      FServer.findChildren<QTcpSocket*>( Qt::FindDirectChildrenOnly );
   for ( QTcpSocket* socket : sockets )
      socket->abort();
   FPending.clear();
   FSlots.clear();
}

void ShareServer::accept()
{
   while ( QTcpSocket* socket = FServer.nextPendingConnection() ) {
      FPending.insert( socket, {} );
      connect( socket, &QTcpSocket::readyRead, this, [this, socket] { readRequest( socket ); } );
      connect( socket, &QTcpSocket::disconnected, this,
               [this, socket] { FPending.remove( socket ); } );
      connect( socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater );
      QTimer::singleShot( Cst_HeadTimeoutMs, socket, [this, socket] {
         if ( FPending.contains( socket ) )
            socket->abort();
      } );
   }
}

void ShareServer::readRequest( QTcpSocket* aSocket )
{
   if ( !FPending.contains( aSocket ) )
      return;

   QByteArray& buffer = FPending[aSocket];
   buffer += aSocket->readAll();
   const qsizetype end = buffer.indexOf( "\r\n\r\n" );
   if ( end < 0 ) {
      if ( buffer.size() > Cst_MaxHeadBytes ) {
         FPending.remove( aSocket );
         reply( aSocket, 431, "Request header too large." );
      }
      return;
   }

   const QByteArray head = buffer.left( end );
   FPending.remove( aSocket );
   handle( aSocket, head );
}

void ShareServer::handle( QTcpSocket* aSocket, const QByteArray& aHead )
{
   const QList<QByteArray> lines = aHead.split( '\n' );
   const QList<QByteArray> request = lines.first().trimmed().split( ' ' );
   if ( request.size() != 3 )
      return reply( aSocket, 400, "Bad request." );
   if ( request.at( 0 ) != "GET" )
      return reply( aSocket, 405, "Read-only: only GET is served." );

   const QByteArray authorization = headerValue( lines, "authorization" );
   if ( authorization.isEmpty() )
      return reply( aSocket, 401, "A pairing code is needed." );

   const QByteArray prefix = "Bearer ";
   const QByteArray given =
      authorization.startsWith( prefix ) ? authorization.mid( prefix.size() ) : QByteArray();
   if ( !sameBytes( given, FCode.toLatin1() ) ) {
      reply( aSocket, 401, "Wrong pairing code." );
      if ( ++FWrongCodes >= Cst_MaxWrongCodes ) {
         FServer.close();  // transfers already paired may finish
         emit locked();
      }
      return;
   }

   const QByteArray target = request.at( 1 ).split( '?' ).first();
   const QList<QByteArray> parts = target.split( '/' );  // "", "systems", ...
   if ( parts.size() == 2 && parts.at( 1 ) == "systems" ) {
      const QUrlQuery query( QUrl::fromEncoded( request.at( 1 ) ) );
      const bool launchBox =
         std::any_of( FSystems.cbegin(), FSystems.cend(), []( const SystemEntry& aSystem ) {
            return aSystem.layout == SystemLayout::LaunchBox;
         } );
      if ( launchBox && query.queryItemValue( QStringLiteral( "version" ) ).toInt() < 2 )
         return reply( aSocket, 409,
                       "This is a LaunchBox library, which needs a newer GameList Editor Qt on "
                       "the receiving device." );

      QJsonArray list;
      for ( const SystemEntry& system : std::as_const( FSystems ) ) {
         list.append(
            QJsonObject{ { QStringLiteral( "folder" ), system.folderName },
                         { QStringLiteral( "kind" ), static_cast<int>( system.kind ) },
                         { QStringLiteral( "esde" ), system.layout == SystemLayout::Esde } } );
      }
      return reply( aSocket, 200, QJsonDocument( list ).toJson( QJsonDocument::Compact ),
                    "application/json" );
   }

   const int system =
      parts.size() >= 4 && parts.at( 1 ) == "systems" ? toIndex( parts.at( 2 ) ) : -1;
   if ( system < 0 || system >= FSystems.size() )
      return reply( aSocket, 404, "Not found." );

   if ( parts.size() == 4 && parts.at( 3 ) == "snapshot" )
      return serveSnapshot( aSocket, system );

   const int file = parts.size() == 5 && parts.at( 3 ) == "files" ? toIndex( parts.at( 4 ) ) : -1;
   if ( file < 0 )
      return reply( aSocket, 404, "Not found." );
   serveFile( aSocket, system, file );
}

void ShareServer::whenReady( int aSystem, const std::function<void()>& aDone )
{
   Slot& slot = FSlots[aSystem];
   if ( slot.snapshot || !slot.error.isEmpty() ) {
      aDone();
      return;
   }

   slot.waiting.append( aDone );
   if ( slot.building )
      return;
   slot.building = true;

   // Hashing a library takes seconds; the event loop (and on Android the UI) must not wait.
   const auto result = std::make_shared<Result<SystemSnapshot>>( Error{ QString() } );
   const auto keepGoing = [this] { return !FStopping.load(); };
   QThread* thread = QThread::create( [library = FLibrary, aSystem, result, keepGoing] {
      std::call_once( library->once, [&library] { setLaunchBoxRomDirs( library->systems ); } );
      *result = buildSnapshot( library->systems.at( aSystem ), false, keepGoing );
   } );
   FThreads.append( thread );
   const int generation = FGeneration;
   connect( thread, &QThread::finished, this, [this, aSystem, result, thread, generation] {
      FThreads.removeOne( thread );
      thread->deleteLater();
      if ( generation != FGeneration )
         return;

      Slot& done = FSlots[aSystem];
      done.building = false;
      if ( *result )
         done.snapshot = result->value();
      else
         done.error = result->error().isEmpty() ? QStringLiteral( "Cannot read the system." )
                                                : result->error();
      const QVector<std::function<void()>> waiting = std::move( done.waiting );
      done.waiting.clear();
      for ( const std::function<void()>& callback : waiting )
         callback();
   } );
   thread->start();
}

void ShareServer::serveSnapshot( QTcpSocket* aSocket, int aSystem )
{
   const QPointer<QTcpSocket> socket( aSocket );
   whenReady( aSystem, [this, socket, aSystem] {
      if ( !socket )
         return;
      const Slot& slot = FSlots.at( aSystem );
      if ( slot.snapshot )
         reply( socket, 200, slot.snapshot->toJson(), "application/json" );
      else
         reply( socket, 500, slot.error.toUtf8() );
   } );
}

void ShareServer::serveFile( QTcpSocket* aSocket, int aSystem, int aFile )
{
   const QPointer<QTcpSocket> socket( aSocket );
   whenReady( aSystem, [this, socket, aSystem, aFile] {
      if ( !socket )
         return;
      const Slot& slot = FSlots.at( aSystem );
      if ( !slot.snapshot )
         return reply( socket, 500, slot.error.toUtf8() );

      const QString path =
         snapshotFilePath( FLibrary->systems.at( aSystem ), *slot.snapshot, aFile );
      if ( path.isEmpty() )
         return reply( socket, 404, "Not found." );

      // Another size means the file changed since the snapshot; the client must take a new one.
      auto* file = new QFile( path, socket );
      if ( file->size() != slot.snapshot->files.at( aFile ).size ||
           !file->open( QIODevice::ReadOnly ) )
         return reply( socket, 409, "The file changed since the snapshot." );

      socket->write(
         "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
         QByteArray::number( file->size() ) + "\r\nConnection: close\r\n\r\n" );
      const auto pump = [socket, file] {
         while ( socket->bytesToWrite() < Cst_HighWater && !file->atEnd() ) {
            const QByteArray chunk = file->read( Cst_Chunk );
            if ( chunk.isEmpty() )
               break;
            socket->write( chunk );
         }
         if ( file->atEnd() || file->error() != QFileDevice::NoError )
            socket->disconnectFromHost();
      };
      connect( socket, &QTcpSocket::bytesWritten, file, pump );
      pump();
   } );
}

void ShareServer::reply( QTcpSocket* aSocket, int aStatus, const QByteArray& aBody,
                         const QByteArray& aType )
{
   aSocket->write( "HTTP/1.1 " + QByteArray::number( aStatus ) + ' ' + statusText( aStatus ) +
                   "\r\nContent-Type: " + aType + "\r\nContent-Length: " +
                   QByteArray::number( aBody.size() ) + "\r\nConnection: close\r\n\r\n" + aBody );
   aSocket->disconnectFromHost();
}
