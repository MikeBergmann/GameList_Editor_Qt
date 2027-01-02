#pragma once

#include "Result.h"
#include "Systems.h"

#include <QByteArray>
#include <QString>
#include <QVector>

#include <functional>

// What a master serves to a target over the network: one system's gamelist and the files it
// refers to, described by name, size and MD5. Nothing here touches the network or the target.

struct SnapshotFile
{
   enum Kind
   {
      Rom,
      Image,
      Video
   };

   Kind kind = Rom;
   QString path;   // relative to the ROM folder (Rom, legacy media) or to SystemEntry::mediaDir
   qint64 size = 0;
   QString md5;    // empty for a ROM unless the snapshot was asked to hash ROMs
};

struct SystemSnapshot
{
   QString folderName;
   SystemKind kind = skOther;
   SystemLayout layout = SystemLayout::Legacy;
   QString romDevice;           // LaunchBox: the ROM folder as the gamelist names it
   QByteArray gamelist;         // the gamelist.xml or platform file as it is on disk
   QVector<SnapshotFile> files;  // a client asks for a file by its index here, never by a path

   QByteArray toJson() const;
   static Result<SystemSnapshot> fromJson( const QByteArray& aJson );
};

// Reads the master only. A game's missing files are left out, not reported: the target
// plans from what is listed.
// Limitation: ROMs are hashed only with aHashRoms, because a library is multi-GB; the target
// compares ROM sizes, as local sync does. Upgrade: hash ROMs lazily when sizes match.
// aKeepGoing is asked before each file; false stops with an Error.
// A LaunchBox system needs its romDir: see setLaunchBoxRomDirs.
Result<SystemSnapshot> buildSnapshot( const SystemEntry& aSystem, bool aHashRoms = false,
                                      const std::function<bool()>& aKeepGoing = {} );

// The absolute path of aFile on the master, or an empty string if it is not one of the
// snapshot's files (an index out of range, a file gone).
QString snapshotFilePath( const SystemEntry& aSystem, const SystemSnapshot& aSnapshot, int aIndex );
