#include "Gamelist.h"
#include "GamelistFixture.h"
#include "LaunchBoxLibrary.h"
#include "MediaOps.h"
#include "QtPrinters.h"
#include "Snapshot.h"
#include "Sync.h"

#include <gtest/gtest.h>

#include <QSettings>

#include <algorithm>

namespace {

const QByteArray Cst_GameBoy = R"(<?xml version="1.0" standalone="yes"?>
<LaunchBox>
  <Platform>
    <Category>Handhelds</Category>
    <Name>Nintendo Game Boy</Name>
  </Platform>
  <Game>
    <ApplicationPath>/storage/CARD/Games/gb/Moon (U).gb</ApplicationPath>
    <Developer>Mike Yamato</Developer>
    <Favorite>true</Favorite>
    <ID>id-1</ID>
    <Notes>Set in a galaxy</Notes>
    <Platform>Nintendo Game Boy</Platform>
    <Publisher>Incube8 Games</Publisher>
    <Rating>Not Rated</Rating>
    <ReleaseDate>2023-03-31</ReleaseDate>
    <StarRatingFloat>4.5</StarRatingFloat>
    <LastPlayedDate>2026-06-11T20:23:23.5266751+02:00</LastPlayedDate>
    <PlayCount>2</PlayCount>
    <Title>2021: Moon</Title>
    <Region>United States</Region>
    <Hide>false</Hide>
    <Genre>Adventure</Genre>
    <MaxPlayers>2</MaxPlayers>
    <AndroidBoxFrontThumbPath>Images/Nintendo Game Boy/Box - Front - Thumb/2021_ Moon.jpg</AndroidBoxFrontThumbPath>
    <AndroidBoxFrontFullPath>Images/Nintendo Game Boy/Box - Front - Full/2021_ Moon.jpg</AndroidBoxFrontFullPath>
    <AndroidVideoPath>Videos/Nintendo Game Boy/2021_ Moon.mp4</AndroidVideoPath>
  </Game>
  <Game>
    <ApplicationPath>/storage/CARD/Games/gb/sub/Gone.gb</ApplicationPath>
    <ID>id-2</ID>
    <StarRatingFloat>0</StarRatingFloat>
    <Title>Gone</Title>
    <MaxPlayers>0</MaxPlayers>
    <AndroidBoxFrontFullPath />
  </Game>
  <AdditionalApplication>
    <GameID>id-1</GameID>
    <ApplicationPath>/storage/CARD/Games/gb/Moon (U).gb</ApplicationPath>
  </AdditionalApplication>
  <AdditionalApplication>
    <GameID>id-1</GameID>
    <ApplicationPath>/storage/CARD/Games/gb/Moon (E).gb</ApplicationPath>
  </AdditionalApplication>
</LaunchBox>)";

QByteArray platform( const QByteArray& aName )
{
   return "<LaunchBox><Platform><Name>" + aName +
          "</Name></Platform><Game><ApplicationPath>x</ApplicationPath></Game></LaunchBox>";
}

// The library and a copy of the card's Games folder, mapped to each other.
struct LaunchBoxLibrary : testing::Test
{
   QTemporaryDir dir;
   QString root = dir.filePath( QStringLiteral( "LaunchBox" ) );
   QString xml = root + QStringLiteral( "/Data/Platforms/Nintendo Game Boy.xml" );

   void SetUp() override
   {
      writeFile( xml, Cst_GameBoy );
      writeFile( root + QStringLiteral( "/Data/Platforms/Backups/Nintendo Game Boy.xml.2026" ),
                 Cst_GameBoy );
      writeFile( root +
                    QStringLiteral( "/Images/Nintendo Game Boy/Box - Front - Full/2021_ Moon.jpg" ),
                 "jpg" );
      for ( const char* rom : { "Moon (U).gb", "Moon (E).gb", "New.gb" } )
         writeFile( dir.filePath( QStringLiteral( "roms/gb/" ) + QLatin1String( rom ) ), "rom" );
      setPathMapping( root, { QStringLiteral( "/storage/CARD/Games/" ),
                              dir.filePath( QStringLiteral( "roms" ) ) } );
   }

   void TearDown() override { QSettings().remove( Cst_IniLaunchBoxPaths ); }

   QVector<SystemEntry> systems() const
   {
      QVector<SystemEntry> found = scanSystems( root );
      applySystemMap( found );
      return found;
   }
};

QByteArray bytesOf( const QString& aPath )
{
   QFile file( aPath );
   return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
}

const GamelistFormat::TextTag& launchBoxTag( GameField aField )
{
   const QVector<GamelistFormat::TextTag>& texts = gamelistFormat( SystemLayout::LaunchBox ).texts;
   return *std::find_if( texts.cbegin(), texts.cend(), [aField]( const auto& aText ) {
      return aText.field == GameFieldSet( aField );
   } );
}

}  // namespace

