#pragma once

#include <QDateTime>
#include <QFileInfo>
#include <QString>
#include <QStringList>

// One <game> node of gamelist.xml. Plain data: the XML layer fills it in.
struct Game
{
   // Path exactly as stored in the gamelist, e.g. "./Sonic The Hedgehog 2.zip".
   QString romPath;
   QString name;
   QString description;
   QString imagePath;
   QString videoPath;
   QString rating;
   QString releaseDate;
   QString developer;
   QString publisher;
   QString genre;
   QString players;
   QString region;
   QString playcount;
   QString lastplayed;
   QString crc32;
   QString md5;
   QString sha1;

   // 0/1, not bool: these are bound straight to a two-item QComboBox's
   // currentIndex, and batch edits use -1 to mean "leave unchanged".
   int kidGame = 0;
   int hidden = 0;
   int favorite = 0;

   // Filesystem state, snapshotted when the gamelist is parsed. The filters
   // that use these run on every keystroke, so they must not stat per row.
   bool isOrphan = false;
   bool missingImage = false;
   bool missingVideo = false;

   // romPath/imagePath/videoPath resolved against the ROM folder. May not exist.
   QString physicalRomPath;
   QString physicalImagePath;
   QString physicalVideoPath;

   // LaunchBox: other ROMs of the same game (region, revision), resolved like the one above.
   QStringList variantRoms;
   // LaunchBox: the game's id in its Games Database.
   QString databaseId;

   QString romName() const { return QFileInfo( romPath ).fileName(); }
   QString romNameWoExt() const { return QFileInfo( romPath ).completeBaseName(); }
};

// The 12 editable fields and the database id as one value: what the editor panels hand to
// Gamelist::setFields.
struct GameFields
{
   QString name;
   QString genre;
   QString rating;
   QString players;
   QString developer;
   QString publisher;
   QString releaseDate;
   QString description;
   QString region;
   // Only a scrape sets it; empty is "not set".
   QString databaseId;

   // -1 is "not set"
   int kidGame = -1;
   int hidden = -1;
   int favorite = -1;
};

enum GameField
{
   gfName = 1 << 0,
   gfGenre = 1 << 1,
   gfRating = 1 << 2,
   gfPlayers = 1 << 3,
   gfDeveloper = 1 << 4,
   gfPublisher = 1 << 5,
   gfReleaseDate = 1 << 6,
   gfDescription = 1 << 7,
   gfRegion = 1 << 8,
   gfKidGame = 1 << 9,
   gfHidden = 1 << 10,
   gfFavorite = 1 << 11,
   gfDatabaseId = 1 << 12,
};
Q_DECLARE_FLAGS( GameFieldSet, GameField )
Q_DECLARE_OPERATORS_FOR_FLAGS( GameFieldSet )

// The current values of a game, for loading the editor.
GameFields gameFields( const Game& aGame );

GameFieldSet changedFields( const Game& aGame, const GameFields& aValues );

GameFieldSet filledFields( const GameFields& aValues );

// gamelist.xml stores booleans as the literal "true"; anything else is false.
int gamelistFlag( const QString& aValue );

// <lastplayed> and <releasedate> are basic ISO 8601 with no zone designator,
// e.g. "20130101T180000". EmulationStation writes local time, so it is read
// back as local time. Invalid or empty input gives an invalid QDateTime.
QDateTime gamelistDateTime( const QString& aValue );

// <releasedate> as the gamelist stores it (yyyyMMdd'T'HHmmss) and as the editor shows it
// (dd/MM/yyyy, shortened when month/day are "00"). Empty for input that is neither.
QString gamelistDateToDisplay( const QString& aValue );
QString displayDateToGamelist( const QString& aDate );

// A partial display date is its first day. Invalid for empty or unparseable input.
QDate displayDateToDate( const QString& aDisplayDate );

// A scraper's ISO "yyyy-mm-dd", "yyyy-mm" or "yyyy" as the editor shows it. Empty for anything
// else.
QString isoDateToDisplay( const QString& aIso );

// <lastplayed> as dd/MM/yyyy HH:mm:ss. Empty for a value gamelistDateTime rejects.
QString gamelistDateTimeToDisplay( const QString& aValue );
