#include "Gamelist.h"
#include "GamelistFilter.h"
#include "GamelistFixture.h"
#include "LaunchBoxLibrary.h"
#include "MediaOps.h"
#include "QtPrinters.h"
#include "Snapshot.h"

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

QImage picture()
{
   QImage image( 2, 2, QImage::Format_RGB32 );
   image.fill( Qt::red );
   return image;
}

constexpr QLatin1StringView Cst_Platform{ "Platform" };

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

TEST_F( LaunchBoxLibrary, AnEditChangesOnlyItsLinesAndTheDate )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   ASSERT_TRUE( list.save() );
   EXPECT_EQ( bytesOf( xml ), Cst_GameBoy ) << "a save without an edit must not touch a byte";

   GameFields values;
   values.genre = QStringLiteral( "Puzzle" );
   values.releaseDate = QStringLiteral( "01/02/1990" );
   values.rating = QStringLiteral( "0.5" );
   values.favorite = 0;
   ASSERT_TRUE( list.setFields( { 0 }, values, filledFields( values ) ) );

   QByteArray expected = Cst_GameBoy;
   expected.replace( "<Genre>Adventure", "<Genre>Puzzle" );
   expected.replace( "2023-03-31", "1990-02-01" );
   expected.replace( "<StarRatingFloat>4.5", "<StarRatingFloat>2.5" );
   expected.replace( "<Favorite>true", "<Favorite>false" );
   const QString modified = list.domText( 0, QLatin1StringView( "DateModified" ) );
   expected.replace(
      "Box - Front - Full/2021_ Moon.jpg</AndroidBoxFrontFullPath>\n    <AndroidVideoPath>Videos/Nintendo Game Boy/2021_ Moon.mp4</AndroidVideoPath>\n",
      "Box - Front - Full/2021_ Moon.jpg</AndroidBoxFrontFullPath>\n    <AndroidVideoPath>Videos/Nintendo Game Boy/2021_ Moon.mp4</AndroidVideoPath>\n    <DateModified>" +
         modified.toUtf8() + "</DateModified>\n" );
   EXPECT_EQ( bytesOf( xml ), expected );
   const QDateTime when = QDateTime::fromString( modified, Qt::ISODateWithMs );
   EXPECT_LT( qAbs( when.secsTo( QDateTime::currentDateTime() ) ), 60 ) << modified.toStdString();
   EXPECT_EQ( modified.size(), 29 ) << "milliseconds and an offset: " << modified.toStdString();
}

TEST_F( LaunchBoxLibrary, ANewGameGetsAnIdItsPlatformAndTheDevicePath )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   const Result<int> added =
      list.addGames( { dir.filePath( QStringLiteral( "roms/gb/New.gb" ) ) } );
   ASSERT_TRUE( added ) << added.error().toStdString();

   Gamelist again;
   ASSERT_TRUE( again.load( systems().at( 0 ) ) );
   ASSERT_EQ( again.count(), 3 );
   EXPECT_EQ( again.at( 2 ).romPath, QStringLiteral( "/storage/CARD/Games/gb/New.gb" ) );
   EXPECT_FALSE( again.at( 2 ).isOrphan );
   EXPECT_EQ( again.at( 2 ).name, QStringLiteral( "New" ) );
   EXPECT_EQ( again.domText( 2, QLatin1StringView( "ID" ) ).size(), 36 );
   EXPECT_EQ( again.domText( 2, Cst_Platform ), QStringLiteral( "Nintendo Game Boy" ) );
   EXPECT_FALSE( again.domText( 2, QLatin1StringView( "DateAdded" ) ).isEmpty() );
   const QByteArray content = bytesOf( xml );
   EXPECT_LT( content.indexOf( "New.gb" ), content.indexOf( "<AdditionalApplication>" ) );
}

