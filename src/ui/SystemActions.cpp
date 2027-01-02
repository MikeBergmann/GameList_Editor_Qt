#include "SystemActions.h"

#include "F_AddRoms.h"
#include "F_Connect.h"
#include "F_LinkMedia.h"
#include "F_Sync.h"
#include "Gamelist.h"
#include "LaunchBoxEdits.h"
#include "LaunchBoxLibrary.h"
#include "MediaOps.h"
#include "PathUtil.h"
#include "ShareClient.h"

#include <algorithm>
#include <atomic>
#include <memory>

#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLocale>
#include <QMessageBox>
#include <QMutex>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>
#include <QTimer>

namespace {

// Drops the games from the gamelist only; no ROM, picture or video file is touched.
ViewUpdate confirmAndRemove( QWidget* aParent, Gamelist& aGamelist, const QVector<int>& aIndexes,
                             const QString& aWhat )
{
   if ( aIndexes.isEmpty() ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral( "Nothing to delete." ) );
      return ViewUpdate::None;
   }

   const auto answer = QMessageBox::question(
      aParent, QStringLiteral( "GameList Editor Qt" ),
      QStringLiteral(
         "Remove %1 game(s) %2 from the gamelist?\n\nNo ROM, picture or video file is deleted." )
         .arg( aIndexes.size() )
         .arg( aWhat ),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
   if ( answer != QMessageBox::Yes )
      return ViewUpdate::None;

   if ( const Result<> removed = aGamelist.removeGames( aIndexes ); !removed ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), removed.error() );
      return ViewUpdate::None;
   }

   return ViewUpdate::Reset;
}

}  // namespace

ViewUpdate addMissingRoms( QWidget* aParent, Gamelist& aGamelist )
{
   const QStringList chosen =
      Frm_AddRoms( aParent ).Execute( aGamelist.romDir(), unlistedRoms( aGamelist ) );
   if ( chosen.isEmpty() )
      return ViewUpdate::None;

   const Result<int> added = aGamelist.addGames( chosen );
   if ( !added ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), added.error() );
      return ViewUpdate::None;
   }

   // Rows are indices into the Gamelist; the model only knows how to reset for added games.
   return added.value() == 0 ? ViewUpdate::None : ViewUpdate::Reset;
}

static bool nothingToDo( QWidget* aParent, const Gamelist& aGamelist, bool aRename )
{
   const QString notice = mediaActionNotice( aGamelist, aRename );
   if ( !notice.isEmpty() )
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ), notice );
   return !notice.isEmpty();
}

ViewUpdate linkExistingMedia( QWidget* aParent, Gamelist& aGamelist )
{
   if ( nothingToDo( aParent, aGamelist, false ) )
      return ViewUpdate::None;

   const QVector<MediaLink> candidates = unlinkedMedia( aGamelist );
   if ( candidates.isEmpty() ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral( "No unlinked picture or video found." ) );
      return ViewUpdate::None;
   }

   const QVector<MediaLink> chosen = Frm_LinkMedia( aParent ).Execute( aGamelist, candidates );
   if ( chosen.isEmpty() )
      return ViewUpdate::None;

   if ( const Result<int> linked = aGamelist.linkMedia( chosen ); !linked ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), linked.error() );
      return ViewUpdate::None;
   }

   // Same games, only their media changed.
   return ViewUpdate::Refresh;
}

ViewUpdate renameMediaAfterRoms( QWidget* aParent, Gamelist& aGamelist )
{
   if ( nothingToDo( aParent, aGamelist, true ) )
      return ViewUpdate::None;

   // Strict is the superset: if it finds nothing, no checkbox state can.
   if ( misnamedMedia( aGamelist, true ).isEmpty() ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral(
                                   "Every picture and video is named after its ROM." ) );
      return ViewUpdate::None;
   }

   const QVector<MediaRename> chosen = Frm_LinkMedia( aParent ).ExecuteRename( aGamelist );
   if ( chosen.isEmpty() )
      return ViewUpdate::None;

   if ( const Result<int> renamed = aGamelist.renameMedia( chosen ); !renamed ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), renamed.error() );
      return ViewUpdate::None;
   }

   return ViewUpdate::Refresh;
}

