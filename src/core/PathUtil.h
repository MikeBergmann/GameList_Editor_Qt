#pragma once

#include "Result.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QString>

#include <functional>
#include <optional>

// Gamelists often come from Windows, so a link's case may not match the disk.
// This is the one choke point that falls back to a case-insensitive match.
QString resolvePath( const QString& aPath );

// The file aRelative (a link as the gamelist writes it) names under aSystemDir, with
// its case settled against the disk. Empty for an empty link.
QString physicalPath( const QString& aSystemDir, const QString& aRelative );

// Probed, not assumed from the OS: Linux can mount NTFS, Windows has case-sensitive folders.
bool volumeFoldsCase( const QString& aGamelistPath );

// A key for sets: a bare toLower() is wrong on Linux, where sonic.zip is not Sonic.zip.
QString fileKey( const QString& aPath, bool aFoldsCase );

// Both paths are already clean, as every physical path is.
bool sameFile( const QString& aA, const QString& aB, bool aFoldsCase );

// Limitation: canonicalises only same-named paths, to stay cheap; a symlinked file under
// another name is missed. Upgrade: compare file identity per entry.
bool sameFileOnDisk( const QString& aA, const QString& aB, bool aFoldsCase );

// Whether aPath is aDir or lies under it. Compared by path text: symlinks are not resolved.
bool isInsideDir( const QString& aDir, const QString& aPath );

// Whether aName is exactly one path segment on every platform: appended to a base it cannot
// climb out, become absolute or name a device. For a name that is turned into a new folder.
bool isSafeFolderName( const QString& aName );

// Whether both paths exist and are the same file or folder, symlinks resolved.
bool sameLocation( const QString& aA, const QString& aB );

// Removes a file the user asked to delete: into the trash, or for good where there is
// none (a network share). False when the file is still there.
bool discardFile( const QString& aPath );

// discardFile for each; returns the ones that are still there. Touches no Gamelist, so a
// worker can run it.
QStringList discardFiles( const QStringList& aPaths );

// Tests turn the trash off so they never fill the real one. On by default.
void setTrashEnabled( bool aEnabled );

// Atomic: an Error leaves any existing file at aPath as it was.
Result<> writeFileAtomically( const QString& aPath, const QByteArray& aContent );

// Renames aStaged to aTarget, keeping a replaced aTarget as *.gle-bak (returned; empty if none).
// On an Error aStaged is gone and aTarget is as it was, or the Error names its *.gle-bak.
Result<QString> swapIn( const QString& aStaged, const QString& aTarget );

// Has aWrite fill aTarget.gle-new (false: it failed), then swapIn. Same contract as swapIn;
// aFailure is the Error text when aWrite fails.
Result<QString> stageAndSwap( const QString& aTarget, const QString& aFailure,
                              const std::function<bool( const QString& )>& aWrite );

// For files with several top-level elements (a gamelist beside <alternativeEmulator>,
// es_settings.xml): the wrapper goes after the declaration so its encoding still applies.
QByteArray wrapInRoot( const QByteArray& aXml, QLatin1StringView aRoot );

// Uppercase hex, matching the values already stored in existing gamelists.
// Empty if the file cannot be read.
QString fileHash( const QString& aPath, QCryptographicHash::Algorithm aAlgorithm );

struct FileHashes
{
   QString crc32, md5, sha1;  // uppercase hex; all empty if unreadable
};
// One read of the file feeds all three. Empty when aKeepGoing returned false.
std::optional<FileHashes> fileHashes( const QString& aPath,
                                      const std::function<bool()>& aKeepGoing = {} );
