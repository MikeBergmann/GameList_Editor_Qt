#pragma once

#include "Resources.h"
#include "Result.h"

#include <QMetaType>
#include <QString>
#include <QVector>

#include <utility>

enum class SystemLayout
{
   Legacy,
   Esde,
   LaunchBox
};

// A folder on the device and where a copy of it is here. Empty: the paths hold as they are.
struct PathMap
{
   QString device;
   QString local;
};

// One system folder that holds a gamelist.xml: under the ROM root, or (ES-DE) under
// the app-data folder's gamelists/, with the ROMs in romDir. LaunchBox: one platform file.
struct SystemEntry
{
   SystemEntry() = default;
   SystemEntry( QString aFolderName, SystemKind aKind, QString aGamelistPath, QString aRomDir = {},
                QString aMediaDir = {} )
      : folderName( std::move( aFolderName ) ), kind( aKind ),
        gamelistPath( std::move( aGamelistPath ) ), romDir( std::move( aRomDir ) ),
        mediaDir( std::move( aMediaDir ) ),
        layout( mediaDir.isEmpty() ? SystemLayout::Legacy : SystemLayout::Esde )
   {}

   QString folderName;
   SystemKind kind = skOther;
   QString gamelistPath;
   // Base of <path> and media links; empty: the gamelist's folder. LaunchBox: only sync knows it.
   QString romDir;
   // ES-DE: media found by the ROM's name, <image>/<video> ignored. LaunchBox: the library
   // folder, which the media links are relative to. Empty: links relative to romDir.
   QString mediaDir;
   SystemLayout layout = SystemLayout::Legacy;
   PathMap romMap;  // LaunchBox only
};

// aRootPath is a ROM root (a gamelist.xml per system folder), an ES-DE app-data folder
// (gamelists/<system>/gamelist.xml) or a LaunchBox for Android library. Systems with no gamelist
// are left out.
QVector<SystemEntry> scanSystems( const QString& aRootPath );

// The entry a system would have under aRootPath, whether or not its gamelist exists yet.
// A name that fails isSafeFolderName gets an empty entry, so no path is ever built from it.
SystemEntry systemAt( const QString& aRootPath, const QString& aFolderName );

// The absolute folder <path> and media links are relative to.
QString romDirOf( const SystemEntry& aSystem );

// An empty <gameList/>, folders included. An Error if the file already exists.
// With aPlatform an empty LaunchBox file for that platform.
Result<> createGamelist( const QString& aPath, const QString& aPlatform = {} );

// What the user has set up: the kind of folders the tables do not know (skOther), and where
// the ROMs of a LaunchBox library are.
void applySystemMap( QVector<SystemEntry>& aSystems );

// Whether the name alone gives the kind, so a mapping would be ignored.
bool kindIsKnown( const SystemEntry& aSystem );

// An empty aMap forgets the mapping of the library at aRoot.
void setPathMapping( const QString& aRoot, const PathMap& aMap );

// skOther forgets the mapping.
void setSystemMapping( const QString& aFolderName, SystemKind aKind );

// The table names repeat (two "Colecovision", two "PC Engine"), so the label carries the
// ES folder name, which is unique.
struct SystemKindChoice
{
   QString label;
   SystemKind kind;
};
QVector<SystemKindChoice> systemKindChoices();

// The combo text: the table name, plus the folder name when it differs (a mapped folder).
// LaunchBox systems keep their platform name.
// aGenesis shows the Mega Drive under its US name.
QString systemDisplayName( const SystemEntry& aSystem, bool aGenesis );

Q_DECLARE_METATYPE( SystemEntry )