ViewUpdate shrinkLargeImages( QWidget* aParent, Gamelist& aGamelist )
{
   bool ok = false;
   const double megabytes =
      QInputDialog::getDouble( aParent, QStringLiteral( "Shrink large pictures" ),
                               QStringLiteral( "Shrink pictures larger than (MB):" ), 1.0, 0.1,
                               100.0, 1, &ok );
   if ( !ok )
      return ViewUpdate::None;
   const qint64 maxBytes = qRound64( megabytes * 1024 * 1024 );

   const QVector<OversizedImage> candidates = oversizedImages( aGamelist, maxBytes );
   if ( candidates.isEmpty() ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral( "No picture is over that size." ) );
      return ViewUpdate::None;
   }

   const QVector<OversizedImage> chosen =
      Frm_LinkMedia( aParent ).ExecuteShrink( aGamelist, maxBytes, candidates );
   if ( chosen.isEmpty() )
      return ViewUpdate::None;

   const int total = static_cast<int>( chosen.size() );
   ShrinkReport report;
   runWorker( aParent, QStringLiteral( "Shrinking pictures" ), total,
              [&]( const SyncProgress& aProgress ) {
                 report = shrinkImages( chosen, maxBytes, [&]( int aDone ) {
                    return aProgress(
                       QStringLiteral( "Picture %1 of %2" ).arg( aDone + 1 ).arg( total ) );
                 } );
              } );

   QString text =
      QStringLiteral( "%1 picture(s) shrunk, %2 saved." )
         .arg( report.shrunk )
         .arg( QLocale().formattedDataSize( report.saved, 1, QLocale::DataSizeTraditionalFormat ) );
   if ( !report.problems.isEmpty() )
      text +=
         QStringLiteral( "\n\nNot shrunk:\n%1" ).arg( report.problems.join( QLatin1Char( '\n' ) ) );
   QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ), text );

   // The links are unchanged, but the editor may be showing a picture that just changed.
   return ViewUpdate::Refresh;
}

static ViewUpdate runLaunchBoxTask( QWidget* aParent, Gamelist& aGamelist, LaunchBoxTask aTask )
{
   const QString title = QStringLiteral( "GameList Editor Qt" );
   const Result<LaunchBoxSearch> search = launchBoxSearch( aGamelist, aTask );
   if ( !search ) {
      QMessageBox::information( aParent, title, search.error() );
      return ViewUpdate::None;
   }

   const int total = static_cast<int>( search.value().games.size() );
   bool canceled = false;
   Result<LaunchBoxEdits> found = LaunchBoxEdits();
   runWorker( aParent, QStringLiteral( "Searching the LaunchBox database" ), 0,
              [&]( const SyncProgress& aProgress ) {
                 found = findLaunchBoxEdits( search.value(), [&]( int aDone ) {
                    canceled = !aProgress(
                       QStringLiteral( "Game %1 of %2" ).arg( aDone + 1 ).arg( total ) );
                    return !canceled;
                 } );
              } );
   if ( canceled )
      return ViewUpdate::None;
   if ( !found ) {
      QMessageBox::warning( aParent, title, found.error() );
      return ViewUpdate::None;
   }
   if ( found.value().edits.isEmpty() ) {
      QMessageBox::information( aParent, title,
                                launchBoxTaskNothing( aTask, found.value().notFound ) );
      return ViewUpdate::None;
   }

   const QVector<LaunchBoxEdit> chosen =
      Frm_LinkMedia( aParent ).ExecuteLaunchBox( aTask, found.value() );
   if ( chosen.isEmpty() )
      return ViewUpdate::None;
   const Result<int> changed = applyLaunchBoxEdits( aGamelist, aTask, chosen );
   if ( !changed ) {
      QMessageBox::warning( aParent, title, changed.error() );
      return ViewUpdate::None;
   }
   QMessageBox::information( aParent, title,
                             QStringLiteral( "%1 game(s) changed." ).arg( changed.value() ) );
   return ViewUpdate::Refresh;
}

