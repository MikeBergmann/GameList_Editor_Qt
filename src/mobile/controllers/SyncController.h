#pragma once

#include "ShareClient.h"
#include "ShareDiscovery.h"
#include "Sync.h"

#include <QObject>
#include <QVariantList>

#include <atomic>
#include <functional>
#include <memory>

class LibraryController;
class QThread;
class ShareServer;

// Network sync with another instance, both ways. Sharing serves the open root read-only so the
// other side can pull; pulling reads the other side's share into the open root: pull(), review
// the items(), apply(). The transfer runs on a worker thread.
class SyncController : public QObject
{
   Q_OBJECT
   Q_PROPERTY( bool sharing READ isSharing NOTIFY sharingChanged )
   Q_PROPERTY( QString shareAddress READ shareAddress NOTIFY sharingChanged )
   Q_PROPERTY( int sharePort READ sharePort NOTIFY sharingChanged )
   Q_PROPERTY( QString shareCode READ shareCode NOTIFY sharingChanged )
   Q_PROPERTY( QString shareNote READ shareNote NOTIFY sharingChanged )
   Q_PROPERTY( QVariantList items READ items NOTIFY itemsChanged )
   Q_PROPERTY( QString notes READ notes NOTIFY itemsChanged )
   Q_PROPERTY( QString report READ report NOTIFY reportChanged )
   Q_PROPERTY( QString error READ error NOTIFY reportChanged )
   Q_PROPERTY( bool busy READ isBusy NOTIFY busyChanged )
   Q_PROPERTY( QString message READ message NOTIFY busyChanged )
   Q_PROPERTY( int progress READ progress NOTIFY busyChanged )
   Q_PROPERTY( int total READ total NOTIFY busyChanged )
   Q_PROPERTY( QString host READ host WRITE setHost NOTIFY addressChanged )
   Q_PROPERTY( QString port READ port WRITE setPort NOTIFY addressChanged )
   Q_PROPERTY( QVariantList found READ found NOTIFY foundChanged )

public:
   // aLibrary supplies the open root: shared from, and pulled into.
   explicit SyncController( LibraryController* aLibrary, QObject* aParent = nullptr );
   ~SyncController() override;

   // Keeps the screen on while a transfer or a share runs.
   using KeepAwake = void ( * )( bool aOn );
   void setKeepAwake( KeepAwake aKeepAwake ) { FKeepAwake = aKeepAwake; }

   bool isSharing() const { return FServer != nullptr; }
   QString shareAddress() const { return FAddress; }
   int sharePort() const { return FPort; }
   QString shareCode() const;
   QString shareNote() const { return FShareNote; }

   // One map per system of the other side: text, details (plain text, game by game), enabled.
   // Disabled: nothing to do there.
   const QVariantList& items() const { return FItems; }
   // Problems and kept games the plan found, one per line.
   const QString& notes() const { return FNotes; }
   const QString& report() const { return FReport; }
   const QString& error() const { return FError; }
   bool isBusy() const { return FBusy; }
   const QString& message() const { return FMessage; }
   int progress() const { return FProgress; }
   int total() const { return FTotal; }

   // The address and port typed last time; the code is never stored.
   QString host() const;
   QString port() const;
   void setHost( const QString& aHost );
   void setPort( const QString& aPort );

   // Shares announced on the local network (text, host, port), while finding runs.
   QVariantList found() const;
   Q_INVOKABLE bool startFinding();
   Q_INVOKABLE void stopFinding();
   // Fills host and port from found()[aIndex].
   Q_INVOKABLE void choose( int aIndex );

   // False (with error()) when no root is open or a transfer or share is running. Stops at once
   // otherwise: the share starts listening and the address and code are in the properties.
   Q_INVOKABLE bool startSharing();
   Q_INVOKABLE void stopSharing();

   // Reads the other side and plans into the open root. planned() follows; with ok the items()
   // may be empty (nothing to do).
   Q_INVOKABLE void pull( const QString& aHost, int aPort, const QString& aCode );
   // Writes the systems at aRows (indices into items()). finished() follows, then the open
   // root is reloaded.
   Q_INVOKABLE void apply( const QVariantList& aRows );
   Q_INVOKABLE void cancel() { FCancel = true; }

signals:
   void sharingChanged();
   void itemsChanged();
   void reportChanged();
   void busyChanged();
   void addressChanged();
   void foundChanged();
   void planned( bool aOk );
   void finished( bool aOk );

private:
   void fail( const QString& aError );
   void setBusy( bool aBusy, int aTotal = 0 );
   void post( const QString& aMessage, int aProgress );
   void awake();
   QVector<FoundShare> otherShares() const;
   SyncProgress relay( bool aCount );
   void run( const std::function<void()>& aWork, const std::function<void()>& aDone );

   LibraryController* FLibrary;
   KeepAwake FKeepAwake = nullptr;

   ShareServer* FServer = nullptr;
   ShareFinder FFinder;
   QString FAddress;
   int FPort = 0;
   QString FShareNote;

   std::unique_ptr<ShareClient> FClient;
   RemotePlan FRemote;
   QString FTargetRoot;
   QVariantList FItems;
   QString FNotes, FReport, FError;

   QThread* FThread = nullptr;
   std::function<void()> FDone;
   std::atomic<bool> FCancel{ false };
   bool FBusy = false;
   QString FMessage;
   int FProgress = 0;
   int FTotal = 0;
};
