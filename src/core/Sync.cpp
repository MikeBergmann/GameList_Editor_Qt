#include "Sync.h"

#include "Gamelist.h"
#include "LaunchBoxLibrary.h"
#include "PathUtil.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <algorithm>

namespace {

bool isLaunchBox( const SystemEntry& aSystem )
{
   return aSystem.layout == SystemLayout::LaunchBox;
}

// QDir alone would fail on Windows, where a device path ("/storage/...") is not absolute.
QString relativeRom( const Gamelist& aList, const QString& aPhysicalPath )
{
   const QString prefix = aList.romDir() + QLatin1Char( '/' );
   return aPhysicalPath.startsWith( prefix )
             ? aPhysicalPath.mid( prefix.size() )
             : QDir( aList.romDir() ).relativeFilePath( aPhysicalPath );
}

// By the file's case on disk, so a Windows link matches the file a sync copied.
QString romKey( const Gamelist& aList, const QString& aPhysicalPath, bool aFoldsCase )
{
   return fileKey( relativeRom( aList, aPhysicalPath ), aFoldsCase );
}

QString romLinkOf( const Gamelist& aList, const Game& aGame )
{
   return isLaunchBox( aList.system() ) ? relativeRom( aList, aGame.physicalRomPath )
                                        : aGame.romPath;
}

// Whether ROMs can be read from, or put into, a system's ROM folder. Only a LaunchBox library
// can be here without its card.
bool romsReachable( const SystemEntry& aSystem, const QString& aRomDir )
{
   return !isLaunchBox( aSystem ) ||
          ( !aSystem.romDir.isEmpty() &&
            ( QFileInfo( aRomDir ).isDir() || QFileInfo( QFileInfo( aRomDir ).path() ).isDir() ) );
}

// The platform name in a new LaunchBox file.
QString launchBoxPlatform( const SystemEntry& aSystem )
{
   const QString name = QLatin1String( systemInfo( aSystem.kind ).lbName );
   return name.isEmpty() ? aSystem.folderName : name;
}

// aValue after being written to and read from a file of aLayout, which may keep less of it.
QString asStored( SystemLayout aLayout, GameFieldSet aField, const QString& aValue )
{
   for ( const GamelistFormat::TextTag& text : gamelistFormat( aLayout ).texts ) {
      if ( text.field == aField )
         return text.toFile && text.toDisplay ? text.toDisplay( text.toFile( aValue ) ) : aValue;
   }
   return aValue;
}

// Limitation: ES writes "us", LaunchBox "North America", so the region stays out between them.
// Upgrade: a mapping table.
GameFieldSet fieldsBetween( SystemLayout aSource, SystemLayout aTarget )
{
   if ( ( aSource == SystemLayout::LaunchBox ) != ( aTarget == SystemLayout::LaunchBox ) )
      return syncedFields() & ~GameFieldSet( gfRegion );
   return aSource == SystemLayout::LaunchBox ? syncedFields() | gfDatabaseId : syncedFields();
}

// Whether a gamelist's genre says no more than LaunchBox's: "Plattform" is in "Action; Platform",
// which may come from its database, and no sync may turn one into the other.
bool sameGenre( const QString& aTarget, const QString& aGamelist, const QString& aLaunchBox )
{
   const QString separator = QStringLiteral( "; " );
   const QStringList known = launchBoxGenres( aLaunchBox ).split( separator );
   const QStringList wanted = launchBoxGenres( aGamelist ).split( separator, Qt::SkipEmptyParts );
   return !launchBoxGenres( aTarget ).isEmpty() &&
          std::all_of( wanted.cbegin(), wanted.cend(),
                       [&]( const QString& aGenre ) { return known.contains( aGenre ); } );
}

// Not what the master leaves empty, nor what only one layout cannot store: "1-4" players is 4
// in LaunchBox, and syncing that back must not cost the 1.
GameFieldSet differingFields( const Game& aTarget, const GameFields& aSource,
                              SystemLayout aSourceLayout, SystemLayout aTargetLayout )
{
   GameFieldSet fields =
      changedFields( aTarget, aSource ) & fieldsBetween( aSourceLayout, aTargetLayout );
   const GameFields target = gameFields( aTarget );
   for ( const GamelistFormat::TextTag& text : gamelistFormat( aTargetLayout ).texts ) {
      if ( !text.value || !( fields & text.field ) )
         continue;
      const QString& from = aSource.*text.value;
      const QString& to = target.*text.value;
      const QString stored = asStored( aTargetLayout, text.field, from );
      if ( stored.isEmpty() || stored == to || asStored( aSourceLayout, text.field, to ) == from )
         fields &= ~text.field;
   }
   const bool toLaunchBox = aTargetLayout == SystemLayout::LaunchBox;
   if ( ( fields & gfGenre ) && toLaunchBox != ( aSourceLayout == SystemLayout::LaunchBox ) &&
        sameGenre( target.genre, toLaunchBox ? aSource.genre : target.genre,
                   toLaunchBox ? target.genre : aSource.genre ) )
      fields &= ~GameFieldSet( gfGenre );
   return fields;
}

// A duplicate on the list: the last one wins.
QHash<QString, int> romIndex( const Gamelist& aList, bool aFoldsCase )
{
   QHash<QString, int> keys;
   for ( int i = 0; i < aList.count(); ++i )
      keys.insert( romKey( aList, aList.at( i ).physicalRomPath, aFoldsCase ), i );
   return keys;
}

// Same size, then same MD5. A missing target differs.
bool mediaDiffers( const MasterSource& aMaster, const QString& aSource, const QString& aTarget )
{
   const QFileInfo target( aTarget );
   if ( !target.exists() || target.size() != aMaster.size( aSource ) )
      return true;
   return aMaster.md5( aSource ) != fileHash( aTarget, QCryptographicHash::Md5 );
}

struct MediaVerdict
{
   bool copy = false;
   QString problem;
};

// aTargetGame is null for a game the target does not have yet.
MediaVerdict judgeMedia( const MasterSource& aMaster, const Game& aSource, const Game* aTargetGame,
                         bool aIsImage, bool aTargetEsde )
{
   const bool sourceMissing = aIsImage ? aSource.missingImage : aSource.missingVideo;
   if ( sourceMissing )
      return {};

   const QString& source = aIsImage ? aSource.physicalImagePath : aSource.physicalVideoPath;
   const QString suffix = QFileInfo( source ).suffix();
   const bool unreadable = aTargetEsde && esdeMediaSuffix( aIsImage, suffix ).isEmpty();

   // A video ES-DE cannot play is left out; a picture is converted on the way in.
   if ( unreadable && !aIsImage )
      return {
         false, QStringLiteral( "%1: ES-DE cannot play the .%2 video." ).arg( aSource.name, suffix )
      };

   const bool targetMissing =
      !aTargetGame || ( aIsImage ? aTargetGame->missingImage : aTargetGame->missingVideo );
   if ( targetMissing )
      return { true, {} };

   // Limitation: a converted picture can no longer be compared with its source, so it is copied
   // only when absent. Upgrade: remember the source hash on the target.
   if ( unreadable )
      return {};

   return { mediaDiffers( aMaster, source,
                          aIsImage ? aTargetGame->physicalImagePath
                                   : aTargetGame->physicalVideoPath ),
            {} };
}

// Why a master game stays off the plan; empty when it can go on.
QString rejection( const Game& aSource, const QString& aRomLink, bool aDuplicate, bool aOnTarget )
{
   if ( QDir::isAbsolutePath( aRomLink ) || aRomLink.startsWith( QLatin1Char( '/' ) ) )
      return QStringLiteral( "%1: the path %2 is absolute and cannot be matched." )
         .arg( aSource.name, aSource.romPath );

   if ( aDuplicate )
      return QStringLiteral( "%1: %2 is listed more than once on the master; the first is used." )
         .arg( aSource.name, aSource.romPath );

   if ( aOnTarget )
      return {};

   if ( aSource.isOrphan )
      return QStringLiteral( "%1: the ROM %2 is missing on the master." )
         .arg( aSource.name, aSource.romPath );

   // Limitation: addGames takes files only. Upgrade: let it add a folder ROM.
   if ( QFileInfo( aSource.physicalRomPath ).isDir() )
      return QStringLiteral( "%1: %2 is a folder ROM; folder ROMs are not synced." )
         .arg( aSource.name, aSource.romPath );

   return {};
}

// What one master game needs on the target (aTargetIndex -1: it is new there). The problems
// of its ROM files and media, and the ROM bytes, are added to aPlan.
SyncGame planGame( SystemPlan& aPlan, const MasterSource& aSource, const Gamelist& aMaster,
                   const Gamelist& aTarget, int aSourceIndex, int aTargetIndex )
{
   const Game& source = aMaster.at( aSourceIndex );
   SyncGame game;
   game.sourceIndex = aSourceIndex;
   game.targetIndex = aTargetIndex;
   game.name = source.name;
   game.romLink = romLinkOf( aMaster, source );

   const SystemLayout from = aPlan.pair.source.layout;
   const SystemLayout to = aPlan.pair.target.layout;
   const GameFields values = gameFields( source );
   game.fields = aTargetIndex < 0 ? filledFields( values ) & fieldsBetween( from, to )
                                  : differingFields( aTarget.at( aTargetIndex ), values, from, to );

   if ( aPlan.copyRoms && !source.isOrphan ) {
      game.rom = planRomCopy( aMaster.romDir(), aPlan.targetRomDir, game.romLink, aSource );
      aPlan.problems << game.rom.problems;
      aPlan.romBytes += game.rom.bytes;
   }

   const Game* existing = aTargetIndex < 0 ? nullptr : &aTarget.at( aTargetIndex );
   const bool targetEsde = aPlan.pair.target.layout == SystemLayout::Esde;
   for ( const bool isImage : { true, false } ) {
      const MediaVerdict verdict = judgeMedia( aSource, source, existing, isImage, targetEsde );
      if ( !verdict.problem.isEmpty() )
         aPlan.problems << verdict.problem;
      if ( !verdict.copy )
         continue;
      ( isImage ? game.imageSource : game.videoSource ) =
         isImage ? source.physicalImagePath : source.physicalVideoPath;
   }
   return game;
}

using Proceed = std::function<bool( const QString& )>;

Result<> checkMasterUnchanged( const SystemPlan& aPlan, const Gamelist& aMaster )
{
   for ( const SyncGame& game : aPlan.games ) {
      if ( game.sourceIndex < 0 || game.sourceIndex >= aMaster.count() ||
           romLinkOf( aMaster, aMaster.at( game.sourceIndex ) ) != game.romLink )
         return Error{ QStringLiteral(
                          "The master's %1 changed since the plan was made. Plan again." )
                          .arg( aPlan.pair.source.folderName ) };
   }
   return {};
}

// Loads the target and checks that every game the plan matched is still the same ROM.
Result<> loadTarget( const SystemPlan& aPlan, const Gamelist& aMaster, Gamelist& aTarget )
{
   if ( const Result<> loaded = aTarget.load( aPlan.pair.target, true ); !loaded )
      return loaded;

   const bool foldsCase = aTarget.foldsCase();
   for ( const SyncGame& game : aPlan.games ) {
      if ( game.targetIndex < 0 )
         continue;
      if ( game.targetIndex >= aTarget.count() ||
           romKey( aTarget, aTarget.at( game.targetIndex ).physicalRomPath, foldsCase ) !=
              romKey( aMaster, aMaster.at( game.sourceIndex ).physicalRomPath, foldsCase ) )
         return Error{ QStringLiteral( "%1 changed since the plan was made. Plan again." )
                          .arg( aPlan.pair.source.folderName ) };
   }
   return {};
}

Result<> copyPlannedRoms( const SystemPlan& aPlan, MasterSource& aSource, const Proceed& aProceed )
{
   QVector<RomFile> files;
   for ( const SyncGame& game : aPlan.games )
      files += game.rom.files;
   if ( !aPlan.copyRoms || files.isEmpty() )
      return {};

   if ( const Result<> space = checkFreeSpace( aPlan.targetRomDir, aPlan.romBytes ); !space )
      return space;

   // One file at a time: a remote source holds only the file being copied.
   for ( const RomFile& file : files ) {
      const Result<QString> local = aSource.materialize( file.source );
      if ( !local )
         return local;

      RomFile staged = file;
      staged.source = local.value();
      const Result<> copied = copyRomFiles( { staged }, [&]( const RomFile& ) {
         return aProceed(
            QStringLiteral( "%1: copying %2" )
               .arg( aPlan.pair.source.folderName, QFileInfo( file.source ).fileName() ) );
      } );
      aSource.release( file.source );
      if ( !copied )
         return copied;
   }
   return {};
}

// Puts the plan's new games on the target. Returns the key of each ROM given to addGames,
// by plan row. A ROM that did not reach the target (missing on the master) cannot become a game.
Result<QHash<int, QString>> addNewGames( const SystemPlan& aPlan, Gamelist& aTarget,
                                         SystemReport& aReport )
{
   QStringList romPaths;
   QHash<int, QString> addedKeys;
   for ( int i = 0; i < aPlan.games.size(); ++i ) {
      const SyncGame& game = aPlan.games.at( i );
      if ( game.targetIndex >= 0 )
         continue;
      const QString path = physicalPath( aTarget.romDir(), game.romLink );
      if ( QFileInfo( path ).isFile() ) {
         romPaths << path;
         addedKeys.insert( i, romKey( aTarget, path, aTarget.foldsCase() ) );
      } else {
         aReport.skipped << QStringLiteral( "%1: the ROM is not on the target." ).arg( game.name );
      }
   }

   if ( !romPaths.isEmpty() ) {
      const Result<int> added = aTarget.addGames( romPaths );
      if ( !added )
         return added;
      aReport.added = added.value();
   }
   return addedKeys;
}

struct TargetChanges
{
   QVector<FieldUpdate> updates;
   QVector<MediaCopy> copies;
};

// Resolves each plan row to its target index (after addGames, so the indices are fresh).
TargetChanges collectChanges( const SystemPlan& aPlan, const Gamelist& aMaster,
                              const Gamelist& aTarget, const QHash<int, QString>& aAddedKeys,
                              SystemReport& aReport )
{
   const QHash<QString, int> targetKeys = romIndex( aTarget, aTarget.foldsCase() );
   TargetChanges changes;

   for ( int i = 0; i < aPlan.games.size(); ++i ) {
      const SyncGame& game = aPlan.games.at( i );
      if ( game.targetIndex < 0 && !aAddedKeys.contains( i ) )
         continue;

      const int index =
         game.targetIndex >= 0 ? game.targetIndex : targetKeys.value( aAddedKeys.value( i ), -1 );
      if ( index < 0 ) {
         aReport.skipped
            << QStringLiteral( "%1: not found on the target after adding." ).arg( game.name );
         continue;
      }

      if ( game.targetIndex >= 0 )
         ++aReport.updated;
      if ( game.fields ) {
         GameFields values = gameFields( aMaster.at( game.sourceIndex ) );
         if ( aPlan.pair.source.layout != SystemLayout::LaunchBox )
            values.genre = genreFor( aPlan.pair.target.layout, values.genre );
         changes.updates.append( { index, values, game.fields } );
      }
      if ( !game.imageSource.isEmpty() )
         changes.copies.append( { index, true, game.imageSource } );
      if ( !game.videoSource.isEmpty() )
         changes.copies.append( { index, false, game.videoSource } );
   }
   return changes;
}

Result<> writeChanges( const TargetChanges& aChanges, Gamelist& aTarget, MasterSource& aSource,
                       SystemReport& aReport, const Proceed& aProceed )
{
   if ( !aChanges.updates.isEmpty() ) {
      if ( const Result<> set = aTarget.setFields( aChanges.updates ); !set )
         return set;
   }

   if ( !aChanges.copies.isEmpty() ) {
      // Limitation: a remote source holds all of a system's media at once. Upgrade: copy per game.
      QVector<MediaCopy> local = aChanges.copies;
      const auto releaseAll = [&] {
         for ( const MediaCopy& copy : aChanges.copies )
            aSource.release( copy.source );
      };
      for ( MediaCopy& copy : local ) {
         const Result<QString> path = aSource.materialize( copy.source );
         if ( !path ) {
            releaseAll();
            return path;
         }
         copy.source = path.value();
      }

      const Result<MediaCopyReport> copied =
         aTarget.copyMedia( local, [&]( const MediaCopy& aCopy ) {
            return aProceed( QStringLiteral( "%1: copying %2" )
                                .arg( aReport.name, QFileInfo( aCopy.source ).fileName() ) );
         } );
      releaseAll();
      if ( !copied )
         return copied;
      aReport.mediaCopied = copied.value().copied;
      aReport.skipped << copied.value().skipped;
   }
   return {};
}

}  // namespace