TEST_F( LaunchBoxLibrary, APictureReplacesFullAndThumbAndIsNamedByTitle )
{
   const QString images = root + QStringLiteral( "/Images/Nintendo Game Boy/Box - Front - " );
   writeFile( images + QStringLiteral( "Thumb/2021_ Moon.jpg" ), "thumb" );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   ASSERT_TRUE( list.setImage( 0, picture() ) );

   const QString link =
      QStringLiteral( "Images/Nintendo Game Boy/Box - Front - Full/2021_ Moon.png" );
   EXPECT_EQ( list.domText( 0, QLatin1StringView( "AndroidBoxFrontFullPath" ) ), link );
   EXPECT_EQ( list.domText( 0, QLatin1StringView( "AndroidBoxFrontThumbPath" ) ), link );
   EXPECT_EQ( list.domText( 0, QLatin1StringView( "BoxFrontImageDownloaded" ) ), Cst_True );
   EXPECT_TRUE( QFileInfo::exists( root + QLatin1Char( '/' ) + link ) );
   EXPECT_FALSE( QFileInfo::exists( images + QStringLiteral( "Full/2021_ Moon.jpg" ) ) );
   EXPECT_FALSE( QFileInfo::exists( images + QStringLiteral( "Thumb/2021_ Moon.jpg" ) ) )
      << "nothing links to the old thumb any more";

   ASSERT_TRUE( list.removeImage( 0 ) );
   EXPECT_FALSE( QFileInfo::exists( root + QLatin1Char( '/' ) + link ) );
   EXPECT_TRUE( list.at( 0 ).missingImage );
   const QByteArray content = bytesOf( xml );
   EXPECT_TRUE( content.contains( "<AndroidBoxFrontThumbPath />" ) ) << "emptied, not removed";
   EXPECT_TRUE( content.contains( "<BoxFrontImageDownloaded>false<" ) );
}

TEST_F( LaunchBoxLibrary, AGameWithTheSameTitleGetsANumberedFile )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   GameFields values;
   values.name = QStringLiteral( "2021: Moon" );
   ASSERT_TRUE( list.setFields( { 1 }, values, gfName ) );
   ASSERT_TRUE( list.setImage( 0, picture() ) );

   ASSERT_TRUE( list.setImage( 1, picture() ) );

   EXPECT_TRUE( list.at( 1 ).imagePath.endsWith( QStringLiteral( "/2021_ Moon-01.png" ) ) )
      << list.at( 1 ).imagePath.toStdString();
   EXPECT_FALSE( list.at( 0 ).missingImage );
}

TEST_F( LaunchBoxLibrary, ABatchKeepsAFileWhoseNameItReused )
{
   const QString full = QStringLiteral( "Images/Nintendo Game Boy/Box - Front - Full/2021_ Moon" );
   QByteArray content = Cst_GameBoy;
   content.replace( full.toUtf8() + ".jpg", full.toUtf8() + "-01.png" );
   content.replace( "<Title>Gone</Title>", "<Title>2021: Moon</Title>" );
   writeFile( xml, content );
   writeFile( root + QLatin1Char( '/' ) + full + QStringLiteral( "-01.png" ), "old" );
   const QString source = dir.filePath( QStringLiteral( "new.png" ) );
   ASSERT_TRUE( picture().save( source ) );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   ASSERT_TRUE( list.copyMedia( { { 0, true, source }, { 1, true, source } } ) );

   EXPECT_EQ( list.at( 1 ).imagePath, full + QStringLiteral( "-01.png" ) );
   EXPECT_EQ( bytesOf( list.at( 1 ).physicalImagePath ), bytesOf( source ) )
      << "game 0 gave the name up, game 1 took it";
}

TEST_F( LaunchBoxLibrary, AFailedSaveLeavesGameFilesAndDocumentAsTheyWere )
{
   const QString images = root + QStringLiteral( "/Images/Nintendo Game Boy/Box - Front - " );
   writeFile( images + QStringLiteral( "Thumb/2021_ Moon.jpg" ), "thumb" );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   ASSERT_TRUE( list.save() );
   ASSERT_TRUE( QFile::remove( xml ) );
   ASSERT_TRUE( QDir().mkpath( xml ) );  // a file cannot be renamed over a folder

   EXPECT_FALSE( list.setImage( 0, picture() ) );
   EXPECT_FALSE( list.removeImage( 0 ) );
   EXPECT_FALSE( list.removeGame( 0 ) );
   EXPECT_FALSE( list.addGames( { dir.filePath( QStringLiteral( "roms/gb/New.gb" ) ) } ) );

   EXPECT_EQ( list.count(), 2 );
   EXPECT_TRUE( QFileInfo::exists( images + QStringLiteral( "Thumb/2021_ Moon.jpg" ) ) );
   EXPECT_TRUE( QFileInfo::exists( images + QStringLiteral( "Full/2021_ Moon.jpg" ) ) );
   EXPECT_FALSE( QFileInfo::exists( images + QStringLiteral( "Full/2021_ Moon.png" ) ) );
   ASSERT_TRUE( QDir().rmdir( xml ) );
   ASSERT_TRUE( list.save() );
   EXPECT_EQ( QString::fromUtf8( bytesOf( xml ) ), QString::fromUtf8( Cst_GameBoy ) )
      << "thumb link, flags, variants and date are back";
}

