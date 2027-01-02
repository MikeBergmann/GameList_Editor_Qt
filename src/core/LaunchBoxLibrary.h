#pragma once

#include "Systems.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>

// A LaunchBox for Android library: one <LaunchBox> file per platform in Data/Platforms.

// Whether aRoot is such a library. LaunchBox for Windows, which has a Data/Platforms.xml and
// other media fields, is not.
bool isLaunchBoxLibrary( const QString& aRoot );

// The folder of the platform files.
QString launchBoxPlatformDir( const QString& aRoot );

// The platform a file is for, by its <Platform><Name>, else by the file's name. Empty when it
// is not a LaunchBox file. Stops at the first game, so a big file costs no more.
std::optional<QString> launchBoxPlatformName( const QString& aFile );

// Gives each LaunchBox system its ROM folder here (romDir), and returns the device folder most
// of them lie in: the ROM root. Empty when no game tells. Reads every platform file, and keeps
// a romDir that is set.
QString setLaunchBoxRomDirs( QVector<SystemEntry>& aSystems );

// Where a path from the device is on this machine; the same path when aMap does not cover it.
QString mapDevicePath( const PathMap& aMap, const QString& aPath );

// The other way: what a file here is called on the device.
QString toDevicePath( const PathMap& aMap, const QString& aPath );

// aTitle as LaunchBox uses it for a media file name.
QString launchBoxFileName( const QString& aTitle );

// The LaunchBox genres aText names, as "Action; Platform". Empty when it names none.
QString launchBoxGenres( const QString& aText );

// A genre from elsewhere as a game of aLayout should have it: LaunchBox has pictures only for
// its own names. A genre it does not know stays.
QString genreFor( SystemLayout aLayout, const QString& aGenre );

// Qt's XML (2 spaces) in the exact form LaunchBox writes, so an edit changes only its lines.
QByteArray launchBoxXml( const QByteArray& aXml );

// The deepest folder that holds every one of aFiles. Empty for none.
QString commonFolder( const QStringList& aFiles );