GameFieldSet syncedFields()
{
   return gfName | gfGenre | gfRating | gfPlayers | gfDeveloper | gfPublisher | gfReleaseDate |
          gfDescription | gfRegion;
}

QVector<SystemPair> pairSystems( const QVector<SystemEntry>& aMaster, const QString& aTargetRoot )
{
   QVector<SystemEntry> master = aMaster;
   setLaunchBoxRomDirs( master );
   QVector<SystemEntry> candidates = scanSystems( aTargetRoot );
   applySystemMap( candidates );
   const QString deviceRoot = setLaunchBoxRomDirs( candidates );
   const bool toLaunchBox = isLaunchBoxLibrary( aTargetRoot );
   QVector<bool> taken( candidates.size(), false );

   // Windows and Android folders differ in case (MAME vs mame) but are one folder on a folding
   // volume.
   const bool foldsCase =
      std::any_of( candidates.cbegin(), candidates.cend(), []( const SystemEntry& aCandidate ) {
         return volumeFoldsCase( aCandidate.gamelistPath );
      } );

   const auto claim = [&]( const auto& aMatches ) -> int {
      for ( int i = 0; i < candidates.size(); ++i ) {
         if ( !taken[i] && aMatches( candidates.at( i ) ) ) {
            taken[i] = true;
            return i;
         }
      }
      return -1;
   };

   // All names first: a mapped folder claiming by kind must not take another's namesake.
   QVector<int> found( master.size(), -1 );
   for ( int i = 0; i < master.size(); ++i ) {
      const QString& folder = master.at( i ).folderName;
      found[i] = claim( [&]( const SystemEntry& aTarget ) {
         return fileKey( aTarget.folderName, foldsCase ) == fileKey( folder, foldsCase );
      } );
   }
   for ( int i = 0; i < master.size(); ++i ) {
      const SystemKind kind = master.at( i ).kind;
      if ( found[i] < 0 && kind != skOther )
         found[i] = claim( [&]( const SystemEntry& aTarget ) { return aTarget.kind == kind; } );
   }

   const auto platformOf = []( const SystemEntry& aSystem ) {
      return QLatin1String( systemInfo( aSystem.kind ).lbName );
   };
   // LaunchBox has one platform for several ES systems: Arcade for mame, fba and arcade.
   for ( int i = 0; i < master.size(); ++i ) {
      const QLatin1String platform = platformOf( master.at( i ) );
      if ( found[i] < 0 && !platform.isEmpty() && ( toLaunchBox || isLaunchBox( master.at( i ) ) ) )
         found[i] = claim(
            [&]( const SystemEntry& aTarget ) { return platformOf( aTarget ) == platform; } );
   }

   QVector<SystemPair> pairs( master.size() );
   for ( int i = 0; i < master.size(); ++i ) {
      pairs[i].source = master.at( i );
      pairs[i].targetExists = found[i] >= 0;
      if ( found[i] >= 0 )
         pairs[i].target = candidates.at( found[i] );
   }

   for ( SystemPair& pair : pairs ) {
      const SystemEntry& source = pair.source;
      const QLatin1String platform = platformOf( source );
      if ( !pair.targetExists ) {
         QString name = source.folderName;
         if ( isLaunchBox( source ) != toLaunchBox ) {
            if ( platform.isEmpty() || source.kind == skAndroid || source.kind == skWindows ) {
               pair.problem = QStringLiteral( "%1: no matching system is known on the target. If "
                                              "the folder is unknown, set its system type first." )
                                 .arg( name );
               continue;
            }
            name = toLaunchBox ? launchBoxFileName( platform )
                               : QString( QLatin1String( systemInfo( source.kind ).folder ) );
         }

         for ( const SystemPair& other : std::as_const( pairs ) ) {
            const bool samePlatform =
               toLaunchBox && !platform.isEmpty() && platformOf( other.target ) == platform;
            if ( !other.target.folderName.isEmpty() &&
                 ( samePlatform ||
                   fileKey( other.target.folderName, foldsCase ) == fileKey( name, foldsCase ) ) )
               pair.problem = QStringLiteral( "%1: %2 on the target is already synced with %3." )
                                 .arg( source.folderName, name, other.source.folderName );
         }
         if ( !pair.problem.isEmpty() )
            continue;
         pair.target = systemAt( aTargetRoot, name );
      }

      if ( !toLaunchBox || pair.target.folderName.isEmpty() || !pair.target.romDir.isEmpty() )
         continue;
      // No game tells where its ROMs belong: beside the other systems' folders.
      QVector<SystemEntry> target{ pair.target };
      if ( target[0].kind == skOther )
         target[0].kind = source.kind;
      applySystemMap( target );
      pair.target = target[0];
      const PathMap& map = pair.target.romMap;
      const QString root = deviceRoot.isEmpty() ? map.device : deviceRoot;
      const QString folder = isLaunchBox( source ) && source.kind != skOther
                                ? QString( QLatin1String( systemInfo( source.kind ).folder ) )
                                : source.folderName;
      if ( !root.isEmpty() )
         pair.target.romDir =
            resolvePath( mapDevicePath( map, root + QLatin1Char( '/' ) + folder ) );
   }
   return pairs;
}

