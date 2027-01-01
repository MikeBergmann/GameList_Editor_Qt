#include "MediaLayout.h"

#include "LaunchBoxLibrary.h"
#include "PathUtil.h"
#include "Resources.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>

namespace {

// The layout EmulationStation writes, for systems with no media yet.
constexpr QLatin1StringView Cst_DefaultImageFolder{ "./media/images/" };
constexpr QLatin1StringView Cst_DefaultVideoFolder{ "./media/videos/" };

// ES-DE keeps one folder per media type; covers and videos are the types this editor writes.
constexpr QLatin1StringView Cst_EsdeImageType{ "covers" };
constexpr QLatin1StringView Cst_EsdeVideoType{ "videos" };
const QStringList Cst_EsdeMediaTypes = {
   QStringLiteral( "3dboxes" ),       QStringLiteral( "backcovers" ),
   QStringLiteral( "covers" ),        QStringLiteral( "custom" ),
   QStringLiteral( "fanart" ),        QStringLiteral( "manuals" ),
   QStringLiteral( "marquees" ),      QStringLiteral( "miximages" ),
   QStringLiteral( "physicalmedia" ), QStringLiteral( "screenshots" ),
   QStringLiteral( "titlescreens" ),  QStringLiteral( "videos" )
};

// Best first. ES-DE tries lowercase names only, so .jpeg and .PNG count as missing there.
const QStringList Cst_EsdeImageExtensions = { QStringLiteral( "jpg" ), QStringLiteral( "png" ),
                                              QStringLiteral( "webp" ) };
const QStringList Cst_EsdeVideoExtensions = { QStringLiteral( "mp4" ), QStringLiteral( "mkv" ),
                                              QStringLiteral( "avi" ), QStringLiteral( "wmv" ),
                                              QStringLiteral( "mov" ), QStringLiteral( "webm" ),
                                              QStringLiteral( "m4v" ) };

// The ROM's path without its extension, and a folder ROM (ScummVM) keeps its whole name.
QString mediaStem( const Game& aGame )
{
   const QFileInfo info( QDir::cleanPath( aGame.romPath ) );
   const QString base =
      QFileInfo( aGame.physicalRomPath ).isDir() ? info.fileName() : info.completeBaseName();
   return info.path() == QLatin1String( "." ) ? base : info.path() + QLatin1Char( '/' ) + base;
}

// Every type folder, so a deleted game leaves no screenshot or manual behind.
QStringList esdeMediaFiles( const QString& aMediaDir, const Game& aGame, bool aFoldsCase )
{
   QStringList found;
   const QFileInfo stem( mediaStem( aGame ) );
   const Qt::CaseSensitivity sensitivity = aFoldsCase ? Qt::CaseInsensitive : Qt::CaseSensitive;

   for ( const QString& type : Cst_EsdeMediaTypes ) {
      const QDir folder( resolvePath( QDir::cleanPath( aMediaDir + QLatin1Char( '/' ) + type +
                                                       QLatin1Char( '/' ) + stem.path() ) ) );
      for ( const QFileInfo& file : folder.entryInfoList( QDir::Files ) ) {
         if ( file.completeBaseName().compare( stem.fileName(), sensitivity ) == 0 )
            found << file.filePath();
      }
   }
   return found;
}

// aDash when aLink is <ROM name><aDash>.<ext>: new media then follows that style.
QString dashOf( const Game& aGame, const QString& aLink, QLatin1StringView aDash )
{
   const QString base = QFileInfo( aLink ).completeBaseName();
   const QString dash = aDash;
   if ( !base.endsWith( dash, Qt::CaseInsensitive ) )
      return {};

   const QString rom = base.chopped( dash.size() );
   const bool named = rom.compare( aGame.romNameWoExt(), Qt::CaseInsensitive ) == 0 ||
                      rom.compare( aGame.romName(), Qt::CaseInsensitive ) == 0;
   return named ? dash : QString();
}

// An empty path counts as missing.
bool fileMissing( const QString& aPath )
{
   return aPath.isEmpty() || !QFileInfo::exists( aPath );
}

// Legacy: <image> and <video> hold the link.
class LinkedMedia : public MediaLayout
{
public:
   explicit LinkedMedia( const QString& aBaseDir ) : FBaseDir( aBaseDir ) {}

