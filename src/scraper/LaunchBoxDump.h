#pragma once

#include "LaunchBoxDb.h"
#include "Result.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

class QNetworkReply;
class QSaveFile;
class QThread;

// Keeps a local copy of LaunchBox's Metadata.zip, unpacked, in a cache folder. Asynchronous, on
// the calling thread; only inflating and reading the index run on a worker. The zip is deleted
// after unpacking. The unpacked files are rewritten in place: close any reader before refresh().
class LaunchBoxDump : public QObject
{
   Q_OBJECT

public:
   explicit LaunchBoxDump( const QString& aCacheDir, QObject* aParent = nullptr );
   ~LaunchBoxDump() override;

   // <CacheLocation>/launchbox
   static QString defaultCacheDir();
   // The XML files we read: Metadata.xml, Files.xml, Mame.xml.
   static QStringList fileNames();

   QString filePath( const QString& aName ) const;
   // Every file of fileNames() is present.
   bool isCached() const;
   bool busy() const { return FBusy; }

   // For tests.
   void setUrl( const QUrl& aUrl ) { FUrl = aUrl; }

   // Calls aDone at once when aPlatform's index is in memory or the request cannot start (no
   // platform, no dump, busy); else later on this thread. Callers rely on the immediate call.
   using IndexDone = std::function<void( const Result<std::shared_ptr<const LaunchBoxDb>>& )>;
   void withIndex( const QString& aPlatform, IndexDone aDone );

   // Does nothing while busy(). Sends the stored ETag / Last-Modified, so an unchanged dump
   // costs no download. Exactly one of finished() / failed() follows.
   void refresh();

signals:
   // aTotal is -1 when the server did not say.
   void downloadProgress( qint64 aReceived, qint64 aTotal );
   void unpacking();
   // aUpdated is false when the cached copy was already current.
   void finished( bool aUpdated );
   void failed( const QString& aMessage );

private:
   void onDownloaded( QNetworkReply* aReply );
   void unpack();
   void fail( const QString& aMessage );

   QString FCacheDir;
   QUrl FUrl;
   QNetworkAccessManager FManager{ this };
   QNetworkReply* FReply = nullptr;
   std::unique_ptr<QSaveFile> FZip;
   QThread* FThread = nullptr;
   std::atomic<bool> FCancel{ false };
   std::shared_ptr<const LaunchBoxDb> FIndex;
   // Limitation: one platform's index at a time; the Arcade one is the biggest.
   QString FIndexPlatform;
   QString FWriteError;
   QString FETag;
   QString FModified;
   bool FBusy = false;
};