TEST_F( LaunchBoxLibrary, EveryPlatformFileWithRomsIsASystem )
{
   const QString folder = launchBoxPlatformDir( root ) + QLatin1Char( '/' );
   writeFile( folder + QStringLiteral( "Android.xml" ), platform( "Android" ) );
   writeFile( folder + QStringLiteral( "Windows.xml" ), platform( "Windows" ) );
   writeFile( folder + QStringLiteral( "Other.xml" ), "<gameList/>" );
   writeFile( folder + QStringLiteral( "Renamed.xml" ), platform( "Commodore Amiga" ) );
   writeFile( folder + QStringLiteral( "Sony PSP.xml" ), "<LaunchBox><Game/></LaunchBox>" );

   const QVector<SystemEntry> found = systems();

   ASSERT_EQ( found.size(), 3 ) << "apps, backups and foreign files are no systems";
   EXPECT_EQ( found[0].folderName, QStringLiteral( "Nintendo Game Boy" ) );
   EXPECT_EQ( found[0].kind, skGB );
   EXPECT_EQ( found[0].layout, SystemLayout::LaunchBox );
   EXPECT_EQ( found[0].gamelistPath, xml );
   EXPECT_EQ( found[1].kind, skAM ) << "the name inside counts, not the file's";
   EXPECT_EQ( found[2].kind, skPSP ) << "without a <Platform> the file name counts";
}

TEST_F( LaunchBoxLibrary, LaunchBoxForWindowsIsNotOpened )
{
   writeFile( root + QStringLiteral( "/Data/Platforms.xml" ), "<LaunchBox/>" );

   EXPECT_TRUE( scanSystems( root ).isEmpty() );
}

TEST_F( LaunchBoxLibrary, AGameIsReadWithEveryMappedField )
{
   Gamelist list;
   const Result<> loaded = list.load( systems().at( 0 ) );
   ASSERT_TRUE( loaded ) << loaded.error().toStdString();
   ASSERT_EQ( list.count(), 2 );

   const Game& game = list.at( 0 );
   EXPECT_EQ( game.romPath, QStringLiteral( "/storage/CARD/Games/gb/Moon (U).gb" ) );
   EXPECT_EQ( game.name, QStringLiteral( "2021: Moon" ) );
   EXPECT_EQ( game.description, QStringLiteral( "Set in a galaxy" ) );
   EXPECT_EQ( game.developer, QStringLiteral( "Mike Yamato" ) );
   EXPECT_EQ( game.publisher, QStringLiteral( "Incube8 Games" ) );
   EXPECT_EQ( game.genre, QStringLiteral( "Adventure" ) );
   EXPECT_EQ( game.region, QStringLiteral( "United States" ) );
   EXPECT_EQ( game.releaseDate, QStringLiteral( "31/03/2023" ) );
   EXPECT_EQ( game.rating, QStringLiteral( "0.9" ) ) << "stars, not the age rating";
   EXPECT_EQ( game.players, QStringLiteral( "2" ) );
   EXPECT_EQ( game.playcount, QStringLiteral( "2" ) );
   EXPECT_EQ( gamelistDateTimeToDisplay( game.lastplayed ),
              QStringLiteral( "11/06/2026 20:23:23" ) );
   EXPECT_EQ( game.favorite, 1 );
   EXPECT_EQ( game.hidden, 0 );

   EXPECT_TRUE( list.at( 1 ).rating.isEmpty() ) << "0 stars is unrated";
   EXPECT_TRUE( list.at( 1 ).players.isEmpty() ) << "0 players is unknown";
}

TEST_F( LaunchBoxLibrary, RomsFollowThePathMapAndMediaTheLibraryFolder )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   EXPECT_EQ( list.romDir(), dir.filePath( QStringLiteral( "roms/gb" ) ) );
   EXPECT_EQ( list.at( 0 ).physicalRomPath,
              dir.filePath( QStringLiteral( "roms/gb/Moon (U).gb" ) ) );
   EXPECT_FALSE( list.at( 0 ).isOrphan );
   EXPECT_TRUE( list.at( 1 ).isOrphan );
   EXPECT_FALSE( list.at( 0 ).missingImage );
   EXPECT_TRUE( list.at( 0 ).missingVideo );
   EXPECT_TRUE( list.at( 1 ).missingImage );

   EXPECT_EQ( list.at( 0 ).variantRoms,
              QStringList{ dir.filePath( QStringLiteral( "roms/gb/Moon (E).gb" ) ) } )
      << "the entry for the game's own ROM is not a variant";
   EXPECT_EQ( unlistedRoms( list ),
              QStringList{ dir.filePath( QStringLiteral( "roms/gb/New.gb" ) ) } )
      << "a variant is listed already";
}

TEST_F( LaunchBoxLibrary, WithoutAMapTheDevicePathsStand )
{
   setPathMapping( root, {} );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   EXPECT_EQ( list.romDir(), QStringLiteral( "/storage/CARD/Games/gb" ) );
   EXPECT_TRUE( list.at( 0 ).isOrphan );
}

