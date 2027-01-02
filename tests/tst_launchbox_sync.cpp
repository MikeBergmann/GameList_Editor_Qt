#include "Gamelist.h"
#include "GamelistFixture.h"
#include "LaunchBoxLibrary.h"
#include "QtPrinters.h"
#include "Snapshot.h"
#include "SnapshotSource.h"
#include "Sync.h"

#include <gtest/gtest.h>

#include <QSettings>

namespace {

QByteArray lbGame( const QByteArray& aRom, const QByteArray& aTitle, const QByteArray& aExtra = {} )
{
   return "<Game><ApplicationPath>/storage/CARD/Games/" + aRom + "</ApplicationPath><ID>" + aTitle +
          "</ID><Title>" + aTitle + "</Title>" + aExtra + "</Game>";
}

QByteArray esGame( const QByteArray& aRom, const QByteArray& aName, const QByteArray& aExtra = {} )
{
   return "<game><path>./" + aRom + "</path><name>" + aName + "</name>" + aExtra + "</game>";
}

QString allOf( const SyncPlan& aPlan )
{
   QStringList lines;
   for ( const SystemPlan& system : aPlan.systems )
      lines << system.problems;
   return lines.join( QLatin1Char( '\n' ) );
}

// <tmp>/es and <tmp>/es2 are legacy roots, <tmp>/lb and <tmp>/lb2 LaunchBox libraries whose
// card is <tmp>/card and <tmp>/card2.
struct LaunchBoxSync : testing::Test
{
   QTemporaryDir dir;
   QString es = dir.filePath( QStringLiteral( "es" ) );
   QString lb = dir.filePath( QStringLiteral( "lb" ) );
   QString card = dir.filePath( QStringLiteral( "card" ) );

   void SetUp() override
   {
      EXPECT_TRUE( QDir().mkpath( card ) );
      EXPECT_TRUE( QDir().mkpath( launchBoxPlatformDir( lb ) ) );
      mapCard( lb, card );
   }

   void TearDown() override { QSettings().remove( Cst_IniLaunchBoxPaths ); }

   static void mapCard( const QString& aRoot, const QString& aLocal )
   {
      setPathMapping( aRoot, { QStringLiteral( "/storage/CARD/Games" ), aLocal } );
   }

   static void putPlatform( const QString& aRoot, const QByteArray& aName,
                            const QByteArray& aGames )
   {
      writeFile( launchBoxPlatformDir( aRoot ) + QLatin1Char( '/' ) + QString::fromUtf8( aName ) +
                    QStringLiteral( ".xml" ),
                 "<LaunchBox><Platform><Name>" + aName + "</Name></Platform>" + aGames +
                    "</LaunchBox>" );
   }

   static void putFolder( const QString& aRoot, const char* aFolder, const QByteArray& aGames )
   {
      writeFile( aRoot + QLatin1Char( '/' ) + QLatin1String( aFolder ) +
                    QStringLiteral( "/gamelist.xml" ),
                 "<gameList>" + aGames + "</gameList>" );
   }

   static QVector<SystemEntry> systems( const QString& aRoot )
   {
      QVector<SystemEntry> found = scanSystems( aRoot );
      applySystemMap( found );
      return found;
   }

   static SyncPlan plan( const QString& aFrom, const QString& aTo )
   {
      return planSync( systems( aFrom ), aTo );
   }

   static void sync( const QString& aFrom, const QString& aTo )
   {
      const SyncReport report = applySync( plan( aFrom, aTo ) );
      EXPECT_FALSE( report.systems.isEmpty() );
      for ( const SystemReport& system : report.systems ) {
         EXPECT_TRUE( system.ok() ) << system.error.toStdString();
         EXPECT_TRUE( system.skipped.isEmpty() ) << system.skipped.join( ' ' ).toStdString();
      }
   }

   static Gamelist open( const SystemEntry& aSystem )
   {
      Gamelist list;
      const Result<> loaded = list.load( aSystem );
      EXPECT_TRUE( loaded );
      return list;
   }
};

const QByteArray Cst_EsExtra = "<desc>Fast &amp; blue</desc><image>./media/images/A.png</image>"
                               "<rating>0.9</rating><releasedate>19910000T000000</releasedate>"
                               "<players>1-4</players><region>us</region>";

}  // namespace

