#include "SyncController.h"

#include "LibraryController.h"
#include "Resources.h"
#include "ShareDiscovery.h"
#include "ShareServer.h"
#include "SyncText.h"

#include <QHostAddress>
#include <QNetworkInterface>
#include <QSettings>
#include <QThread>
#include <algorithm>
#include <functional>

namespace {

QString describe( const SystemPlan& aSystem )
{
   int added = 0;
   for ( const SyncGame& game : aSystem.games )
      added += game.targetIndex < 0;

   QString text = QStringLiteral( "%1: %2 new, %3 updated, %4 unchanged" )
                     .arg( aSystem.pair.source.folderName )
                     .arg( added )
                     .arg( aSystem.games.size() - added )
                     .arg( aSystem.unchanged );
   if ( aSystem.createTarget )
      text += QStringLiteral( " (system is new here)" );
   if ( !aSystem.problems.isEmpty() )
      text += QStringLiteral( ", %1 problem(s)" ).arg( aSystem.problems.size() );
   return text;
}

QString notesOf( const SyncPlan& aPlan )
{
   QStringList lines;
   for ( const SystemPlan& system : aPlan.systems ) {
      const QString& name = system.pair.source.folderName;
      for ( const QString& problem : system.problems )
         lines << QStringLiteral( "%1: %2" ).arg( name, problem );
      if ( !system.targetOnly.isEmpty() )
         lines << QStringLiteral( "%1: %2 game(s) only here are kept." )
                     .arg( name )
                     .arg( system.targetOnly.size() );
   }
   return lines.join( QLatin1Char( '\n' ) );
}

QString reportText( const SyncReport& aReport )
{
   QStringList lines;
   for ( const SystemReport& system : aReport.systems ) {
      if ( system.ok() ) {
         lines << QStringLiteral( "%1: %2 added, %3 updated, %4 media files copied." )
                     .arg( system.name )
                     .arg( system.added )
                     .arg( system.updated )
                     .arg( system.mediaCopied );
      } else {
         lines << QStringLiteral( "%1: stopped. %2" ).arg( system.name, system.error );
      }
      for ( const QString& skipped : system.skipped )
         lines << QStringLiteral( "%1: %2" ).arg( system.name, skipped );
   }
   if ( aReport.canceled )
      lines << QStringLiteral( "Canceled. Run the sync again to finish." );
   return lines.join( QLatin1Char( '\n' ) );
}

}  // namespace

SyncController::SyncController( LibraryController* aLibrary, QObject* aParent )
   : QObject( aParent ), FLibrary( aLibrary )
{
   connect( &FFinder, &ShareFinder::changed, this, &SyncController::foundChanged );
   connect( this, &SyncController::sharingChanged, this, &SyncController::foundChanged );
}

QVector<FoundShare> SyncController::otherShares() const
{
   QVector<FoundShare> shares = FFinder.shares();
   if ( !FServer )
      return shares;
   const QList<QHostAddress> own = QNetworkInterface::allAddresses();
   shares.erase( std::remove_if( shares.begin(), shares.end(),
                                 [&]( const FoundShare& aShare ) {
                                    return aShare.port == FPort &&
                                           own.contains( QHostAddress( aShare.host ) );
                                 } ),
                 shares.end() );
   return shares;
}

QVariantList SyncController::found() const
{
   QVariantList list;
   for ( const FoundShare& share : otherShares() ) {
      list << QVariantMap{
         { QStringLiteral( "text" ),
           QStringLiteral( "%1 (%2:%3)" ).arg( share.name, share.host ).arg( share.port ) },
         { QStringLiteral( "host" ), share.host },
         { QStringLiteral( "port" ), share.port }
      };
   }
   return list;
}

bool SyncController::startFinding()
{
   const Result<quint16> port = FFinder.start( Cst_DiscoveryPort );
   if ( !port )
      fail( port.error() );
   return bool( port );
}

