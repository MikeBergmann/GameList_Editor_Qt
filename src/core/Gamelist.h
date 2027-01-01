#pragma once

#include "Game.h"
#include "GamelistFormat.h"
#include "MediaLayout.h"
#include "NameEdit.h"
#include "PathUtil.h"
#include "Resources.h"
#include "Result.h"
#include "Systems.h"

#include <QDomDocument>
#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

// One system's gamelist.xml held open as a DOM. Each Game is stored with its
// <game> element so the two cannot drift apart.

// A file in the media folder that the game does not link to.
struct MediaLink
{
   int index = -1;  // the game
   bool isImage = true;
   QString path;  // absolute path of the file found
};

// A linked file that does not carry its ROM's name. A non-empty problem means
// it must not be renamed.
struct MediaRename
{
   int index = -1;  // the game
   bool isImage = true;
   QString path;     // absolute path as it is now
   QString newPath;  // absolute path it should have, in the same folder
   QString problem;
};

// New values for one game; only the fields in which are written.
struct FieldUpdate
{
   int index = -1;
   GameFields values;
   GameFieldSet which;
};

// A media file to copy to a game, byte for byte.
struct MediaCopy
{
   int index = -1;  // the game
   bool isImage = true;
   QString source;  // absolute path
};

struct MediaCopyReport
{
   int copied = 0;
   QStringList skipped;  // one line per file left out, with the reason
};

using MediaProgress = std::function<bool( const MediaCopy& )>;

// Not thread-safe: use a Gamelist only from its owner's thread. Workers get copies of paths.
class Gamelist
{
public:
   // An Error when the file cannot be read or parsed, or holds no <game> (unless aAllowEmpty).
   Result<> load( const SystemEntry& aSystem, bool aAllowEmpty = false );

   const SystemEntry& system() const { return FSystem; }

   void setSystemKind( SystemKind aKind ) { FSystem.kind = aKind; }
   const QString& romDir() const { return FRomDir; }

   // int, not qsizetype: indices are int throughout, like QAbstractItemModel's rows.
   int count() const { return static_cast<int>( FEntries.size() ); }
   const Game& at( int aIndex ) const { return FEntries.at( aIndex ).game; }

   Result<> save();

   // The name save() gives the session backup, and the glob matching every such name.
   static QString backupPath( const QString& aGamelistPath );
   static QString backupFilter( const QString& aGamelistName );

   // Saves. An Error leaves games, document and file as they were.
   Result<> setFields( const QVector<int>& aTargets, const GameFields& aValues,
                       GameFieldSet aWhich );

   // Different values per game, in one save. Same Error rule as above.
   Result<> setFields( const QVector<FieldUpdate>& aUpdates );

   // Renames each target with applyNameEdit, in one save. Same Error rule as setFields.
   Result<> editNames( const QVector<int>& aTargets, const NameEdit& aEdit );

   Result<> setImage( int aIndex, const QString& aSourcePath );
   Result<> setImage( int aIndex, const QImage& aPicture );
   Result<> setVideo( int aIndex, const QString& aSourcePath );

   // Keeps each file's format and extension. ES-DE reads only jpg/png/webp pictures (others
   // become PNG) and the videos in Cst_EsdeVideoExtensions (others are skipped and reported).
   // One save; an Error leaves games, files and the gamelist as they were.
   // aProgress runs before each file; returning false cancels with an Error.
   Result<MediaCopyReport> copyMedia( const QVector<MediaCopy>& aCopies,
                                      const MediaProgress& aProgress = {} );

   Result<> removeImage( int aIndex );
   Result<> removeVideo( int aIndex );

   // Also deletes the ROM and media (to the trash when there is one), except files
   // another game still uses, unless aDeleteFiles is false. A .cue / .m3u / .gdi takes the
   // tracks it names in the ROM folder along, unless another game's ROM needs them too.
   // Later indices shift down. The value lists files that could not be deleted;
   // the game is gone regardless. An Error leaves everything as it was.
   Result<QStringList> removeGame( int aIndex, bool aDeleteFiles = true );