TEST_F( LaunchBoxSync, AnEsSystemBecomesANewPlatformAndIsThenQuiet )
{
   putFolder( es, "gb", esGame( "sub/A.gb", "A: One", Cst_EsExtra ) );
   writeFile( es + QStringLiteral( "/gb/sub/A.gb" ), "rom" );
   writeFile( es + QStringLiteral( "/gb/media/images/A.png" ), "png" );

   sync( es, lb );

   const QVector<SystemEntry> made = systems( lb );
   ASSERT_EQ( made.size(), 1 );
   EXPECT_EQ( made[0].folderName, QStringLiteral( "Nintendo Game Boy" ) )
      << "the file is named the way LaunchBox names it";
   const Gamelist list = open( made[0] );
   ASSERT_EQ( list.count(), 1 );
   const Game& game = list.at( 0 );
   EXPECT_EQ( game.romPath, QStringLiteral( "/storage/CARD/Games/gb/sub/A.gb" ) );
   EXPECT_TRUE( QFileInfo::exists( card + QStringLiteral( "/gb/sub/A.gb" ) ) );
   EXPECT_EQ( game.name, QStringLiteral( "A: One" ) );
   EXPECT_EQ( game.description, QStringLiteral( "Fast & blue" ) );
   EXPECT_EQ( game.players, QStringLiteral( "4" ) );
   EXPECT_TRUE( game.region.isEmpty() ) << "the two name regions differently";
   EXPECT_EQ( list.domText( 0, QLatin1StringView( "Platform" ) ),
              QStringLiteral( "Nintendo Game Boy" ) );
   EXPECT_FALSE( list.domText( 0, QLatin1StringView( "ID" ) ).isEmpty() );
   EXPECT_TRUE( QFileInfo( game.physicalImagePath ).fileName().startsWith( "A_ One" ) );
   EXPECT_FALSE( game.missingImage );
}

TEST_F( LaunchBoxSync, ASecondSyncFindsNothingInEitherDirection )
{
   putFolder( es, "gb", esGame( "A.gb", "A", Cst_EsExtra ) + esGame( "B.gb", "B" ) );
   writeFile( es + QStringLiteral( "/gb/A.gb" ), "rom" );
   writeFile( es + QStringLiteral( "/gb/B.gb" ), "rom" );
   writeFile( es + QStringLiteral( "/gb/media/images/A.png" ), "png" );
   putPlatform( lb, "Nintendo Game Boy", lbGame( "gb/B.gb", "Old B" ) );
   putPlatform( lb, "Sony PSP", lbGame( "psp/C.iso", "C" ) );
   writeFile( card + QStringLiteral( "/gb/B.gb" ), "rom" );
   writeFile( card + QStringLiteral( "/psp/C.iso" ), "rom" );

   sync( es, lb );

   EXPECT_TRUE( plan( es, lb ).isEmpty() );
   const SyncPlan back = plan( lb, es );
   ASSERT_EQ( back.systems.size(), 1 ) << allOf( back ).toStdString();
   EXPECT_EQ( back.systems[0].pair.target.folderName, QStringLiteral( "psp" ) )
      << "1-4 players and a bare year must survive a target that cannot store them";
}

TEST_F( LaunchBoxSync, LaunchBoxFillsAnEsdeFolderWithMediaByRomName )
{
   const QString esde = dir.filePath( QStringLiteral( "ES-DE" ) );
   writeFile( esde + QStringLiteral( "/settings/es_settings.xml" ), "<?xml version=\"1.0\"?>\n" );
   EXPECT_TRUE( QDir().mkpath( esde + QStringLiteral( "/gamelists" ) ) );
   putPlatform( lb, "Nintendo Game Boy",
                lbGame( "gb/A.gb", "Title",
                        "<StarRatingFloat>4.5</StarRatingFloat><MaxPlayers>0</MaxPlayers>"
                        "<AndroidBoxFrontFullPath>Images/Title.jpg</AndroidBoxFrontFullPath>" ) );
   writeFile( card + QStringLiteral( "/gb/A.gb" ), "rom" );
   writeFile( lb + QStringLiteral( "/Images/Title.jpg" ), "jpg" );

   sync( lb, esde );

   const QVector<SystemEntry> made = systems( esde );
   ASSERT_EQ( made.size(), 1 );
   EXPECT_EQ( made[0].folderName, QStringLiteral( "gb" ) );
   const Gamelist list = open( made[0] );
   EXPECT_EQ( list.at( 0 ).romPath, QStringLiteral( "./A.gb" ) );
   EXPECT_EQ( list.at( 0 ).rating, QStringLiteral( "0.9" ) );
   EXPECT_EQ( QFileInfo( list.at( 0 ).physicalImagePath ).fileName(), QStringLiteral( "A.jpg" ) );
   EXPECT_TRUE( QFileInfo::exists( dir.filePath( QStringLiteral( "ROMs/gb/A.gb" ) ) ) );
   EXPECT_TRUE( plan( lb, esde ).systems.isEmpty() );
}