TEST_F( LaunchBoxLibrary, NothingIsWrittenYet )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   QImage picture( 2, 2, QImage::Format_RGB32 );
   picture.fill( Qt::red );
   GameFields values;
   values.name = QStringLiteral( "Changed" );

   EXPECT_FALSE( list.setFields( { 0 }, values, gfName ) );
   EXPECT_FALSE( list.setImage( 1, picture ) );
   EXPECT_FALSE( list.removeImage( 0 ) );
   EXPECT_FALSE( list.removeGame( 0 ) );
   EXPECT_FALSE( list.addGames( { dir.filePath( QStringLiteral( "roms/gb/New.gb" ) ) } ) );

   EXPECT_EQ( list.count(), 2 );
   EXPECT_EQ( list.at( 0 ).name, QStringLiteral( "2021: Moon" ) );
   EXPECT_FALSE( list.at( 0 ).missingImage );
   EXPECT_TRUE( QFileInfo::exists( list.at( 0 ).physicalImagePath ) );
   EXPECT_TRUE( QFileInfo::exists( list.at( 0 ).physicalRomPath ) );
   EXPECT_FALSE( QFileInfo::exists( dir.filePath( QStringLiteral( "roms/gb/Images" ) ) ) );
   EXPECT_EQ( bytesOf( xml ), Cst_GameBoy );
   EXPECT_EQ( QDir( launchBoxPlatformDir( root ) ).entryList( QDir::Files ).size(), 1 )
      << "no session backup either";
}

TEST_F( LaunchBoxLibrary, SyncAndSharingSayTheyCannotDoItYet )
{
   writeFile( dir.filePath( QStringLiteral( "es/gb/gamelist.xml" ) ), Cst_Gamelist );
   const QString es = dir.filePath( QStringLiteral( "es" ) );

   for ( const SyncPlan& plan :
         { planSync( systems(), es ), planSync( scanSystems( es ), root ) } ) {
      ASSERT_EQ( plan.systems.size(), 1 );
      EXPECT_TRUE( plan.systems[0].isEmpty() );
      EXPECT_EQ( plan.systems[0].problems.size(), 1 );
   }
   EXPECT_FALSE( buildSnapshot( systems().at( 0 ), false, {} ) );
}

TEST( LaunchBoxFormat, ValuesAreWrittenTheWayLaunchBoxStoresThem )
{
   const auto stored = []( GameField aField, const char* aShown ) {
      return launchBoxTag( aField ).toFile( QLatin1String( aShown ) );
   };
   EXPECT_EQ( stored( gfReleaseDate, "31/03/2023" ), QStringLiteral( "2023-03-31" ) );
   EXPECT_EQ( stored( gfReleaseDate, "1991" ), QStringLiteral( "1991-01-01" ) );
   EXPECT_TRUE( stored( gfReleaseDate, "june" ).isEmpty() );
   EXPECT_EQ( stored( gfRating, "0.9" ), QStringLiteral( "4.5" ) );
   EXPECT_EQ( stored( gfRating, "0,8" ), QStringLiteral( "4" ) );
   EXPECT_EQ( stored( gfRating, "" ), QStringLiteral( "0" ) );
   EXPECT_EQ( stored( gfPlayers, "1-4" ), QStringLiteral( "4" ) ) << "only the maximum has a place";
   EXPECT_EQ( stored( gfPlayers, "" ), QStringLiteral( "0" ) );
}

TEST( SystemKindFromLaunchBox, GivesAKindOfThatPlatformForEveryName )
{
   for ( int kind = 0; kind < skOther; ++kind ) {
      const QLatin1String name( systemInfo( static_cast<SystemKind>( kind ) ).lbName );
      if ( !name.isEmpty() ) {
         EXPECT_EQ( QLatin1String( systemInfo( systemKindFromLaunchBox( name ) ).lbName ), name );
      }
   }
   EXPECT_EQ( systemKindFromLaunchBox( QStringLiteral( "Arcade" ) ), skARC );
   EXPECT_EQ( systemKindFromLaunchBox( QStringLiteral( "My Platform" ) ), skOther );
   EXPECT_EQ( systemKindFromLaunchBox( QString() ), skOther );
}

TEST( MapDevicePath, ReplacesOnlyAWholeLeadingFolder )
{
   const PathMap map{ QStringLiteral( "/storage/A" ), QStringLiteral( "D:/roms" ) };

   EXPECT_EQ( mapDevicePath( map, QStringLiteral( "/storage/A/gb/x.gb" ) ),
              QStringLiteral( "D:/roms/gb/x.gb" ) );
   EXPECT_EQ( mapDevicePath( map, QStringLiteral( "/storage/AB/x.gb" ) ),
              QStringLiteral( "/storage/AB/x.gb" ) );
}

TEST( CommonFolder, IsTheDeepestSharedOne )
{
   EXPECT_TRUE( commonFolder( {} ).isEmpty() );
   EXPECT_EQ( commonFolder( { QStringLiteral( "/g/gb/a.gb" ) } ), QStringLiteral( "/g/gb" ) );
   EXPECT_EQ( commonFolder(
                 { QStringLiteral( "/g/MAME/x/a.zip" ), QStringLiteral( "/g/MAME/xy/b.zip" ) } ),
              QStringLiteral( "/g/MAME" ) );
   EXPECT_EQ( commonFolder( { QStringLiteral( "/a/x" ), QStringLiteral( "/b/y" ) } ),
              QStringLiteral( "/" ) );
}
