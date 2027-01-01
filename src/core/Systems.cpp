#include "Systems.h"

#include "LaunchBoxLibrary.h"
#include "PathUtil.h"

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStringList>

#include <algorithm>
#include <optional>

namespace {

// %ESPATH% is the folder of the ES-DE program, which a file editor cannot know; the app-data
// folder's parent is where portable and Android installs keep both.
QString expandEsdePath( QString aPath, const QString& aAppData )
{
   aPath.replace( QLatin1String( "%ESPATH%" ),
                  QDir::cleanPath( aAppData + QLatin1String( "/.." ) ) );
   if ( aPath == QLatin1String( "~" ) || aPath.startsWith( QLatin1String( "~/" ) ) )
      aPath.replace( 0, 1, QDir::homePath() );
   return QDir::cleanPath( aPath );
}

// es_settings.xml is a flat list of <string name="…" value="…"/>, with no root element.
QString esdeSetting( const QString& aAppData, const char* aName )
{
   QFile file( aAppData + QLatin1String( "/settings/es_settings.xml" ) );
   QDomDocument settings;
   if ( !file.open( QIODevice::ReadOnly ) ||
        !settings.setContent( wrapInRoot( file.readAll(), QLatin1StringView( "settings" ) ) ) )
      return {};

   for ( QDomElement node =
            settings.documentElement().firstChildElement( QStringLiteral( "string" ) );
         !node.isNull(); node = node.nextSiblingElement( QStringLiteral( "string" ) ) ) {
      if ( node.attribute( QStringLiteral( "name" ) ) == QLatin1String( aName ) )
         return node.attribute( QStringLiteral( "value" ) );
   }
   return {};
}

QString esdeRomRoot( const QString& aAppData )
{
   // Desktop, portable and Android installs all keep ROMs beside the app-data folder.
   QStringList candidates{ QDir::cleanPath( aAppData + QLatin1String( "/../ROMs" ) ) };

   if ( const QString value = esdeSetting( aAppData, "ROMDirectory" ); !value.isEmpty() )
      candidates.prepend( expandEsdePath( value, aAppData ) );

   // A card moved to another device keeps the old absolute path in the settings.
   for ( const QString& candidate : std::as_const( candidates ) )
      if ( QDir( candidate ).exists() )
         return candidate;
   return candidates.first();
}

QString esdeMediaRoot( const QString& aAppData )
{
   const QString value = esdeSetting( aAppData, "MediaDirectory" );
   return value.isEmpty() ? QDir::cleanPath( aAppData + QLatin1String( "/downloaded_media" ) )
                          : expandEsdePath( value, aAppData );
}

// An ES-DE app-data folder keeps its gamelists apart from the ROMs.
struct RootLayout
{
   SystemLayout kind = SystemLayout::Legacy;
   QDir lists;
   QString romRoot;
   QString mediaRoot;
};

RootLayout rootLayout( const QString& aRootPath )
{
   const QDir root( aRootPath );
   RootLayout layout;
   layout.lists = root;
   if ( root.exists( QStringLiteral( "settings/es_settings.xml" ) ) &&
        root.exists( QStringLiteral( "gamelists" ) ) ) {
      layout.kind = SystemLayout::Esde;
      layout.lists = QDir( root.filePath( QStringLiteral( "gamelists" ) ) );
      layout.romRoot = esdeRomRoot( aRootPath );
      layout.mediaRoot = esdeMediaRoot( aRootPath );
   } else if ( isLaunchBoxLibrary( aRootPath ) ) {
      layout.kind = SystemLayout::LaunchBox;
      layout.lists = QDir( launchBoxPlatformDir( aRootPath ) );
      layout.mediaRoot = root.absolutePath();
   }
   return layout;
}

SystemEntry entryIn( const RootLayout& aLayout, const QString& aFolder,
                     const QString& aGamelistPath )
{
   const bool esde = aLayout.kind == SystemLayout::Esde;
   return { aFolder, systemKindFromFolder( aFolder ), aGamelistPath,
            esde ? aLayout.romRoot + QLatin1Char( '/' ) + aFolder : QString(),
            esde ? aLayout.mediaRoot + QLatin1Char( '/' ) + aFolder : QString() };
}

// Named after the file: a platform name may hold a slash ("TI 99/4A").
SystemEntry launchBoxEntry( const RootLayout& aLayout, const QString& aFileBase,
                            const QString& aPlatform )
{
   SystemEntry entry( aFileBase, systemKindFromLaunchBox( aPlatform ),
                      aLayout.lists.filePath( aFileBase + QLatin1String( ".xml" ) ), {},
                      aLayout.mediaRoot );
   entry.layout = SystemLayout::LaunchBox;
   return entry;
}

QVector<SystemEntry> scanLaunchBox( const RootLayout& aLayout )
{
   QVector<SystemEntry> systems;
   for ( const QFileInfo& file :
         aLayout.lists.entryInfoList( { QStringLiteral( "*.xml" ) }, QDir::Files, QDir::Name ) ) {
      const std::optional<QString> platform = launchBoxPlatformName( file.filePath() );
      if ( !platform )
         continue;
      const SystemEntry entry = launchBoxEntry( aLayout, file.completeBaseName(), *platform );
      // Installed apps, by package name: there is no ROM to manage.
      if ( entry.kind != skAndroid && entry.kind != skWindows )
         systems.append( entry );
   }
   return systems;
}

QString pathMapKey( const QString& aRoot )
{
   // A slash would start a group.
   return QDir( aRoot ).absolutePath().replace( QLatin1Char( '/' ), QLatin1Char( '|' ) );
}

}  // namespace