   // removeGame without the deleting: the value lists the files it would delete now, for
   // discardFiles() to take off the thread. An Error leaves everything as it was.
   Result<QStringList> detachGame( int aIndex );

   // Removes the entries only, no files. Later indices shift down.
   Result<> removeGames( const QVector<int>& aIndexes );

   // Appends the new games at the end. Files and folder ROMs ("dig.scummvm") are
   // taken; already-listed ones are skipped. The value is how many were added.
   // An Error leaves the list as it was.
   Result<int> addGames( const QStringList& aRomPaths );

   // All or nothing. The value is how many games got the picture.
   Result<int> setDefaultImageForMissing( const QString& aSourcePath );

   // The value is how many links were set. An Error leaves everything as it was.
   Result<int> linkMedia( const QVector<MediaLink>& aLinks );

   // Skips entries with a problem. The value is how many were renamed. An Error
   // leaves list and files as they were.
   Result<int> renameMedia( const QVector<MediaRename>& aRenames );

   // Compares files on disk, not link text.
   bool fileShared( int aIndex, const QString& aPhysicalPath, bool aIsImage ) const;

   // Fills the hashes the game lacks, if aIndex is still the game whose ROM is aRomPath; a reload,
   // removal or reorder in between leaves the list alone. For hashes computed off the UI thread.
   void setMissingHashes( int aIndex, const QString& aRomPath, const FileHashes& aHashes );

   // Child text as it is in the DOM, not the Game. Empty if absent.
   QString domText( int aIndex, QLatin1StringView aName ) const;

   // Where new media goes, and whether it is named Sonic-image.png (dash style); both come
   // from the first game that has any. Limitation: mixed styles follow that game; upgrade: vote.
   QString imageFolder() const { return FMedia->folder( true ); }
   QString videoFolder() const { return FMedia->folder( false ); }

   // The folder media links are relative to.
   const QString& mediaBaseDir() const { return launchBox() ? FSystem.mediaDir : FRomDir; }

   // ES-DE layout: media sits at <media>/<type>/<ROM path without extension>.<ext>, found by
   // that name. <image>/<video> are neither read nor written, and linking is not offered.
   bool conventionalMedia() const { return !FMedia->linked(); }

   // The fields this layout has an element for; setFields ignores the others.
   GameFieldSet storedFields() const;

   // Whether the volume treats Sonic.zip and sonic.zip as one file.
   bool foldsCase() const { return FFoldsCase; }

   bool nameIsDuplicated( const QString& aName ) const { return FNameCounts.value( aName ) > 1; }
   bool romIsDuplicated( const QString& aRomName ) const
   {
      return FRomCounts.value( aRomName ) > 1;
   }

private:
   const GamelistFormat& format() const { return gamelistFormat( FSystem.layout ); }

   Result<> checkIndex( int aIndex ) const;

   struct Entry
   {
      Game game;
      QDomElement node;
   };

   // A copy to put back with restore(), which also undoes elements added since.
   Entry copyOf( int aIndex ) const;
   void restore( int aIndex, const Entry& aBefore );

   bool launchBox() const { return FSystem.layout == SystemLayout::LaunchBox; }

   // The ROM file a <path> names here. LaunchBox: an absolute path on the device.
   QString romFile( const QString& aLink ) const;
   // LaunchBox: the ROM folder is not stored, it is the one all the ROMs share.
   QString launchBoxRomDir() const;
   QHash<QString, QStringList> launchBoxVariants() const;
   // The fields LaunchBox needs in a new <Game>, besides path and title.
   void fillNewLaunchBoxGame( QDomElement aNode );
   // LaunchBox syncs by this date, so every change to a game sets it. Nothing elsewhere.
   void touch( QDomElement aNode );

   // LaunchBox: every media link of a game, screenshots and logos included; empty elsewhere.
   QStringList launchBoxLinks( const QDomElement& aNode ) const;
   // Those of aLinks' files in the library that no game links to any more.
   QStringList unlinkedFiles( const QStringList& aLinks ) const;

