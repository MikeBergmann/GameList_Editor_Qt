#include "LaunchBoxLibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace {

// The ROM paths of a platform file as the device knows them.
QStringList deviceRoms( const QString& aFile )
{
   QStringList roms;
   QFile file( aFile );
   if ( !file.open( QIODevice::ReadOnly ) )
      return roms;

   QXmlStreamReader xml( &file );
   xml.readNextStartElement();
   while ( xml.readNextStartElement() ) {
      if ( xml.name() != QLatin1String( "Game" ) ) {
         xml.skipCurrentElement();
         continue;
      }
      while ( xml.readNextStartElement() ) {
         if ( xml.name() != QLatin1String( "ApplicationPath" ) ) {
            xml.skipCurrentElement();
            continue;
         }
         if ( const QString rom = xml.readElementText(); rom.startsWith( QLatin1Char( '/' ) ) )
            roms << rom;
      }
   }
   return roms;
}

}  // namespace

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

QString setLaunchBoxRomDirs( QVector<SystemEntry>& aSystems )
{
   QHash<int, QString> folders;
   QMap<QString, int> votes;
   for ( int i = 0; i < aSystems.size(); ++i ) {
      if ( aSystems.at( i ).layout != SystemLayout::LaunchBox )
         continue;
      const QString folder = commonFolder( deviceRoms( aSystems.at( i ).gamelistPath ) );
      if ( folder.isEmpty() )
         continue;
      folders.insert( i, folder );
      ++votes[QFileInfo( folder ).path()];
   }

   // Most votes, not the shared folder: one system elsewhere would pull that up to /storage.
   QString root;
   for ( auto vote = votes.cbegin(); vote != votes.cend(); ++vote ) {
      const int best = votes.value( root );
      if ( vote.value() > best || ( vote.value() == best && vote.key().size() < root.size() ) )
         root = vote.key();
   }

   // Limitation: a lone system with every ROM in one subfolder takes that for its ROM folder.
   // Upgrade: let the user name the ROM root.
   const QString prefix = root + QLatin1Char( '/' );
   for ( auto folder = folders.cbegin(); folder != folders.cend(); ++folder ) {
      QString device = folder.value();
      if ( device.startsWith( prefix ) )
         device = prefix + device.mid( prefix.size() ).section( QLatin1Char( '/' ), 0, 0 );
      SystemEntry& system = aSystems[folder.key()];
      system.romDir = mapDevicePath( system.romMap, device + QLatin1Char( '/' ) );
      system.romDir.chop( 1 );
   }
   return root;
}

QString mapDevicePath( const PathMap& aMap, const QString& aPath )
{
   if ( aMap.device.isEmpty() || !aPath.startsWith( aMap.device + QLatin1Char( '/' ) ) )
      return aPath;
   return aMap.local + aPath.mid( aMap.device.size() );
}

QString toDevicePath( const PathMap& aMap, const QString& aPath )
{
   return mapDevicePath( { aMap.local, aMap.device }, aPath );
}

QString launchBoxFileName( const QString& aTitle )
{
   static const QRegularExpression replaced( QStringLiteral( R"([\\/:*?"<>|'])" ) );
   QString name = aTitle;
   return name.replace( replaced, QStringLiteral( "_" ) );
}

QByteArray launchBoxXml( const QByteArray& aXml )
{
   // Text cannot look like an element: its "<" is escaped.
   static const QRegularExpression emptyElement( QStringLiteral( "<([^<>\\s/]+)/>" ) );
   QString xml = QString::fromUtf8( aXml );
   xml.replace( emptyElement, QStringLiteral( "<\\1 />" ) );
   return xml.trimmed().toUtf8();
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