ViewUpdate linkToDatabase( QWidget* aParent, Gamelist& aGamelist )
{
   return runLaunchBoxTask( aParent, aGamelist, LaunchBoxTask::Link );
}

ViewUpdate useLaunchBoxGenres( QWidget* aParent, Gamelist& aGamelist )
{
   return runLaunchBoxTask( aParent, aGamelist, LaunchBoxTask::Genres );
}

std::optional<SystemKind> chooseSystemKind( QWidget* aParent, const SystemEntry& aSystem )
{
   // The mapping is only consulted for folders the tables do not know, so for a
   // known one it would be saved and then silently ignored.
   if ( kindIsKnown( aSystem ) ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral( "This folder name is already a known system." ) );
      return std::nullopt;
   }

   const QVector<SystemKindChoice> choices = systemKindChoices();
   QStringList labels{ QStringLiteral( "Other (no mapping)" ) };
   int current = 0;
   for ( int i = 0; i < choices.size(); ++i ) {
      labels.append( choices[i].label );
      if ( choices[i].kind == aSystem.kind )
         current = i + 1;
   }

   bool ok = false;
   const QString chosen = QInputDialog::getItem(
      aParent, QStringLiteral( "Set system type" ),
      QStringLiteral( "Treat the folder \"%1\" as:" ).arg( aSystem.folderName ), labels, current,
      false, &ok );
   if ( !ok )
      return std::nullopt;

   const int picked = static_cast<int>( labels.indexOf( chosen ) );
   const SystemKind kind = picked <= 0 ? skOther : choices[picked - 1].kind;
   setSystemMapping( aSystem.folderName, kind );
   return kind;
}

void cleanUpBackups( QWidget* aParent, const Gamelist& aGamelist )
{
   const int found = static_cast<int>( gamelistBackups( aGamelist ).size() );
   if ( found == 0 ) {
      QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                                QStringLiteral( "This system has no gamelist backups." ) );
      return;
   }

   bool ok = false;
   const int keep =
      QInputDialog::getInt( aParent, QStringLiteral( "Clean up backups" ),
                            QStringLiteral( "%1 backup(s) found. Keep the newest:" ).arg( found ),
                            std::min( found, 3 ), 0, found, 1, &ok );
   if ( !ok )
      return;

   const Result<int> removed = deleteOldBackups( aGamelist, keep );
   if ( !removed ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), removed.error() );
      return;
   }
   QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                             QStringLiteral( "%1 backup(s) deleted." ).arg( removed.value() ) );
}

void exportGamesList( QWidget* aParent, const Gamelist& aGamelist, const QStringList& aNames )
{
   const QString path =
      QFileDialog::getSaveFileName( aParent, QStringLiteral( "Export games list" ),
                                    QDir( aGamelist.romDir() )
                                       .filePath( aGamelist.system().folderName +
                                                  QStringLiteral( ".txt" ) ),
                                    QStringLiteral( "Text files (*.txt)" ) );
   if ( path.isEmpty() )
      return;

   QByteArray content;
   for ( const QString& name : aNames )
      content += name.toUtf8() + '\n';

   if ( const Result<> written = writeFileAtomically( path, content ); !written ) {
      QMessageBox::warning( aParent, QStringLiteral( "GameList Editor Qt" ), written.error() );
      return;
   }

   QMessageBox::information( aParent, QStringLiteral( "GameList Editor Qt" ),
                             QStringLiteral( "%1 game(s) exported." ).arg( aNames.size() ) );
}

ViewUpdate deleteOrphans( QWidget* aParent, Gamelist& aGamelist )
{
   return confirmAndRemove( aParent, aGamelist, orphanIndexes( aGamelist ),
                            QStringLiteral( "whose ROM is missing" ) );
}

ViewUpdate deleteDuplicates( QWidget* aParent, Gamelist& aGamelist )
{
   return confirmAndRemove( aParent, aGamelist, duplicateIndexes( aGamelist ),
                            QStringLiteral(
                               "that list a ROM already listed above them (the first stays)" ) );
}