TEST_F( LaunchBoxSync, LaunchBoxToLaunchBoxKeepsRegionAndDatabaseId )
{
   const QString other = dir.filePath( QStringLiteral( "lb2" ) );
   const QString card2 = dir.filePath( QStringLiteral( "card2" ) );
   EXPECT_TRUE( QDir().mkpath( card2 ) && QDir().mkpath( launchBoxPlatformDir( other ) ) );
   mapCard( other, card2 );
   putPlatform( lb, "Nintendo Game Boy",
                lbGame( "gb/A.gb", "A",
                        "<Region>Europe</Region><DatabaseID>42</DatabaseID>"
                        "<ReleaseDate>1991-06-23</ReleaseDate>" ) );
   writeFile( card + QStringLiteral( "/gb/A.gb" ), "rom" );

   sync( lb, other );

   const Gamelist list = open( systems( other ).value( 0 ) );
   EXPECT_EQ( list.at( 0 ).region, QStringLiteral( "Europe" ) );
   EXPECT_EQ( list.at( 0 ).databaseId, QStringLiteral( "42" ) );
   EXPECT_TRUE( QFileInfo::exists( card2 + QStringLiteral( "/gb/A.gb" ) ) );
   EXPECT_TRUE( plan( lb, other ).systems.isEmpty() );
}

TEST_F( LaunchBoxSync, OnlyOneEsSystemTakesAPlatform )
{
   putFolder( es, "fba", esGame( "a.zip", "A" ) );
   putFolder( es, "mame", esGame( "b.zip", "B" ) );
   putFolder( es, "amiga1200", esGame( "c.adf", "C" ) );
   putFolder( es, "amiga600", esGame( "d.adf", "D" ) );
   putFolder( es, "homebrew", esGame( "e.bin", "E" ) );
   putPlatform( lb, "Arcade", lbGame( "MAME/b.zip", "B" ) );

   const QVector<SystemPair> pairs = pairSystems( systems( es ), lb );

   int arcade = 0;
   int amiga = 0;
   for ( const SystemPair& pair : pairs ) {
      if ( !pair.problem.isEmpty() )
         continue;
      arcade += pair.target.folderName == QLatin1String( "Arcade" );
      amiga += pair.target.folderName == QLatin1String( "Commodore Amiga" );
      EXPECT_NE( pair.source.folderName, QStringLiteral( "homebrew" ) )
         << "an unknown folder has no platform name";
   }
   EXPECT_EQ( arcade, 1 ) << "two masters in one file would undo each other";
   EXPECT_EQ( amiga, 1 ) << "nor may two create the same file";
   EXPECT_EQ( pairs.size(), 5 );
}

TEST_F( LaunchBoxSync, AnotherVersionOfAGameIsNotAddedAgain )
{
   putFolder( es, "gb", esGame( "A (E).gb", "A Europe" ) );
   writeFile( es + QStringLiteral( "/gb/A (E).gb" ), "rom" );
   putPlatform( lb, "Nintendo Game Boy",
                lbGame( "gb/A (U).gb", "A" ) +
                   "<AdditionalApplication><GameID>A</GameID><ApplicationPath>"
                   "/storage/CARD/Games/gb/A (E).gb</ApplicationPath></AdditionalApplication>" );

   const SyncPlan found = plan( es, lb );

   EXPECT_TRUE( found.isEmpty() );
   EXPECT_TRUE( allOf( found ).contains( QStringLiteral( "another version of A" ) ) );
}

