#pragma once

#include "Result.h"

#include <QString>

// Where sync reads the master's file contents. Paths are the physical paths a Gamelist loaded
// from the master reports; existence and folder checks stay on the file system.
class MasterSource
{
public:
   virtual ~MasterSource() = default;

   virtual qint64 size( const QString& aPath ) const = 0;
   virtual QString md5( const QString& aPath ) const = 0;

   // A local file holding aPath's bytes, readable until the source is destroyed.
   virtual Result<QString> materialize( const QString& aPath ) = 0;
};

// The master is a folder on this machine.
class LocalSource : public MasterSource
{
public:
   qint64 size( const QString& aPath ) const override;
   QString md5( const QString& aPath ) const override;
   Result<QString> materialize( const QString& aPath ) override { return aPath; }
};