QVector<SystemEntry> scanSystems( const QString& aRootPath )
{
   QVector<SystemEntry> systems;
   const RootLayout layout = rootLayout( aRootPath );
   if ( layout.kind == SystemLayout::LaunchBox )
      return scanLaunchBox( layout );

   // Folders by attribute, not by a '*.*' name filter, which needs a literal dot and
   // so would miss folder names like "snes". Hidden folders are left out.
   const QStringList folders =
      layout.lists.entryList( QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name );

   for ( const QString& folder : folders ) {
      const QString gamelist =
         resolvePath( layout.lists.filePath( folder + QLatin1Char( '/' ) + Cst_GameListFileName ) );
      if ( !QFileInfo::exists( gamelist ) )
         continue;

      systems.append( entryIn( layout, folder, gamelist ) );
   }

   return systems;
}

SystemEntry systemAt( const QString& aRootPath, const QString& aFolderName )
{
   // One plain segment cannot leave the gamelists folder, nor the ES-DE ROM and media roots.
   if ( !isSafeFolderName( aFolderName ) )
      return {};
   const RootLayout layout = rootLayout( aRootPath );
   if ( layout.kind == SystemLayout::LaunchBox )
      return launchBoxEntry( layout, aFolderName, aFolderName );
   const QString folder = resolvePath( layout.lists.filePath( aFolderName ) );
   return entryIn( layout, aFolderName, folder + QLatin1Char( '/' ) + Cst_GameListFileName );
}

QString romDirOf( const SystemEntry& aSystem )
{
   return aSystem.romDir.isEmpty() ? QFileInfo( aSystem.gamelistPath ).absolutePath()
                                   : QDir( aSystem.romDir ).absolutePath();
}

Result<> createGamelist( const QString& aPath, const QString& aPlatform )
{
   if ( QFileInfo::exists( aPath ) )
      return Error{ QStringLiteral( "%1 already exists." ).arg( aPath ) };

   const QString folder = QFileInfo( aPath ).path();
   if ( !QDir().mkpath( folder ) )
      return Error{ QStringLiteral( "Cannot create %1." ).arg( folder ) };

   QSaveFile file( aPath );
   if ( !file.open( QIODevice::WriteOnly ) )
      return Error{ QStringLiteral( "Cannot write %1: %2" ).arg( aPath, file.errorString() ) };

   file.write( aPlatform.isEmpty()
                  ? QByteArray( "<?xml version=\"1.0\"?>\n<gameList/>\n" )
                  : QStringLiteral( "<?xml version=\"1.0\" standalone=\"yes\"?>\n<LaunchBox>\n"
                                    "  <Platform>\n    <Name>%1</Name>\n  </Platform>\n"
                                    "</LaunchBox>" )
                       .arg( aPlatform.toHtmlEscaped() )
                       .toUtf8() );
   if ( !file.commit() )
      return Error{ QStringLiteral( "Cannot write %1: %2" ).arg( aPath, file.errorString() ) };
   return {};
}

