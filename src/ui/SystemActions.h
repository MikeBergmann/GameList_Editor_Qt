#pragma once

#include "Sync.h"
#include "Systems.h"

#include <functional>
#include <optional>

#include <QStringList>

class Gamelist;
class QWidget;

// What the window's views owe after a command.
//   None:    nothing changed.
//   Refresh: same games, new content: repaint.
//   Reset:   games added or removed, indices shifted: views start over.
enum class ViewUpdate
{
   None,
   Refresh,
   Reset,
};

// A command: asks the user, edits the gamelist, reports the view update owed.
// The caller guards unsaved edits first.
using SystemAction = ViewUpdate ( * )( QWidget* aParent, Gamelist& aGamelist );

ViewUpdate addMissingRoms( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate linkExistingMedia( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate renameMediaAfterRoms( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate shrinkLargeImages( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate linkToDatabase( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate useLaunchBoxGenres( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate deleteOrphans( QWidget* aParent, Gamelist& aGamelist );
ViewUpdate deleteDuplicates( QWidget* aParent, Gamelist& aGamelist );

// Runs aWork on a worker thread under a progress dialog. Its callback returns false once the
// user cancels. aMaximum 0 shows a busy bar. Work done within 400 ms shows no dialog.
void runWorker( QWidget* aParent, const QString& aTitle, int aMaximum,
                const std::function<void( const SyncProgress& )>& aWork );

// Asks which system the folder is, saves the mapping and returns the kind (skOther forgets
// it). Empty when the user cancels or the folder name is already a known system.
std::optional<SystemKind> chooseSystemKind( QWidget* aParent, const SystemEntry& aSystem );

// Touches no game, so it never owes the views anything and needs no save-first guard.
void cleanUpBackups( QWidget* aParent, const Gamelist& aGamelist );

// Writes aNames, one per line, to a file the user picks. Touches no game, like cleanUpBackups.
void exportGamesList( QWidget* aParent, const Gamelist& aGamelist, const QStringList& aNames );

// A LaunchBox library names its ROMs by the device's paths. Asks where that folder is here,
// unless it is known or the library is not LaunchBox.
void askForRomFolder( QWidget* aParent, const QString& aRoot );

// Reviews, then syncs the systems under aMasterRoot into a root the user picks. Reads the
// master's files from disk, so the caller guards unsaved edits first.
void syncToOtherFolder( QWidget* aParent, const QString& aMasterRoot );

// Reads another instance's shared library (address and pairing code asked first), reviews, then
// syncs it into aOpenRoot, or into a root the user picks when that is empty, on a worker thread.
// Returns that root, empty when nothing was done, so the caller can reload it if it is the open
// one.
QString pullFromOtherInstance( QWidget* aParent, const QString& aOpenRoot );
