#pragma once

#include "Result.h"

#include <QString>
#include <QStringList>

#include <functional>

// Extracts the named entries of a zip into aDestDir, each written atomically and only once all
// of them inflated and matched their CRC. Stored and deflated entries; no zip64, no encryption.
// aKeepGoing returning false stops with an Error and writes nothing.
Result<> unzipEntries( const QString& aZipPath, const QStringList& aNames, const QString& aDestDir,
                       const std::function<bool()>& aKeepGoing = {} );