void applySystemMap( QVector<SystemEntry>& aSystems )
{
   QSettings settings;
   settings.beginGroup( Cst_IniSystemMap );
   for ( SystemEntry& system : aSystems )
      if ( system.kind == skOther && settings.contains( system.folderName ) )
         system.kind = systemKindFromFolder( settings.value( system.folderName ).toString() );
   settings.endGroup();

   settings.beginGroup( Cst_IniLaunchBoxPaths );
   for ( SystemEntry& system : aSystems ) {
      if ( system.layout != SystemLayout::LaunchBox )
         continue;
      const QStringList map = settings.value( pathMapKey( system.mediaDir ) ).toStringList();
      system.romMap = { map.value( 0 ), map.value( 1 ) };
   }
}

bool kindIsKnown( const SystemEntry& aSystem )
{
   return ( aSystem.layout == SystemLayout::LaunchBox
               ? systemKindFromLaunchBox( aSystem.folderName )
               : systemKindFromFolder( aSystem.folderName ) ) != skOther;
}

void setPathMapping( const QString& aRoot, const PathMap& aMap )
{
   const auto plain = []( QString aPath ) {
      while ( aPath.endsWith( QLatin1Char( '/' ) ) )
         aPath.chop( 1 );
      return aPath;
   };
   QSettings settings;
   settings.beginGroup( Cst_IniLaunchBoxPaths );
   if ( aMap.device.isEmpty() )
      settings.remove( pathMapKey( aRoot ) );
   else
      settings.setValue( pathMapKey( aRoot ),
                         QStringList{ plain( aMap.device ), plain( aMap.local ) } );
}

void setSystemMapping( const QString& aFolderName, SystemKind aKind )
{
   QSettings settings;
   settings.beginGroup( Cst_IniSystemMap );
   if ( aKind == skOther )
      settings.remove( aFolderName );
   else
      settings.setValue( aFolderName, QLatin1String( systemInfo( aKind ).folder ) );
}

QVector<SystemKindChoice> systemKindChoices()
{
   QVector<SystemKindChoice> choices;
   for ( int kind = 0; kind < skOther; ++kind ) {
      const SystemInfo& info = systemInfo( static_cast<SystemKind>( kind ) );
      choices.append( { QStringLiteral( "%1 (%2)" )
                           .arg( QLatin1String( info.name ), QLatin1String( info.folder ) ),
                        static_cast<SystemKind>( kind ) } );
   }

   std::sort( choices.begin(), choices.end(),
              []( const SystemKindChoice& a, const SystemKindChoice& b ) {
                 return a.label.compare( b.label, Qt::CaseInsensitive ) < 0;
              } );
   return choices;
}

QString systemDisplayName( const SystemEntry& aSystem, bool aGenesis )
{
   // skOther is every folder no table knows, so its own name is all there is.
   if ( aSystem.kind == skOther || aSystem.layout == SystemLayout::LaunchBox )
      return aSystem.folderName;

   const SystemInfo& info = systemInfo( aSystem.kind );
   QString name = QLatin1String( info.name );
   if ( aSystem.kind == skMegaDrive && aGenesis )
      name = QLatin1String( systemInfo( skGenesis ).name );

   // A mapped folder ("amiga500" treated as Amiga) keeps its own name visible.
   if ( aSystem.folderName != QLatin1String( info.folder ) )
      name += QStringLiteral( " (%1)" ).arg( aSystem.folderName );
   return name;
}