SystemPlan planSystem( const SystemPair& aPair, const SyncProgress& aProgress,
                       const MasterSource& aSource )
{
   SystemPlan plan;
   plan.pair = aPair;

   const auto proceed = [&]( const QString& aMessage ) {
      if ( aProgress && !aProgress( aMessage ) )
         plan.canceled = true;
      return !plan.canceled;
   };

   const QString name = aPair.source.folderName;
   if ( !aPair.problem.isEmpty() ) {
      plan.problems << aPair.problem;
      return plan;
   }
   if ( !aPair.targetExists && !isSafeFolderName( aPair.target.folderName ) ) {
      plan.problems << QStringLiteral( "%1: cannot be created on the target, the name is a path or "
                                       "not a valid folder name on every system." )
                          .arg( name );
      return plan;
   }
   if ( sameLocation( aPair.source.gamelistPath, aPair.target.gamelistPath ) ) {
      plan.problems << QStringLiteral( "%1: the target is the master's own gamelist." ).arg( name );
      return plan;
   }

   if ( !proceed( QStringLiteral( "Reading the master's %1 gamelist" ).arg( name ) ) )
      return plan;
   Gamelist master;
   if ( const Result<> loaded = master.load( aPair.source, true ); !loaded ) {
      plan.problems << loaded.error();
      return plan;
   }

   Gamelist target;  // stays empty when the target has no gamelist yet
   if ( aPair.targetExists ) {
      if ( !proceed( QStringLiteral( "Reading the target's %1 gamelist" )
                        .arg( aPair.target.folderName ) ) )
         return plan;
      if ( const Result<> loaded = target.load( aPair.target, true ); !loaded ) {
         plan.problems << loaded.error();
         return plan;
      }
   }

   const bool foldsCase = target.foldsCase();
   const QString targetRomDir = aPair.targetExists ? target.romDir() : romDirOf( aPair.target );
   const bool readable = romsReachable( aPair.source, master.romDir() );
   const bool writable = romsReachable( aPair.target, targetRomDir );
   if ( writable )
      plan.targetRomDir = targetRomDir;
   const bool sameFolder =
      sameLocation( master.romDir(), targetRomDir ) ||
      sameFile( master.romDir(), targetRomDir, volumeFoldsCase( targetRomDir ) );
   plan.copyRoms = readable && writable && !sameFolder;
   const QHash<QString, int> targetKeys = romIndex( target, foldsCase );

   // Limitation: the other versions of a LaunchBox master's game are not synced, as ES has no
   // counterpart. Upgrade: sync them between two LaunchBox libraries.
   QHash<QString, int> variants;
   for ( int i = 0; i < target.count(); ++i ) {
      for ( const QString& rom : target.at( i ).variantRoms )
         variants.insert( romKey( target, rom, foldsCase ), i );
   }
   int withoutRom = 0;

   QSet<int> matched;
   QSet<QString> seen;
   for ( int i = 0; i < master.count(); ++i ) {
      const Game& source = master.at( i );
      if ( !proceed( QStringLiteral( "%1: comparing game %2 of %3, %4" )
                        .arg( name )
                        .arg( i + 1 )
                        .arg( master.count() )
                        .arg( source.name ) ) )
         return plan;

      const QString key = romKey( master, source.physicalRomPath, foldsCase );
      const int targetIndex = targetKeys.value( key, -1 );
      if ( targetIndex < 0 && !( readable && writable ) ) {
         ++withoutRom;
         continue;
      }
      if ( targetIndex < 0 && variants.contains( key ) ) {
         plan.problems << QStringLiteral( "%1: already on the target, as another version of %2." )
                             .arg( source.name, target.at( variants.value( key ) ).name );
         continue;
      }
      if ( const QString problem = rejection( source, romLinkOf( master, source ),
                                              seen.contains( key ), targetIndex >= 0 );
           !problem.isEmpty() ) {
         plan.problems << problem;
         continue;
      }
      seen.insert( key );
      if ( targetIndex >= 0 )
         matched.insert( targetIndex );

      const SyncGame game = planGame( plan, aSource, master, target, i, targetIndex );
      if ( targetIndex < 0 || game.fields || !game.rom.files.isEmpty() ||
           !game.imageSource.isEmpty() || !game.videoSource.isEmpty() )
         plan.games.append( game );
      else
         ++plan.unchanged;
   }

   const QString unreachable = readable ? aPair.target.romDir : aPair.source.romDir;
   if ( withoutRom > 0 )
      plan.problems << QStringLiteral(
                          "%1: %2 new game(s) left out, the ROM folder of the LaunchBox "
                          "library (%3) is not reachable here." )
                          .arg( name )
                          .arg( withoutRom )
                          .arg( unreachable.isEmpty() ? QStringLiteral( "unknown" ) : unreachable );

   for ( int i = 0; i < target.count(); ++i ) {
      if ( !matched.contains( i ) )
         plan.targetOnly << target.at( i ).name;
   }

   plan.createTarget = !aPair.targetExists && !plan.games.isEmpty();
   return plan;
}