   bool linked() const override { return true; }

   void resolve( Game& aGame ) const override
   {
      aGame.physicalImagePath = physicalPath( FBaseDir, aGame.imagePath );
      aGame.physicalVideoPath = physicalPath( FBaseDir, aGame.videoPath );
      aGame.missingImage = fileMissing( aGame.physicalImagePath );
      aGame.missingVideo = fileMissing( aGame.physicalVideoPath );
   }

   void learnStyle( const Game& aGame ) override
   {
      learn( FImage, aGame, aGame.imagePath, Cst_ImageDash );
      learn( FVideo, aGame, aGame.videoPath, Cst_VideoDash );
   }

   QString folder( bool aIsImage ) const override
   {
      const Style& style = aIsImage ? FImage : FVideo;
      return style.known ? style.folder : MediaLayout::folder( aIsImage );
   }

   // Sonic.zip and Sonic.7z share a stem: keep the ROM's extension, then count up.
   QString newLink( const Game& aGame, bool aIsImage, const QString& aSuffix,
                    int aAttempt ) const override
   {
      const QString stem =
         aAttempt == 0   ? aGame.romNameWoExt()
         : aAttempt == 1 ? aGame.romName()
                         : aGame.romNameWoExt() + QLatin1Char( '_' ) + QString::number( aAttempt );
      return folder( aIsImage ) + stem + ( aIsImage ? FImage : FVideo ).dash + aSuffix;
   }

private:
   struct Style
   {
      bool known = false;
      QString folder;
      QString dash;
   };

   static void learn( Style& aStyle, const Game& aGame, const QString& aLink,
                      QLatin1StringView aDash )
   {
      if ( !aStyle.known && !aLink.isEmpty() )
         aStyle = { true, folderOf( aLink ), dashOf( aGame, aLink, aDash ) };
   }

   QString FBaseDir;
   Style FImage;
   Style FVideo;
};

// LaunchBox: links like legacy, but a fixed folder per platform and files named by title.
class LaunchBoxMedia : public LinkedMedia
{
public:
   explicit LaunchBoxMedia( const SystemEntry& aSystem )
      : LinkedMedia( aSystem.mediaDir ), FPlatform( aSystem.folderName )
   {}

   void learnStyle( const Game& ) override {}

   QString folder( bool aIsImage ) const override
   {
      return ( aIsImage ? QStringLiteral( "Images/%1/Box - Front - Full/" )
                        : QStringLiteral( "Videos/%1/" ) )
         .arg( FPlatform );
   }

   QString newLink( const Game& aGame, bool aIsImage, const QString& aSuffix,
                    int aAttempt ) const override
   {
      const QString name =
         launchBoxFileName( aGame.name.isEmpty() ? aGame.romNameWoExt() : aGame.name );
      const QString number =
         aAttempt == 0 ? QString()
                       : QStringLiteral( "-%1" ).arg( aAttempt, 2, 10, QLatin1Char( '0' ) );
      return folder( aIsImage ) + name + number + aSuffix;
   }

private:
   QString FPlatform;
};

// ES-DE: <media>/<type>/<ROM path without extension>.<ext>, whatever the gamelist says.
class NamedMedia : public MediaLayout
{
public:
   NamedMedia( const QString& aMediaDir, bool aFoldsCase )
      : FMediaDir( QDir( aMediaDir ).absolutePath() ), FFoldsCase( aFoldsCase )
   {}

   bool linked() const override { return false; }

   void scan() override
   {
      FImageIndex = index( Cst_EsdeImageType, Cst_EsdeImageExtensions );
      FVideoIndex = index( Cst_EsdeVideoType, Cst_EsdeVideoExtensions );
   }