TEST_F( LaunchBoxLibrary, RemovingAGameTakesItsVariantRowsAndEveryPicture )
{
   const QString logo =
      QStringLiteral( "Images/Nintendo Game Boy/Clear Logo - Full/2021_ Moon.png" );
   const QString shared = QStringLiteral( "Images/Nintendo Game Boy/Fanart/Shared.png" );
   QByteArray content = Cst_GameBoy;
   content.replace( "    <Title>2021: Moon</Title>\n",
                    "    <Title>2021: Moon</Title>\n    <AndroidClearLogoFullPath>" +
                       logo.toUtf8() + "</AndroidClearLogoFullPath>\n    <AndroidBackgroundPath>" +
                       shared.toUtf8() + "</AndroidBackgroundPath>\n" );
   content.replace( "    <Title>Gone</Title>\n",
                    "    <Title>Gone</Title>\n    <AndroidBackgroundPath>" + shared.toUtf8() +
                       "</AndroidBackgroundPath>\n" );
   writeFile( xml, content );
   writeFile( root + QLatin1Char( '/' ) + logo, "logo" );
   writeFile( root + QLatin1Char( '/' ) + shared, "shared" );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   const QString cover = list.at( 0 ).physicalImagePath;

   ASSERT_TRUE( list.removeGame( 0 ) );

   EXPECT_FALSE( bytesOf( xml ).contains( "AdditionalApplication" ) );
   EXPECT_FALSE( QFileInfo::exists( cover ) );
   EXPECT_FALSE( QFileInfo::exists( root + QLatin1Char( '/' ) + logo ) );
   EXPECT_TRUE( QFileInfo::exists( root + QLatin1Char( '/' ) + shared ) )
      << "the other game still shows it";
   EXPECT_FALSE( QFileInfo::exists( dir.filePath( QStringLiteral( "roms/gb/Moon (U).gb" ) ) ) );
   EXPECT_TRUE( QFileInfo::exists( dir.filePath( QStringLiteral( "roms/gb/Moon (E).gb" ) ) ) )
      << "a variant's ROM is not the game's own and stays";
}

TEST_F( LaunchBoxLibrary, KidGameIsNeitherOfferedNorSaved )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   GameFields values;
   values.kidGame = 1;

   EXPECT_FALSE( list.storedFields() & gfKidGame );
   EXPECT_FALSE( filterOffered( list, FilterCategory::KidGame ) );
   EXPECT_TRUE( filterOffered( list, FilterCategory::Favorite ) );
   ASSERT_TRUE( list.setFields( { 0 }, values, gfKidGame ) );
   EXPECT_EQ( bytesOf( xml ), Cst_GameBoy ) << "nothing to store, so no save and no new date";
}

TEST_F( LaunchBoxLibrary, AScrapeStoresTheDatabaseIdAndAnEditKeepsIt )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   GameFields values = gameFields( list.at( 0 ) );
   values.databaseId = QStringLiteral( "4711" );

   ASSERT_TRUE( applyScrape( list, 0, values, true, QImage(), QString() ) );
   EXPECT_TRUE( bytesOf( xml ).contains( "<DatabaseID>4711</DatabaseID>" ) );

   values.databaseId.clear();
   values.genre = QStringLiteral( "Shooter" );
   ASSERT_TRUE( applyScrape( list, 0, values, true, QImage(), QString() ) );
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );
   EXPECT_EQ( list.at( 0 ).databaseId, QStringLiteral( "4711" ) )
      << "the edit panel and screenscraper.fr know no id";
   EXPECT_EQ( list.at( 0 ).genre, QStringLiteral( "Shooter" ) );
}