bool SyncPlan::isEmpty() const
{
   for ( const SystemPlan& system : systems ) {
      if ( !system.isEmpty() )
         return false;
   }
   return true;
}

SyncPlan planSync( const QVector<SystemEntry>& aMaster, const QString& aTargetRoot,
                   const PlanProgress& aProgress )
{
   SyncPlan plan;
   const QVector<SystemPair> pairs = pairSystems( aMaster, aTargetRoot );
   const int total = static_cast<int>( pairs.size() );

   for ( int done = 0; done < total; ++done ) {
      const SyncProgress relay = [&]( const QString& aMessage ) {
         return !aProgress || aProgress( aMessage, done, total );
      };
      SystemPlan system = planSystem( pairs.at( done ), relay );
      if ( system.canceled ) {
         plan.systems.clear();
         plan.canceled = true;
         break;
      }
      if ( !system.isEmpty() || !system.problems.isEmpty() || !system.targetOnly.isEmpty() )
         plan.systems.append( std::move( system ) );
   }
   return plan;
}

SystemReport applySystem( const SystemPlan& aPlan, const SyncProgress& aProgress,
                          MasterSource* aSource )
{
   LocalSource local;
   MasterSource& source = aSource ? *aSource : local;
   SystemReport report;
   report.name = aPlan.pair.source.folderName;
   if ( aPlan.games.isEmpty() )
      return report;

   const auto fail = [&report]( const QString& aMessage ) {
      report.error = report.canceled ? QStringLiteral( "Canceled." ) : aMessage;
      return report;
   };
   const Proceed proceed = [&]( const QString& aMessage ) {
      if ( aProgress && !aProgress( aMessage ) )
         report.canceled = true;
      return !report.canceled;
   };

   Gamelist master;
   if ( const Result<> loaded = master.load( aPlan.pair.source, true ); !loaded )
      return fail( loaded.error() );
   if ( const Result<> unchanged = checkMasterUnchanged( aPlan, master ); !unchanged )
      return fail( unchanged.error() );

   // Before the ROMs too, so a stale plan copies nothing.
   Gamelist target;
   if ( !aPlan.createTarget ) {
      if ( const Result<> ready = loadTarget( aPlan, master, target ); !ready )
         return fail( ready.error() );
   }

   if ( const Result<> copied = copyPlannedRoms( aPlan, source, proceed ); !copied )
      return fail( copied.error() );

   if ( !proceed( QStringLiteral( "%1: writing the gamelist and media" ).arg( report.name ) ) )
      return fail( QStringLiteral( "Canceled." ) );

   if ( aPlan.createTarget ) {
      const SystemEntry& created = aPlan.pair.target;
      if ( const Result<> made =
              createGamelist( created.gamelistPath,
                              isLaunchBox( created ) ? launchBoxPlatform( created ) : QString() );
           !made )
         return fail( made.error() );
   }

   // Again: the copy may have run long enough for EmulationStation to rewrite the gamelist.
   if ( const Result<> ready = loadTarget( aPlan, master, target ); !ready )
      return fail( ready.error() );

   const Result<QHash<int, QString>> added = addNewGames( aPlan, target, report );
   if ( !added )
      return fail( added.error() );

   const TargetChanges changes = collectChanges( aPlan, master, target, added.value(), report );
   if ( const Result<> written = writeChanges( changes, target, source, report, proceed );
        !written )
      return fail( written.error() );
   return report;
}

SyncReport applySync( const SyncPlan& aPlan, const SyncProgress& aProgress,
                      const std::function<MasterSource*( const SystemPlan& )>& aSourceOf )
{
   SyncReport report;
   for ( const SystemPlan& system : aPlan.systems ) {
      if ( system.isEmpty() )
         continue;
      report.systems.append(
         applySystem( system, aProgress, aSourceOf ? aSourceOf( system ) : nullptr ) );
      if ( report.systems.last().canceled ) {
         report.canceled = true;
         break;
      }
   }
   return report;
}

int syncStepCount( const SyncPlan& aPlan )
{
   int steps = 0;
   for ( const SystemPlan& system : aPlan.systems ) {
      if ( system.isEmpty() )
         continue;
      for ( const SyncGame& game : system.games )
         steps += ( system.copyRoms ? static_cast<int>( game.rom.files.size() ) : 0 ) +
                  !game.imageSource.isEmpty() + !game.videoSource.isEmpty();
      ++steps;
   }
   return steps;
}