void SyncController::stopFinding()
{
   FFinder.stop();
}

void SyncController::choose( int aIndex )
{
   const QVector<FoundShare> shares = otherShares();
   if ( aIndex < 0 || aIndex >= shares.size() )
      return;
   setHost( shares.at( aIndex ).host );
   setPort( QString::number( shares.at( aIndex ).port ) );
}

SyncController::~SyncController()
{
   FCancel = true;
   if ( FThread )
      FThread->wait();
   // The sources fetch through the client.
   FRemote = RemotePlan();
}

QString SyncController::shareCode() const
{
   return FServer ? FServer->pairingCode() : QString();
}

QString SyncController::host() const
{
   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   return settings.value( Cst_IniShareHost ).toString();
}

QString SyncController::port() const
{
   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   return settings.value( Cst_IniSharePort ).toString();
}

void SyncController::setHost( const QString& aHost )
{
   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   settings.setValue( Cst_IniShareHost, aHost.trimmed() );
   emit addressChanged();
}

void SyncController::setPort( const QString& aPort )
{
   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   settings.setValue( Cst_IniSharePort, aPort.trimmed() );
   emit addressChanged();
}

void SyncController::awake()
{
   if ( FKeepAwake )
      FKeepAwake( FBusy || FServer != nullptr );
}

void SyncController::fail( const QString& aError )
{
   FError = aError;
   FReport.clear();
   emit reportChanged();
}

void SyncController::setBusy( bool aBusy, int aTotal )
{
   FBusy = aBusy;
   FTotal = aTotal;
   FProgress = 0;
   FMessage.clear();
   awake();
   emit busyChanged();
}

SyncProgress SyncController::relay( bool aCount )
{
   const auto steps = std::make_shared<std::atomic<int>>( 0 );
   return [this, steps, aCount]( const QString& aMessage ) {
      const int done = aCount ? ++*steps : 0;
      QMetaObject::invokeMethod(
         this,
         [this, aMessage, done] {
            FMessage = aMessage;
            if ( done > 0 )
               FProgress = qMin( done, FTotal );
            emit busyChanged();
         },
         Qt::QueuedConnection );
      return !FCancel.load();
   };
}

void SyncController::run( const std::function<void()>& aWork, const std::function<void()>& aDone )
{
   FCancel = false;
   FThread = QThread::create( aWork );
   FThread->setParent( this );
   connect( FThread, &QThread::finished, this, [this, aDone] {
      FThread->deleteLater();
      FThread = nullptr;
      aDone();
   } );
   FThread->start();
}

bool SyncController::startSharing()
{
   if ( FBusy || FServer ) {
      fail( QStringLiteral( "Another sync is running." ) );
      return false;
   }
   const QString root = FLibrary->rootPath();
   if ( root.isEmpty() ) {
      fail( QStringLiteral( "Choose a folder first." ) );
      return false;
   }

   QVector<SystemEntry> systems = scanSystems( root );
   applySystemMap( systems );
   auto* server = new ShareServer( systems, this );
   const Result<quint16> port = server->start();
   if ( !port ) {
      delete server;
      fail( port.error() );
      return false;
   }

   FServer = server;
   FPort = port.value();
   auto* announcer =
      new ShareAnnouncer( shareDisplayName(), port.value(), Cst_DiscoveryPort, {}, server );
   announcer->start();
   FShareNote.clear();
   QStringList addresses;
   for ( const QHostAddress& address : QNetworkInterface::allAddresses() ) {
      if ( address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback() )
         addresses << address.toString();
   }
   FAddress = addresses.isEmpty() ? QStringLiteral( "(no network found)" )
                                  : addresses.join( QStringLiteral( ", " ) );
   connect( server, &ShareServer::locked, this, [this, announcer] {
      announcer->stop();
      FShareNote =
         QStringLiteral( "Too many wrong codes: sharing has stopped. Share again for a new code." );
      emit sharingChanged();
   } );

   FError.clear();
   awake();
   emit sharingChanged();
   return true;
}