namespace {

void showSyncReport( QWidget* aParent, const SyncReport& aReport )
{
   QStringList summary;
   QStringList details;
   bool failed = false;
   for ( const SystemReport& system : aReport.systems ) {
      if ( system.ok() ) {
         summary << QStringLiteral( "%1: %2 added, %3 updated, %4 media files copied." )
                       .arg( system.name )
                       .arg( system.added )
                       .arg( system.updated )
                       .arg( system.mediaCopied );
      } else {
         failed = true;
         summary << QStringLiteral( "%1: stopped. %2" ).arg( system.name, system.error );
      }
      for ( const QString& line : system.skipped )
         details << QStringLiteral( "%1: %2" ).arg( system.name, line );
   }
   if ( aReport.canceled )
      summary << QStringLiteral( "Canceled. Run the sync again to finish." );

   QMessageBox box( failed || aReport.canceled ? QMessageBox::Warning : QMessageBox::Information,
                    QStringLiteral( "GameList Editor Qt" ), summary.join( QLatin1Char( '\n' ) ),
                    QMessageBox::Ok, aParent );
   if ( !details.isEmpty() )
      box.setDetailedText( details.join( QLatin1Char( '\n' ) ) );
   box.exec();
}

// A LaunchBox library names its ROMs by the device's paths. Asks where that folder is here,
// unless it is known or the library is not LaunchBox.
void askForRomFolder( QWidget* aParent, const QString& aRoot )
{
   QVector<SystemEntry> systems = scanSystems( aRoot );
   applySystemMap( systems );
   const QString device = setLaunchBoxRomDirs( systems );
   if ( device.isEmpty() )
      return;
   const QString here = mapDevicePath( systems.first().romMap, device + QLatin1Char( '/' ) );
   if ( QDir( here ).exists() )
      return;

   QMessageBox box( QMessageBox::Question, QStringLiteral( "GameList Editor Qt" ),
                    QStringLiteral( "The LaunchBox library in %1 has its ROMs in\n%2\non the "
                                    "device. Where is that folder here?\n\nWithout it no ROMs are "
                                    "copied and no games are added." )
                       .arg( QDir::toNativeSeparators( aRoot ), device ),
                    QMessageBox::NoButton, aParent );
   const QPushButton* choose =
      box.addButton( QStringLiteral( "Choose folder..." ), QMessageBox::AcceptRole );
   box.addButton( QStringLiteral( "Continue without" ), QMessageBox::RejectRole );
   box.exec();
   if ( box.clickedButton() != choose )
      return;

   const QString local =
      QFileDialog::getExistingDirectory( aParent,
                                         QStringLiteral( "ROM folder of the LaunchBox library" ),
                                         aRoot );
   if ( !local.isEmpty() )
      setPathMapping( aRoot, { device, local } );
}

}  // namespace

void syncToOtherFolder( QWidget* aParent, const QString& aMasterRoot )
{
   const QString title = QStringLiteral( "GameList Editor Qt" );
   const QString targetRoot =
      QFileDialog::getExistingDirectory( aParent, QStringLiteral( "Sync to folder" ),
                                         QFileInfo( aMasterRoot ).absolutePath() );
   if ( targetRoot.isEmpty() )
      return;

   if ( sameLocation( targetRoot, aMasterRoot ) ) {
      QMessageBox::warning( aParent, title,
                            QStringLiteral( "That is the folder you are syncing from." ) );
      return;
   }

   askForRomFolder( aParent, aMasterRoot );
   askForRomFolder( aParent, targetRoot );

   QVector<SystemEntry> master = scanSystems( aMasterRoot );
   applySystemMap( master );

   SyncPlan plan;
   runWorker( aParent, QStringLiteral( "Analysing" ), 0, [&]( const SyncProgress& aProgress ) {
      plan = planSync( master, targetRoot, [&]( const QString& aMessage, int aDone, int aTotal ) {
         return aProgress( QStringLiteral( "System %1 of %2\n%3" )
                              .arg( aDone + 1 )
                              .arg( aTotal )
                              .arg( aMessage ) );
      } );
   } );
   if ( plan.canceled )
      return;

   if ( plan.systems.isEmpty() ) {
      QMessageBox::information( aParent, title,
                                QStringLiteral( "Nothing to sync: the target is up to date." ) );
      return;
   }

   const SyncPlan chosen = Frm_Sync( aParent ).Execute( plan );
   if ( chosen.systems.isEmpty() )
      return;

   SyncReport report;
   runWorker( aParent, QStringLiteral( "Syncing" ), syncStepCount( chosen ),
              [&]( const SyncProgress& aProgress ) { report = applySync( chosen, aProgress ); } );

   showSyncReport( aParent, report );
}

