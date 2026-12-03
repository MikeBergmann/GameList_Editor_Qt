#pragma once

#include "MasterSource.h"
#include "Snapshot.h"
#include "Systems.h"

#include <QHash>
#include <QTemporaryDir>

#include <functional>
#include <memory>

// A master known only by its snapshot. A temp folder mirrors it with empty files, so a Gamelist
// loaded from system() sees the master's layout; sizes and hashes come from the snapshot and
// bytes are fetched on demand. Disc descriptions (.cue, .m3u, .gdi) are fetched at once,
// because the files a ROM needs are read from them.
// Limitation: the mirror's volume decides filename case matching, not the master's. A master
// files list that differs only in case is not told apart on a case-folding volume.
class SnapshotSource : public MasterSource
{
public:
   // Writes the file at aIndex of the snapshot to aDestination.
   using Fetcher = std::function<Result<>( int aIndex, const QString& aDestination )>;

   static Result<std::shared_ptr<SnapshotSource>> open( const SystemSnapshot& aSnapshot,
                                                        const Fetcher& aFetch );

   // The entry to plan from: pair it with a target and the plan reads the mirror.
   const SystemEntry& system() const { return FSystem; }

   qint64 size( const QString& aPath ) const override;
   QString md5( const QString& aPath ) const override;
   Result<QString> materialize( const QString& aPath ) override;
   void release( const QString& aPath ) override;

private:
   SnapshotSource() = default;

   int indexOf( const QString& aPath ) const;

   QTemporaryDir FDir;
   SystemEntry FSystem;
   SystemSnapshot FSnapshot;
   Fetcher FFetch;
   bool FFoldsCase = false;
   QHash<QString, int> FIndex;  // fileKey of the mirror path -> snapshot index
   QHash<QString, QString> FFetched;  // fileKey of the mirror path -> the downloaded copy
};