TEST_F( LaunchBoxSync, WithoutTheCardOnlyListedGamesAreUpdated )
{
   setPathMapping( lb, {} );
   putFolder( es, "gb", esGame( "A.gb", "A new" ) + esGame( "B.gb", "B" ) );
   writeFile( es + QStringLiteral( "/gb/A.gb" ), "rom" );
   writeFile( es + QStringLiteral( "/gb/B.gb" ), "rom" );
   putFolder( es, "psp", esGame( "C.iso", "C" ) );
   writeFile( es + QStringLiteral( "/psp/C.iso" ), "rom" );
   putPlatform( lb, "Nintendo Game Boy", lbGame( "gb/A.gb", "A" ) );

   const SyncPlan found = plan( es, lb );

   ASSERT_EQ( found.systems.size(), 2 );
   ASSERT_EQ( found.systems[0].games.size(), 1 );
   EXPECT_EQ( found.systems[0].games[0].targetIndex, 0 );
   EXPECT_TRUE( found.systems[0].games[0].rom.files.isEmpty() );
   EXPECT_EQ( found.systems[0].problems.size(), 1 ) << "one line, not one per game";
   EXPECT_TRUE( found.systems[1].isEmpty() ) << "no empty platform for games without a place";

   EXPECT_TRUE( applySync( found ).systems.value( 0 ).ok() );
   EXPECT_EQ( open( systems( lb ).value( 0 ) ).at( 0 ).name, QStringLiteral( "A new" ) );
}

TEST_F( LaunchBoxSync, AMasterWithoutItsCardStillUpdatesListedGames )
{
   setPathMapping( lb, {} );
   putPlatform( lb, "Nintendo Game Boy", lbGame( "gb/A.gb", "A new" ) + lbGame( "gb/B.gb", "B" ) );
   putFolder( es, "gb", esGame( "A.gb", "A" ) );
   writeFile( es + QStringLiteral( "/gb/A.gb" ), "rom" );

   const SyncPlan found = plan( lb, es );

   ASSERT_EQ( found.systems.size(), 1 );
   EXPECT_EQ( found.systems[0].games.size(), 1 );
   EXPECT_EQ( found.systems[0].problems.size(), 1 );
   EXPECT_TRUE( applySync( found ).systems.value( 0 ).ok() );
   EXPECT_EQ( open( systems( es ).value( 0 ) ).at( 0 ).name, QStringLiteral( "A new" ) );
}

TEST_F( LaunchBoxSync, TheRomFolderIsTheOneBelowTheFolderMostSystemsShare )
{
   putPlatform( lb, "Arcade", lbGame( "MAME/roms/a.zip", "A" ) );
   putPlatform( lb, "Nintendo Game Boy", lbGame( "gb/A.gb", "A" ) );
   putPlatform( lb, "Sony PSP", lbGame( "psp/A.iso", "A" ) );
   QVector<SystemEntry> found = systems( lb );

   EXPECT_EQ( setLaunchBoxRomDirs( found ), QStringLiteral( "/storage/CARD/Games" ) );

   EXPECT_EQ( found[0].romDir, card + QStringLiteral( "/MAME" ) )
      << "roms/a.zip must match ./roms/a.zip on the other side";
   EXPECT_EQ( open( found[0] ).romDir(), card + QStringLiteral( "/MAME" ) );
   EXPECT_EQ( found[1].romDir, card + QStringLiteral( "/gb" ) );
}

TEST_F( LaunchBoxSync, APlatformWithASlashGetsAFileAndKeepsItsName )
{
   putFolder( es, "ti99", esGame( "A.bin", "A" ) );
   writeFile( es + QStringLiteral( "/ti99/A.bin" ), "rom" );

   sync( es, lb );

   const SystemEntry made = systems( lb ).value( 0 );
   EXPECT_EQ( made.kind, skTI99 );
   EXPECT_EQ( open( made ).domText( 0, QLatin1StringView( "Platform" ) ),
              QStringLiteral( "Texas Instruments TI 99/4A" ) );
}