void SyncController::stopSharing()
{
   if ( !FServer )
      return;
   FServer->stop();
   FServer->deleteLater();
   FServer = nullptr;
   FShareNote.clear();
   awake();
   emit sharingChanged();
}

void SyncController::pull( const QString& aHost, int aPort, const QString& aCode )
{
   FItems.clear();
   FNotes.clear();
   FReport.clear();
   FError.clear();
   emit itemsChanged();

   if ( FBusy || FServer ) {
      fail( QStringLiteral( "Another sync is running." ) );
      emit planned( false );
      return;
   }
   FTargetRoot = FLibrary->rootPath();
   if ( FTargetRoot.isEmpty() ) {
      fail( QStringLiteral( "Choose a folder first." ) );
      emit planned( false );
      return;
   }
   if ( aHost.trimmed().isEmpty() || aPort < 1 || aPort > 65535 || aCode.trimmed().isEmpty() ) {
      fail( QStringLiteral( "Enter the address, port and pairing code the other device shows." ) );
      emit planned( false );
      return;
   }

   FRemote = RemotePlan();
   FClient = std::make_unique<ShareClient>( aHost.trimmed(), static_cast<quint16>( aPort ), aCode );
   setBusy( true );

   const auto result = std::make_shared<RemotePlan>();
   const ShareClient* client = FClient.get();
   const QString root = FTargetRoot;
   const SyncProgress progress = relay( false );
   run( [result, client, root, progress] { *result = planRemote( *client, root, progress ); },
        [this, result] {
           FRemote = std::move( *result );
           setBusy( false );
           if ( FRemote.plan.canceled ) {
              fail( QStringLiteral( "Canceled." ) );
              emit planned( false );
              return;
           }
           if ( !FRemote.error.isEmpty() ) {
              fail( FRemote.error );
              emit planned( false );
              return;
           }

           for ( const SystemPlan& system : std::as_const( FRemote.plan.systems ) ) {
              FItems.append( QVariantMap{ { QStringLiteral( "text" ), describe( system ) },
                                          { QStringLiteral( "details" ), syncDetails( system ) },
                                          { QStringLiteral( "enabled" ), !system.isEmpty() } } );
           }
           FNotes = notesOf( FRemote.plan );
           emit itemsChanged();
           emit planned( true );
        } );
}

void SyncController::apply( const QVariantList& aRows )
{
   if ( FBusy || FServer )
      return;

   auto chosen = std::make_shared<SyncPlan>();
   for ( const QVariant& row : aRows ) {
      const int at = row.toInt();
      if ( at >= 0 && at < FRemote.plan.systems.size() && !FRemote.plan.systems.at( at ).isEmpty() )
         chosen->systems.append( FRemote.plan.systems.at( at ) );
   }
   if ( chosen->systems.isEmpty() ) {
      fail( QStringLiteral( "Nothing chosen." ) );
      emit finished( false );
      return;
   }

   FError.clear();
   setBusy( true, syncStepCount( *chosen ) );
   const auto report = std::make_shared<SyncReport>();
   const auto sources = FRemote.sources;
   const SyncProgress progress = relay( true );
   run(
      [chosen, report, sources, progress] {
         for ( const SystemPlan& system : chosen->systems ) {
            report->systems.append(
               applySystem( system, progress,
                            sources.value( system.pair.source.folderName ).get() ) );
            if ( report->systems.last().canceled ) {
               report->canceled = true;
               break;
            }
         }
      },
      [this, report] {
         FProgress = FTotal;
         setBusy( false );
         FLibrary->openRoot( FTargetRoot );
         bool ok = !report->canceled;
         for ( const SystemReport& system : std::as_const( report->systems ) )
            ok = ok && system.ok();
         FReport = reportText( *report );
         FError.clear();
         FItems.clear();
         emit itemsChanged();
         emit reportChanged();
         emit finished( ok );
      } );
}
