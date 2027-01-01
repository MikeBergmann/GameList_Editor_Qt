#pragma once

#include "Systems.h"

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

// Where a path from the device is on this machine; the same path when aMap does not cover it.
QString mapDevicePath( const PathMap& aMap, const QString& aPath );

// The deepest folder that holds every one of aFiles. Empty for none.
QString commonFolder( const QStringList& aFiles );