TEST_F( LaunchBoxSync, ASnapshotFromAnotherDeviceGoesIntoALibrary )
{
   putFolder( es, "gb", esGame( "A.gb", "A", Cst_EsExtra ) );
   writeFile( es + QStringLiteral( "/gb/A.gb" ), "rom" );
   writeFile( es + QStringLiteral( "/gb/media/images/A.png" ), "png" );
   const Result<SystemSnapshot> snapshot = buildSnapshot( systems( es ).at( 0 ) );
   ASSERT_TRUE( snapshot );
   const Result<std::shared_ptr<SnapshotSource>> source =
      SnapshotSource::open( snapshot.value(), [&]( int aIndex, const QString& aTo ) -> Result<> {
         QFile::remove( aTo );
         if ( !QFile::copy( snapshotFilePath( systems( es ).at( 0 ), snapshot.value(), aIndex ),
                            aTo ) )
            return Error{ QStringLiteral( "copy failed" ) };
         return {};
      } );
   ASSERT_TRUE( source );

   const SystemPair pair = pairSystems( { source.value()->system() }, lb ).value( 0 );
   const SystemPlan planned = planSystem( pair, {}, *source.value() );
   const SystemReport report = applySystem( planned, {}, source.value().get() );

   EXPECT_TRUE( report.ok() ) << report.error.toStdString();
   EXPECT_EQ( report.added, 1 );
   EXPECT_EQ( report.mediaCopied, 1 );
   EXPECT_TRUE( QFileInfo::exists( card + QStringLiteral( "/gb/A.gb" ) ) );
}

TEST_F( LaunchBoxSync, AMasterWithoutARatingKeepsTheStars )
{
   putFolder( es, "gb", esGame( "Zero.gb", "Zero", "<rating>0</rating>" ) );
   writeFile( es + QStringLiteral( "/gb/Zero.gb" ), "rom" );
   putPlatform( lb, "Nintendo Game Boy",
                lbGame( "gb/Zero.gb", "Zero", "<StarRatingFloat>4</StarRatingFloat>" ) );

   sync( es, lb );

   EXPECT_EQ( open( systems( lb ).first() ).at( 0 ).rating, QStringLiteral( "0.8" ) )
      << "LaunchBox stores 0 as no rating";
}

TEST_F( LaunchBoxSync, GenresBecomeLaunchBoxsAndRicherOnesStay )
{
   const auto genre = []( const QByteArray& aText ) { return "<genre>" + aText + "</genre>"; };
   putFolder( es, "gb",
              esGame( "New.gb", "New", genre( "Jump 'n Run" ) ) +
                 esGame( "Rich.gb", "Rich", genre( "Plattform" ) ) +
                 esGame( "Other.gb", "Other", genre( "Puzzle" ) ) +
                 esGame( "Odd.gb", "Odd", genre( "Various" ) ) );
   for ( const char* rom : { "New.gb", "Rich.gb", "Other.gb", "Odd.gb" } )
      writeFile( es + QStringLiteral( "/gb/" ) + QLatin1String( rom ), "rom" );
   putPlatform( lb, "Nintendo Game Boy",
                lbGame( "gb/Rich.gb", "Rich", "<Genre>Action; Platform</Genre>" ) +
                   lbGame( "gb/Other.gb", "Other", "<Genre>Action</Genre>" ) +
                   lbGame( "gb/Odd.gb", "Odd", "<Genre>Action</Genre>" ) );

   sync( es, lb );

   const Gamelist list = open( systems( lb ).first() );
   ASSERT_EQ( list.count(), 4 );
   EXPECT_EQ( list.at( 0 ).genre, QStringLiteral( "Action; Platform" ) )
      << "the gamelist's Plattform is already in it";
   EXPECT_EQ( list.at( 1 ).genre, QStringLiteral( "Puzzle" ) ) << "the master wins";
   EXPECT_EQ( list.at( 2 ).genre, QStringLiteral( "Action" ) )
      << "a genre without a picture must not replace one that has it";
   EXPECT_EQ( list.at( 3 ).genre, QStringLiteral( "Platform" ) );
   EXPECT_TRUE( plan( es, lb ).isEmpty() );

   const SyncPlan back = plan( lb, es );
   ASSERT_EQ( back.systems.size(), 1 );
   ASSERT_EQ( back.systems[0].games.size(), 1 )
      << "only Various is replaced; Plattform and Jump 'n Run stay in the gamelist";
}