void runWorker( QWidget* aParent, const QString& aTitle, int aMaximum,
                const std::function<void( const SyncProgress& )>& aWork )
{
   std::atomic<bool> canceled{ false };
   std::atomic<int> steps{ 0 };
   QMutex lock;
   QString message;

   const SyncProgress report = [&]( const QString& aMessage ) {
      {
         const QMutexLocker locker( &lock );
         message = aMessage;
      }
      ++steps;
      return !canceled.load();
   };

   QThread* worker = QThread::create( [&] { aWork( report ); } );
   QEventLoop loop;
   QObject::connect( worker, &QThread::finished, &loop, &QEventLoop::quit );
   worker->start();

   // Not QProgressDialog::setMinimumDuration: until the dialog shows, the window is not modal and
   // the nested loop would deliver clicks to the window under this suspended call.
   if ( !worker->wait( QDeadlineTimer( 400 ) ) ) {
      QProgressDialog dialog( aTitle, QStringLiteral( "Cancel" ), 0, aMaximum, aParent );
      dialog.setWindowTitle( aTitle );
      dialog.setWindowModality( Qt::WindowModal );
      dialog.setMinimumDuration( 0 );
      dialog.setMinimumWidth( 420 );
      dialog.setAutoClose( false );
      dialog.setAutoReset( false );
      dialog.setValue( 0 );
      QObject::connect( &dialog, &QProgressDialog::canceled, &dialog,
                        [&canceled] { canceled = true; } );

      QTimer repaint;
      QObject::connect( &repaint, &QTimer::timeout, &dialog, [&] {
         const QMutexLocker locker( &lock );
         if ( aMaximum > 0 )
            dialog.setValue( qMin( steps.load(), aMaximum ) );
         dialog.setLabelText( message );
      } );
      repaint.start( 100 );
      loop.exec();
      worker->wait();
   }
   delete worker;
}

QString pullFromOtherInstance( QWidget* aParent, const QString& aOpenRoot )
{
   const QString title = QStringLiteral( "GameList Editor Qt" );
   Frm_Connect connectDialog( aParent );
   if ( !connectDialog.Execute() )
      return {};

   const QString targetRoot =
      !aOpenRoot.isEmpty()
         ? aOpenRoot
         : QFileDialog::getExistingDirectory( aParent, QStringLiteral( "Sync into folder" ),
                                              QDir::homePath() );
   if ( targetRoot.isEmpty() )
      return {};

   askForRomFolder( aParent, targetRoot );

   const ShareClient client( connectDialog.host(), connectDialog.port(), connectDialog.code() );
   RemotePlan prepared;
   runWorker( aParent, QStringLiteral( "Reading the other device" ), 0,
              [&]( const SyncProgress& aProgress ) {
                 prepared = planRemote( client, targetRoot, aProgress );
              } );
   if ( prepared.plan.canceled )
      return {};
   if ( !prepared.error.isEmpty() ) {
      QMessageBox::warning( aParent, title, prepared.error );
      return {};
   }
   if ( prepared.plan.systems.isEmpty() ) {
      QMessageBox::information( aParent, title,
                                QStringLiteral( "Nothing to sync: the target is up to date." ) );
      return {};
   }

   const SyncPlan chosen = Frm_Sync( aParent ).Execute( prepared.plan );
   if ( chosen.systems.isEmpty() )
      return {};

   SyncReport report;
   runWorker( aParent, QStringLiteral( "Syncing" ), syncStepCount( chosen ),
              [&]( const SyncProgress& aProgress ) {
                 report = applySync( chosen, aProgress, [&]( const SystemPlan& aSystem ) {
                    return prepared.sources.value( aSystem.pair.source.folderName ).get();
                 } );
              } );

   showSyncReport( aParent, report );
   return targetRoot;
}