TEST_F( LaunchBoxLibrary, ExistingMediaIsFoundByTheTitle )
{
   const QString full = QStringLiteral( "Images/Nintendo Game Boy/Box - Front - Full/2021_ Moon" );
   const QString video = QStringLiteral( "Videos/Nintendo Game Boy/2021_ Moon-01.mp4" );
   QByteArray content = Cst_GameBoy;
   content.replace( full.toUtf8() + ".jpg", "" );
   writeFile( xml, content );
   writeFile( root + QLatin1Char( '/' ) + video, "video" );
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   const QVector<MediaLink> found = unlinkedMedia( list );

   ASSERT_EQ( found.size(), 2 );
   ASSERT_TRUE( list.linkMedia( found ) );
   EXPECT_EQ( list.at( 0 ).imagePath, full + QStringLiteral( ".jpg" ) );
   EXPECT_EQ( list.at( 0 ).videoPath, video ) << "a numbered file counts too";
   EXPECT_TRUE( mediaActionNotice( list, false ).isEmpty() );
   EXPECT_FALSE( mediaActionNotice( list, true ).isEmpty() );
}

TEST_F( LaunchBoxLibrary, AddingRomsSkipsTheVariantsOfAGame )
{
   Gamelist list;
   ASSERT_TRUE( list.load( systems().at( 0 ) ) );

   EXPECT_EQ( unlistedRoms( list ),
              QStringList( dir.filePath( QStringLiteral( "roms/gb/New.gb" ) ) ) );
}

TEST_F( LaunchBoxLibrary, SharingSaysItCannotDoItYet )
{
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
   EXPECT_EQ( stored( gfRating, "14" ), QStringLiteral( "3.5" ) ) << "a raw 0 to 20 note";
   EXPECT_EQ( stored( gfRating, "1" ), QStringLiteral( "5" ) );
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

TEST( LaunchBoxFileName, ReplacesWhatAFileNameCannotHoldAndTheApostrophe )
{
   EXPECT_EQ( launchBoxFileName( QStringLiteral( "A: B's \"C\" / D?" ) ),
              QStringLiteral( "A_ B_s _C_ _ D_" ) );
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

TEST( LaunchBoxGenres, ReadsEnglishAndGermanNames )
{
   const QVector<QPair<QString, QString>> cases = {
      { QStringLiteral( "Plattform / Jump 'n' Run Scrolling-Plattform" ),
        QStringLiteral( "Platform" ) },
      { QStringLiteral( "Shoot'em Up - Shoot'em Up / Horizontal" ), QStringLiteral( "Shooter" ) },
      { QStringLiteral( "Shot 'em Up" ), QStringLiteral( "Shooter" ) },
      { QStringLiteral( "Action-Plattform-Shooter / Run and Gun-Shooter" ),
        QStringLiteral( "Action; Platform; Shooter" ) },
      { QStringLiteral( "Abenteuer / Survival-Horror-Abenteuer" ),
        QStringLiteral( "Adventure; Horror" ) },
      { QStringLiteral( "Role playing games / Tactical RPG" ), QStringLiteral( "Role-Playing" ) },
      { QStringLiteral( "Beat'em Up" ), QStringLiteral( "Beat 'em Up" ) },
      { QStringLiteral( "Race, Driving" ), QStringLiteral( "Racing" ) },
      { QStringLiteral( "Jump 'n Run" ), QStringLiteral( "Platform" ) },
      { QStringLiteral( "Plattform / Kampf Scrolling-Plattform" ), QStringLiteral( "Platform" ) },
      { QStringLiteral( "Various" ), QString() },
      { QStringLiteral( "Transportation, Interaction" ), QString() },
   };
   for ( const auto& [text, genres] : cases )
      EXPECT_EQ( launchBoxGenres( text ), genres ) << text.toStdString();
}

TEST( LaunchBoxGenres, KeepsLaunchBoxsOwnNames )
{
   for ( const char* name : { "Action",
                              "Adventure",
                              "Beat 'em Up",
                              "Board Game",
                              "Casino",
                              "Construction and Management Simulation",
                              "Education",
                              "Fighting",
                              "Flight Simulator",
                              "Horror",
                              "Life Simulation",
                              "MMO",
                              "Music",
                              "Party",
                              "Platform",
                              "Puzzle",
                              "Quiz",
                              "Racing",
                              "Role-Playing",
                              "Sandbox",
                              "Shooter",
                              "Sports",
                              "Stealth",
                              "Strategy",
                              "Vehicle Simulation",
                              "Visual Novel",
                              "Shooter; Action" } )
      EXPECT_EQ( launchBoxGenres( QLatin1String( name ) ), QLatin1String( name ) )
         << "a second run must find nothing to change";
}
