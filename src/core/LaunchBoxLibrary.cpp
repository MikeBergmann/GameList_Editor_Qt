#include "LaunchBoxLibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>

QString launchBoxPlatformDir( const QString& aRoot )
{
   return QDir( aRoot ).filePath( QStringLiteral( "Data/Platforms" ) );
}

bool isLaunchBoxLibrary( const QString& aRoot )
{
   return QFileInfo( launchBoxPlatformDir( aRoot ) ).isDir() &&
          !QFileInfo::exists( launchBoxPlatformDir( aRoot ) + QLatin1String( ".xml" ) );
}

std::optional<QString> launchBoxPlatformName( const QString& aFile )
{
   QFile file( aFile );
   if ( !file.open( QIODevice::ReadOnly ) )
      return std::nullopt;

   QXmlStreamReader xml( &file );
   if ( !xml.readNextStartElement() || xml.name() != QLatin1String( "LaunchBox" ) )
      return std::nullopt;

   while ( xml.readNextStartElement() && xml.name() != QLatin1String( "Game" ) ) {
      if ( xml.name() != QLatin1String( "Platform" ) ) {
         xml.skipCurrentElement();
         continue;
      }
      while ( xml.readNextStartElement() ) {
         if ( xml.name() != QLatin1String( "Name" ) ) {
            xml.skipCurrentElement();
            continue;
         }
         if ( const QString name = xml.readElementText(); !name.isEmpty() )
            return name;
      }
   }
   return QFileInfo( aFile ).completeBaseName();
}

QString mapDevicePath( const PathMap& aMap, const QString& aPath )
{
   if ( aMap.device.isEmpty() || !aPath.startsWith( aMap.device + QLatin1Char( '/' ) ) )
      return aPath;
   return aMap.local + aPath.mid( aMap.device.size() );
}

QString commonFolder( const QStringList& aFiles )
{
   if ( aFiles.isEmpty() )
      return {};

   QStringList common = QFileInfo( aFiles.first() ).path().split( QLatin1Char( '/' ) );
   for ( const QString& file : aFiles ) {
      const QStringList parts = QFileInfo( file ).path().split( QLatin1Char( '/' ) );
      qsizetype same = 0;
      while ( same < common.size() && same < parts.size() && common.at( same ) == parts.at( same ) )
         ++same;
      common.resize( same );
   }
   const QString folder = common.join( QLatin1Char( '/' ) );
   return folder.isEmpty() && !common.isEmpty() ? QStringLiteral( "/" ) : folder;
}