   // Whether an entry other than aSkip (-1: none) has the same file in aMember.
   bool sharedFile( int aSkip, const QString& aPath, QString Game::*aMember ) const;

   Result<> removeMedia( int aIndex, bool aIsImage );

   // Runs aApply on the targets, then saves; if that fails, puts the targets back.
   Result<> applyAndSave( const QVector<int>& aTargets, const std::function<void()>& aApply );

   // Does not save, and leaves the duplicate counts to the caller.
   void applyFieldsTo( int aIndex, const GameFields& aValues, GameFieldSet aWhich );

   // Does not save.
   void applyFields( const QVector<int>& aTargets, const GameFields& aValues, GameFieldSet aWhich );

   Game gameFromNode( const QDomElement& aNode ) const;

   QDomElement ensureChild( QDomElement aNode, QLatin1StringView aName );
   void setChildText( QDomElement aNode, QLatin1StringView aName, const QString& aText );
   // An empty aLink removes the element (LaunchBox: empties it), so a game that had none gets
   // none. LaunchBox: thumb link and flags too.
   void setLinkText( QDomElement aNode, bool aIsImage, const QString& aLink );

   // The one place a game's image or video link changes: DOM and Game together.
   // An empty aPhysical means no media. Does not save.
   void setMediaLink( int aIndex, bool aIsImage, const QString& aLink, const QString& aPhysical );

   // Undo record for one media write. For a rename, undo moves target back to
   // movedFrom instead of deleting it.
   struct MediaWrite
   {
      int index = -1;
      bool isImage = true;
      QString target;  // the file written, or the new name of a renamed one
      QString backup;  // what was there before, moved aside; empty if nothing was
      QString movedFrom;  // the old name of a renamed file; empty unless a rename
      QString stale;  // ES-DE: the same media in another format, dropped once committed
      Entry before;
   };

   // Does not save. On an Error nothing has changed.
   Result<MediaWrite> applyImage( int aIndex, const QImage& aPicture );

   // Copies aSourcePath as it is, under the game's media name plus aSuffix (with the dot).
   // Does not save. On an Error nothing has changed.
   Result<MediaWrite> applyMediaFile( int aIndex, bool aIsImage, const QString& aSourcePath,
                                      const QString& aSuffix );

   // Never a file another game has. ES-DE: the absolute path by the ROM's name.
   // An empty aSuffix is png/mp4.
   QString freeMediaLink( int aIndex, bool aIsImage, const QString& aSuffix = {} ) const;

   // Saves; ES-DE media changes nothing in the gamelist, so there it does not.
   Result<> saveLinks();
   Result<> commitMedia( const QVector<MediaWrite>& aWrites );
   // Newest first: a game written twice in one batch holds its first snapshot last.
   // Returns aCause, plus the files that could not be put back.
   [[nodiscard]] Error rollbackMedia( const QVector<MediaWrite>& aWrites, const QString& aCause );
   // Empty, or what was left behind.
   QString undoMedia( const MediaWrite& aWrite );

   void countDuplicates();

   SystemEntry FSystem;
   QString FRomDir;
   std::unique_ptr<MediaLayout> FMedia = makeMediaLayout( SystemEntry(), QString(), false );
   QDomDocument FDocument;
   QDomElement FGameList;

   QVector<Entry> FEntries;

   bool FFoldsCase = false;
   bool FBackedUp = false;

   QHash<QString, int> FNameCounts;
   QHash<QString, int> FRomCounts;
};

// Saves scraped data to one game: fields (only those that differ), then the picture, then the
// video; each is skipped when off, null or empty. Each step saves by itself, so a failure
// stops the later ones and leaves the earlier ones saved.
Result<> applyScrape( Gamelist& aList, int aIndex, const GameFields& aFields, bool aSaveFields,
                      const QImage& aPicture, const QString& aVideoPath );
