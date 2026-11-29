#include "MasterSource.h"

#include "PathUtil.h"

#include <QFileInfo>

qint64 LocalSource::size( const QString& aPath ) const
{
   return QFileInfo( aPath ).size();
}

QString LocalSource::md5( const QString& aPath ) const
{
   return fileHash( aPath, QCryptographicHash::Md5 );
}
