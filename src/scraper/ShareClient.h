#pragma once

#include "Result.h"
#include "Snapshot.h"
#include "SnapshotSource.h"
#include "Sync.h"
#include "Systems.h"

#include <QHash>
#include <QString>
#include <QVector>

#include <memory>

// Reads another instance's ShareServer. Every call blocks until the answer is complete, so
// run it on a worker thread (a phone's UI thread is killed after about 5 s). Each call runs
// its own event loop on the calling thread. The system proxy is not used: the host is local.
class ShareClient
{
public:
   struct RemoteSystem
   {
      QString folder;
      SystemKind kind = skOther;
   };

   ShareClient( QString aHost, quint16 aPort, QString aPairingCode );

   Result<QVector<RemoteSystem>> systems() const;
   Result<SystemSnapshot> snapshot( int aSystem ) const;

   // Writes file aFile of the n-th system's snapshot to aDestination, which must come out
   // aExpectedSize long. A failed download leaves no file.
   Result<> download( int aSystem, int aFile, const QString& aDestination,
                      qint64 aExpectedSize ) const;

private:
   // aPath may carry a query.
   Result<QByteArray> get( const QString& aPath, const QString& aSinkPath = {},
                           qint64 aExpectedSize = -1 ) const;

   QString FHost;
   quint16 FPort = 0;
   QByteArray FCode;
};

// The snapshot of the n-th remote system as a master for planSystem / applySystem. aClient
// must outlive the source.
Result<std::shared_ptr<SnapshotSource>> openRemoteSource( const ShareClient& aClient, int aSystem );

// What a pull needs from the other instance: every system opened as a source, and the plan
// against the folders under aTargetRoot. Blocks like ShareClient; the progress callback
// returns false to cancel, which gives a plan with canceled set. aClient must outlive the sources.
struct RemotePlan
{
   QString error;  // set: nothing was planned
   QHash<QString, std::shared_ptr<SnapshotSource>> sources;  // by the master's folder name
   SyncPlan plan;
};

RemotePlan planRemote( const ShareClient& aClient, const QString& aTargetRoot,
                       const SyncProgress& aProgress );
