#pragma once

#include "Snapshot.h"
#include "Systems.h"

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QThread>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

// Serves a library read-only to another instance over plain HTTP, for a pull sync: the other
// side reads a snapshot per system, then asks for files by their index in it. A request is
// answered only with the pairing code; the server runs from start() until stop() (the share
// dialog's lifetime) and stops itself after too many wrong codes.
//
//   GET /systems?version=2        JSON list: folder, kind, esde
//   GET /systems/<n>/snapshot     the SystemSnapshot of the n-th system
//   GET /systems/<n>/files/<i>    the bytes of file i of that snapshot
//
// A client that does not say version 2 cannot read a LaunchBox library and is told so.
//
// Limitation: no TLS, so the code and the files cross the network in the clear; use a network
// you trust. Upgrade: a self-signed certificate, pinned by the code.
class ShareServer : public QObject
{
   Q_OBJECT

public:
   explicit ShareServer( QVector<SystemEntry> aSystems, QObject* aParent = nullptr );
   ~ShareServer() override;

   // Makes a new pairing code and listens; returns the port. aPort 0 picks a free one.
   Result<quint16> start( const QHostAddress& aAddress = QHostAddress::Any, quint16 aPort = 0 );
   void stop();

   bool isListening() const { return FServer.isListening(); }
   QString pairingCode() const { return FCode; }

signals:
   void locked();  // too many wrong codes; the server has stopped

private:
   struct Slot
   {
      std::optional<SystemSnapshot> snapshot;
      QString error;
      bool building = false;
      QVector<std::function<void()>> waiting;
   };

   // The systems with the ROM folders of a LaunchBox library, which the first worker finds out.
   struct Library
   {
      std::once_flag once;
      QVector<SystemEntry> systems;
   };

   void accept();
   void readRequest( QTcpSocket* aSocket );
   void handle( QTcpSocket* aSocket, const QByteArray& aHead );
   void serveSnapshot( QTcpSocket* aSocket, int aSystem );
   void serveFile( QTcpSocket* aSocket, int aSystem, int aFile );
   void whenReady( int aSystem, const std::function<void()>& aDone );
   void reply( QTcpSocket* aSocket, int aStatus, const QByteArray& aBody,
               const QByteArray& aType = "text/plain; charset=utf-8" );

   QTcpServer FServer;
   QVector<SystemEntry> FSystems;
   std::shared_ptr<Library> FLibrary;  // a system is read here only once its slot is ready
   QVector<Slot> FSlots;
   QVector<QThread*> FThreads;
   QHash<QTcpSocket*, QByteArray> FPending;
   QString FCode;
   int FWrongCodes = 0;
   int FGeneration = 0;  // a snapshot built for an earlier start() is dropped
   std::atomic<bool> FStopping{ false };
};