   void resolve( Game& aGame ) const override
   {
      const QString key = sharedKey( aGame );
      const QString image = FImageIndex.value( key );
      const QString video = FVideoIndex.value( key );

      aGame.imagePath.clear();
      aGame.videoPath.clear();
      aGame.missingImage = image.isEmpty();
      aGame.missingVideo = video.isEmpty();
      aGame.physicalImagePath = aGame.missingImage ? missingPath( aGame, true ) : image;
      aGame.physicalVideoPath = aGame.missingVideo ? missingPath( aGame, false ) : video;
   }

   QString missingPath( const Game& aGame, bool aIsImage ) const override
   {
      return newLink( aGame, aIsImage, aIsImage ? Cst_ImageSuffixPng : Cst_VideoSuffixMp4, 0 );
   }

   QString newLink( const Game& aGame, bool aIsImage, const QString& aSuffix, int ) const override
   {
      return FMediaDir + QLatin1Char( '/' ) + ( aIsImage ? Cst_EsdeImageType : Cst_EsdeVideoType ) +
             QLatin1Char( '/' ) + mediaStem( aGame ) + aSuffix;
   }

   QString keptSuffix( bool aIsImage, const QString& aSuffix ) const override
   {
      return esdeMediaSuffix( aIsImage, aSuffix );
   }

   QString sharedKey( const Game& aGame ) const override
   {
      return fileKey( mediaStem( aGame ), FFoldsCase );
   }

   QStringList filesOf( const Game& aGame ) const override
   {
      return esdeMediaFiles( FMediaDir, aGame, FFoldsCase );
   }

private:
   // One walk per type folder; a directory lookup per game would list folders for every miss.
   QHash<QString, QString> index( QLatin1StringView aType, const QStringList& aExtensions ) const
   {
      QHash<QString, QString> files;
      const QDir folder( resolvePath( FMediaDir + QLatin1Char( '/' ) + aType ) );
      const auto rank = [&]( const QString& aPath ) {
         const QString extension = QFileInfo( aPath ).suffix();
         return aExtensions.indexOf( FFoldsCase ? extension.toLower() : extension );
      };

      QDirIterator it( folder.path(), QDir::Files, QDirIterator::Subdirectories );
      while ( it.hasNext() ) {
         const QString path = it.next();
         if ( rank( path ) < 0 )
            continue;

         const QFileInfo info( path );
         const QString stem =
            folder.relativeFilePath( info.path() + QLatin1Char( '/' ) + info.completeBaseName() );
         const QString key = fileKey( stem, FFoldsCase );
         const auto found = files.constFind( key );
         if ( found == files.constEnd() || rank( path ) < rank( found.value() ) )
            files.insert( key, path );
      }
      return files;
   }

   QString FMediaDir;
   bool FFoldsCase;
   QHash<QString, QString> FImageIndex;  // sharedKey -> file found
   QHash<QString, QString> FVideoIndex;
};

}  // namespace

QString MediaLayout::folder( bool aIsImage ) const
{
   return aIsImage ? Cst_DefaultImageFolder : Cst_DefaultVideoFolder;
}

std::unique_ptr<MediaLayout> makeMediaLayout( const SystemEntry& aSystem, const QString& aRomDir,
                                              bool aFoldsCase )
{
   switch ( aSystem.layout ) {
      case SystemLayout::Esde: return std::make_unique<NamedMedia>( aSystem.mediaDir, aFoldsCase );
      case SystemLayout::LaunchBox: return std::make_unique<LaunchBoxMedia>( aSystem );
      case SystemLayout::Legacy: break;
   }
   return std::make_unique<LinkedMedia>( aRomDir );
}

QString folderOf( const QString& aLink )
{
   return aLink.left( aLink.lastIndexOf( QLatin1Char( '/' ) ) + 1 );
}

QString esdeMediaSuffix( bool aIsImage, const QString& aSuffix )
{
   const QString lower = aSuffix.toLower();
   return ( aIsImage ? Cst_EsdeImageExtensions : Cst_EsdeVideoExtensions ).contains( lower )
             ? lower
             : QString();
}
