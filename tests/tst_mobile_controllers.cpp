// The mobile controllers run without QML: driven the way a page would, over the shared fixture.

#include "ActionsController.h"
#include "FileBrowserController.h"
#include "GameEditController.h"
#include "GamelistFixture.h"
#include "GamesController.h"
#include "LibraryController.h"
#include "QtPrinters.h"
#include "ScrapeController.h"
#include "SettingsController.h"
#include "SyncController.h"
#include "Systems.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QImage>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>

namespace {

int systemIndex( const LibraryController& aLibrary, const QString& aFolder )
{
   const QVariantList systems = aLibrary.systems();
   for ( int i = 0; i < systems.size(); ++i )
      if ( systems.at( i ).toMap().value( QStringLiteral( "folder" ) ) == aFolder )
         return i;
   return -1;
}

struct MobileFixture : Fixture
{
   LibraryController library;
   GamesController games{ &library };
   GameEditController edit{ &library, &games };

   MobileFixture()
   {
      EXPECT_TRUE( library.openRoot( dir.path() ) );
      EXPECT_TRUE( library.selectSystem( systemIndex( library, QStringLiteral( "snes" ) ) ) );
   }
};

TEST( LibraryController, ListsSystemsWithAGamelistAndRemembersTheRoot )
{
   Fixture fixture;
   LibraryController library;

   ASSERT_TRUE( library.openRoot( fixture.dir.path() ) );
   EXPECT_EQ( library.systems().size(), 2 );
   EXPECT_FALSE( library.isLoaded() );
   EXPECT_EQ( library.lastFolder(), fixture.dir.path() );

   const QVariantMap snes =
      library.systems().at( systemIndex( library, QStringLiteral( "snes" ) ) ).toMap();
   EXPECT_TRUE( snes.value( QStringLiteral( "logo" ) )
                   .toString()
                   .startsWith( QStringLiteral( "qrc:/SystemsLogos/" ) ) );
}

TEST( LibraryController, FailsOnAFolderWithoutGamelists )
{
   QTemporaryDir empty;
   LibraryController library;

   EXPECT_FALSE( library.openRoot( empty.path() ) );
   EXPECT_TRUE( library.systems().isEmpty() );
   EXPECT_FALSE( library.error().isEmpty() );
}

TEST( LibraryController, ReportsAGamelistThatDoesNotLoadAndDetachesTheOldOne )
{
   Fixture fixture;
   LibraryController library;
   ASSERT_TRUE( library.openRoot( fixture.dir.path() ) );
   const int snes = systemIndex( library, QStringLiteral( "snes" ) );
   ASSERT_TRUE( library.selectSystem( snes ) );
   ASSERT_NE( library.gamelist(), nullptr );

   writeFile( fixture.snes.gamelistPath, "<gameList><game>" );
   EXPECT_FALSE( library.selectSystem( snes ) );
   EXPECT_EQ( library.gamelist(), nullptr );
   EXPECT_EQ( library.current(), -1 );
   EXPECT_FALSE( library.error().isEmpty() );
   EXPECT_FALSE( library.selectSystem( 99 ) );
}

TEST( LibraryController, MapsAnUnknownFolderToASystemTypeAndForgetsItAgain )
{
   Fixture fixture;
   writeFile( fixture.path( "amiga500/gamelist.xml" ), Cst_Gamelist );
   LibraryController library;
   ASSERT_TRUE( library.openRoot( fixture.dir.path() ) );
   const int amiga = systemIndex( library, QStringLiteral( "amiga500" ) );
   const int snes = systemIndex( library, QStringLiteral( "snes" ) );
   EXPECT_TRUE( library.canSetKind( amiga ) );
   EXPECT_FALSE( library.canSetKind( snes ) ) << "a known folder would ignore the mapping";
   EXPECT_EQ( library.kindChoice( amiga ), 0 );

   const SystemInfo& info = systemInfo( skAM );
   const int choice = static_cast<int>( library.kindLabels().indexOf(
      QStringLiteral( "%1 (%2)" )
         .arg( QLatin1String( info.name ), QLatin1String( info.folder ) ) ) );
   ASSERT_GT( choice, 0 );

   library.setKind( snes, choice );
   EXPECT_FALSE( library.systems()
                    .at( snes )
                    .toMap()
                    .value( QStringLiteral( "name" ) )
                    .toString()
                    .contains( QLatin1String( info.name ) ) )
      << "the known folder is untouched";

   library.setKind( amiga, choice );
   EXPECT_EQ( library.kindChoice( amiga ), choice );
   EXPECT_TRUE( library.systems()
                   .at( amiga )
                   .toMap()
                   .value( QStringLiteral( "name" ) )
                   .toString()
                   .contains( QLatin1String( info.name ) ) );

   LibraryController again;
   ASSERT_TRUE( again.openRoot( fixture.dir.path() ) );
   EXPECT_EQ( again.kindChoice( systemIndex( again, QStringLiteral( "amiga500" ) ) ), choice )
      << "stored";

   library.setKind( amiga, 0 );
   EXPECT_EQ( library.kindChoice( amiga ), 0 );
   QSettings().remove( Cst_IniSystemMap );
}

QStringList itemTexts( const ActionsController& aActions )
{
   QStringList texts;
   for ( const QVariant& row : aActions.items() )
      texts << row.toMap().value( QStringLiteral( "text" ) ).toString();
   return texts;
}

TEST( ActionsController, AddsTheChosenMissingRomsAndResetsTheGamesList )
{
   MobileFixture fixture;
   writeFile( fixture.path( "snes/Streets.zip" ), "rom" );
   writeFile( fixture.path( "snes/sub/Zelda.sfc" ), "rom" );
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );
   ASSERT_EQ( model->rowCount(), 3 );

   ActionsController actions( &fixture.library, &fixture.games );
   int finished = 0;
   QObject::connect( &actions, &ActionsController::finished,
                     [&]( bool aOk ) { finished += aOk ? 1 : 100; } );
   ASSERT_TRUE( actions.find( ActionsController::AddRoms ) );
   EXPECT_EQ( itemTexts( actions ), QStringList( { QStringLiteral( "Streets.zip" ),
                                                   QStringLiteral( "sub/Zelda.sfc" ) } ) );

   actions.apply( { 1, 99 } );
   EXPECT_EQ( finished, 1 ) << actions.error().toStdString();
   EXPECT_EQ( actions.report(), QStringLiteral( "1 game(s) added." ) );
   EXPECT_EQ( model->rowCount(), 4 );
   EXPECT_TRUE( fixture.library.isLoaded() );

   ASSERT_TRUE( actions.find( ActionsController::AddRoms ) );
   EXPECT_EQ( itemTexts( actions ), QStringList( QStringLiteral( "Streets.zip" ) ) );
}

TEST( ActionsController, FailsWithoutALoadedSystem )
{
   LibraryController library;
   ActionsController actions( &library );
   bool ok = true;
   QObject::connect( &actions, &ActionsController::finished, [&]( bool aOk ) { ok = aOk; } );

   EXPECT_FALSE( actions.find( ActionsController::AddRoms ) );
   EXPECT_FALSE( actions.error().isEmpty() );
   actions.apply( { 0 } );
   EXPECT_FALSE( ok );
}

TEST( ActionsController, RejectsAnUnknownAction )
{
   MobileFixture fixture;
   ActionsController actions( &fixture.library );

   EXPECT_FALSE( actions.find( 42 ) );
   EXPECT_FALSE( actions.error().isEmpty() );
}

TEST( ActionsController, DeletesTheOrphansFromTheGamelistOnly )
{
   MobileFixture fixture;
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.find( ActionsController::DeleteOrphans ) );
   ASSERT_EQ( actions.items().size(), 1 );
   EXPECT_TRUE( itemTexts( actions ).front().contains( QStringLiteral( "Vanished" ) ) );

   actions.apply( { 0 } );
   EXPECT_EQ( actions.report(), QStringLiteral( "1 game(s) removed from the gamelist." ) );
   EXPECT_EQ( model->rowCount(), 2 );
   EXPECT_EQ( reload( fixture ).count(), 2 );
   EXPECT_TRUE( QFileInfo::exists( fixture.path( "snes/Sonic.zip" ) ) );

   ASSERT_TRUE( actions.find( ActionsController::DeleteDuplicates ) );
   EXPECT_TRUE( actions.items().isEmpty() );
   EXPECT_FALSE( actions.emptyText().isEmpty() );
}

TEST( ActionsController, DeletesTheLaterEntryOfADuplicatedRom )
{
   MobileFixture fixture;
   writeFile( fixture.snes.gamelistPath,
              "<gameList><game><path>./Sonic.zip</path><name>A</name></game>"
              "<game><path>./Sonic.zip</path><name>B</name></game></gameList>" );
   ASSERT_TRUE( fixture.library.selectSystem( fixture.library.current() ) );
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.find( ActionsController::DeleteDuplicates ) );
   ASSERT_EQ( actions.items().size(), 1 );
   actions.apply( { 0 } );

   const Gamelist again = reload( fixture );
   ASSERT_EQ( again.count(), 1 );
   EXPECT_EQ( again.at( 0 ).name, QStringLiteral( "A" ) );
}

TEST( ActionsController, LinksTheMediaFoundByTheRomName )
{
   MobileFixture fixture;
   QImage image( 4, 4, QImage::Format_RGB32 );
   image.fill( Qt::red );
   ASSERT_TRUE( image.save( fixture.path( "snes/media/images/Vanished.png" ), "PNG" ) );
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.find( ActionsController::LinkMedia ) );
   const QStringList texts = itemTexts( actions );
   const auto vanished = std::find_if( texts.cbegin(), texts.cend(), []( const QString& aText ) {
      return aText.startsWith( QStringLiteral( "Vanished.zip: image" ) );
   } );
   ASSERT_NE( vanished, texts.cend() ) << texts.join( QLatin1Char( '|' ) ).toStdString();

   QVariantList all;
   for ( int i = 0; i < texts.size(); ++i )
      all << i;
   actions.apply( all );
   EXPECT_TRUE( actions.error().isEmpty() ) << actions.error().toStdString();
   EXPECT_FALSE( reload( fixture ).at( 2 ).imagePath.isEmpty() );
}

TEST( ActionsController, RenamesALinkedFileAfterItsRomAndOffersTheStrictChoiceOnlyWhenUseful )
{
   MobileFixture fixture;
   writeFile( fixture.snes.gamelistPath,
              "<gameList><game><path>./Vanished.zip</path><name>V</name>"
              "<image>./media/images/other.png</image></game></gameList>" );
   writeFile( fixture.path( "snes/media/images/other.png" ), "png" );
   ASSERT_TRUE( fixture.library.selectSystem( fixture.library.current() ) );
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.find( ActionsController::RenameMedia ) );
   ASSERT_EQ( actions.items().size(), 1 );
   EXPECT_FALSE( actions.choiceLabel().isEmpty() );

   actions.apply( { 0 } );
   EXPECT_TRUE( actions.error().isEmpty() ) << actions.error().toStdString();
   EXPECT_TRUE( QFileInfo::exists( fixture.path( "snes/media/images/Vanished.png" ) ) );
   EXPECT_FALSE( QFileInfo::exists( fixture.path( "snes/media/images/other.png" ) ) );
   EXPECT_EQ( reload( fixture ).at( 0 ).imagePath,
              QStringLiteral( "./media/images/Vanished.png" ) );

   ASSERT_TRUE( actions.find( ActionsController::RenameMedia ) );
   EXPECT_TRUE( actions.items().isEmpty() );
   EXPECT_TRUE( actions.choiceLabel().isEmpty() );
}

TEST( ActionsController, CleanBackupsListsTheOlderOnesAndDeletesOnlyTheTicked )
{
   MobileFixture fixture;
   for ( const char* stamp : { "20200101-000000", "20210101-000000", "20220101-000000" } )
      writeFile( fixture.path( "snes/gamelist.xml." ) + QLatin1String( stamp ) + ".bak", "x" );
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.find( ActionsController::CleanBackups, 1 ) );
   ASSERT_EQ( actions.items().size(), 2 ) << "the newest one is kept";
   EXPECT_TRUE( itemTexts( actions ).front().contains( QStringLiteral( "2021" ) ) )
      << "newest first";

   actions.apply( { 1 } );
   EXPECT_EQ( actions.report(), QStringLiteral( "1 backup(s) deleted." ) );
   EXPECT_FALSE( QFileInfo::exists( fixture.path( "snes/gamelist.xml.20200101-000000.bak" ) ) );
   EXPECT_TRUE( QFileInfo::exists( fixture.path( "snes/gamelist.xml.20210101-000000.bak" ) ) );
   EXPECT_TRUE( QFileInfo::exists( fixture.path( "snes/gamelist.xml.20220101-000000.bak" ) ) );

   ASSERT_TRUE( actions.find( ActionsController::CleanBackups, 5 ) );
   EXPECT_TRUE( actions.items().isEmpty() );
   EXPECT_FALSE( actions.emptyText().isEmpty() );
}

TEST( ActionsController, ExportsTheNamesTheListShowsToATextFileInTheSystemFolder )
{
   MobileFixture fixture;
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );
   fixture.games.setSearch( QStringLiteral( "Sonic" ) );
   ASSERT_GT( model->rowCount(), 0 );
   ASSERT_LT( model->rowCount(), 3 ) << "the search must narrow the list";
   ActionsController actions( &fixture.library, &fixture.games );

   ASSERT_TRUE( actions.exportList() ) << actions.error().toStdString();
   QFile file( fixture.path( "snes/snes.txt" ) );
   ASSERT_TRUE( file.open( QIODevice::ReadOnly ) );
   const QStringList lines =
      QString::fromUtf8( file.readAll() ).split( QLatin1Char( '\n' ), Qt::SkipEmptyParts );
   ASSERT_EQ( lines.size(), model->rowCount() );
   EXPECT_EQ( lines.front(), model->index( 0, 0 ).data().toString() );
   EXPECT_TRUE(
      actions.report().startsWith( QStringLiteral( "%1 game(s) exported" ).arg( lines.size() ) ) );

   ActionsController without( &fixture.library );
   EXPECT_FALSE( without.exportList() ) << "no games list, nothing to export";
}

TEST( ActionsController, LinkingAndRenamingDoNothingUnderEsde )
{
   Fixture fixture;
   writeFile( fixture.path( "ES-DE/settings/es_settings.xml" ),
              "<bool name=\"DebugMode\" value=\"false\" />\n" );
   writeFile( fixture.path( "ES-DE/gamelists/snes/gamelist.xml" ), Cst_Gamelist );
   writeFile( fixture.path( "ES-DE/ROMs/snes/Sonic.zip" ), "rom" );
   LibraryController library;
   ASSERT_TRUE( library.openRoot( fixture.path( "ES-DE" ) ) );
   ASSERT_TRUE( library.selectSystem( 0 ) );
   ASSERT_TRUE( library.gamelist()->conventionalMedia() );
   ActionsController actions( &library );

   EXPECT_FALSE( actions.find( ActionsController::LinkMedia ) );
   EXPECT_FALSE( actions.error().isEmpty() );
   EXPECT_FALSE( actions.find( ActionsController::RenameMedia ) );
   EXPECT_TRUE( actions.find( ActionsController::DeleteOrphans ) );
}

TEST( GamesController, LaunchBoxHasNoKidGameFilterOrField )
{
   Fixture fixture;
   writeFile( fixture.path( "LaunchBox/Data/Platforms/Nintendo Game Boy.xml" ),
              "<LaunchBox><Platform><Name>Nintendo Game Boy</Name></Platform><Game><Title>A</Title>"
              "<ApplicationPath>/x/a.gb</ApplicationPath><Favorite>true</Favorite></Game>"
              "</LaunchBox>" );
   LibraryController library;
   GamesController games( &library );
   GameEditController edit( &library, &games );
   ASSERT_TRUE( games.categoryNames().contains( QStringLiteral( "Kid Game" ) ) );
   games.setCategory( static_cast<int>( FilterCategory::KidGame ) );

   ASSERT_TRUE( library.openRoot( fixture.path( "LaunchBox" ) ) );
   ASSERT_TRUE( library.selectSystem( 0 ) );

   EXPECT_FALSE( games.categoryNames().contains( QStringLiteral( "Kid Game" ) ) );
   EXPECT_EQ( games.category(), static_cast<int>( FilterCategory::All ) );
   EXPECT_FALSE( edit.hasKidGame() );

   games.setCategoryRow( static_cast<int>( games.categoryNames().indexOf( "Favorite" ) ) );
   EXPECT_EQ( games.category(), static_cast<int>( FilterCategory::Favorite ) )
      << "the rows after the missing one still mean their own category";

   ActionsController actions( &library );
   EXPECT_FALSE( actions.find( ActionsController::RenameMedia ) );
   EXPECT_TRUE( actions.error().contains( QStringLiteral( "title" ) ) );
}

TEST( GamesController, FiltersAndCountsLikeTheDesktopList )
{
   MobileFixture fixture;
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );

   EXPECT_EQ( model->rowCount(), 3 );
   EXPECT_EQ( fixture.games.countText(), QStringLiteral( "3 game(s) found." ) );

   fixture.games.setSearch( QStringLiteral( "vanish" ) );
   EXPECT_EQ( model->rowCount(), 1 );

   fixture.games.setSearch( {} );
   fixture.games.setCategory( static_cast<int>( FilterCategory::Favorite ) );
   EXPECT_EQ( model->rowCount(), 1 );
   EXPECT_EQ( fixture.games.countText(), QStringLiteral( "1 / 3 game(s) found." ) );

   fixture.games.setCategory( 999 );
   EXPECT_EQ( fixture.games.category(), static_cast<int>( FilterCategory::Favorite ) );
}

TEST( GamesController, StepsToTheNeighbourInTheFilteredListAndStopsAtTheEnds )
{
   MobileFixture fixture;
   auto& games = fixture.games;
   EXPECT_FALSE( games.step( 1 ) ) << "nothing selected";

   games.select( 0 );
   EXPECT_EQ( games.currentRow(), 0 );
   EXPECT_FALSE( games.step( -1 ) );
   EXPECT_TRUE( games.step( 1 ) );
   EXPECT_EQ( games.currentRow(), 1 );
   EXPECT_EQ( games.current(), games.sourceRow( 1 ) );
   EXPECT_TRUE( games.step( 1 ) );
   EXPECT_FALSE( games.step( 1 ) );
   EXPECT_EQ( games.currentRow(), 2 );

   games.setSearch( QStringLiteral( "vanish" ) );
   EXPECT_EQ( games.currentRow(), 0 ) << "the row is in the filtered list";
   EXPECT_FALSE( games.step( 1 ) );
   games.setSearch( QStringLiteral( "sonic" ) );
   EXPECT_EQ( games.currentRow(), -1 ) << "filtered out";
   EXPECT_FALSE( games.step( 1 ) );
}

TEST( GamesController, SameAsFollowsTheSelectedGame )
{
   MobileFixture fixture;
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );

   fixture.games.select( 0 );
   EXPECT_GE( fixture.games.current(), 0 );
   fixture.games.setCategory( static_cast<int>( FilterCategory::SameName ) );
   EXPECT_EQ( model->rowCount(), 2 );

   fixture.games.select( 99 );
   EXPECT_EQ( fixture.games.current(), -1 );
}

TEST( GamesController, ANewSystemClearsSearchAndSelectionButKeepsTheCategory )
{
   MobileFixture fixture;
   auto* model = qobject_cast<QAbstractItemModel*>( fixture.games.model() );
   fixture.games.setSearch( QStringLiteral( "vanish" ) );
   fixture.games.setCategory( static_cast<int>( FilterCategory::MissingImage ) );
   fixture.games.select( 0 );

   ASSERT_TRUE( fixture.library.selectSystem(
      systemIndex( fixture.library, QStringLiteral( "megadrive" ) ) ) );
   EXPECT_EQ( fixture.games.search(), QString() );
   EXPECT_EQ( fixture.games.current(), -1 );
   EXPECT_EQ( fixture.games.category(), static_cast<int>( FilterCategory::MissingImage ) );

   writeFile( fixture.snes.gamelistPath, "<gameList><game>" );
   EXPECT_FALSE(
      fixture.library.selectSystem( systemIndex( fixture.library, QStringLiteral( "snes" ) ) ) );
   EXPECT_EQ( model->rowCount(), 0 );
}

QStringList names( const FileBrowserController& aBrowser )
{
   QStringList result;
   for ( const QVariant& entry : aBrowser.entries() )
      result.append( entry.toMap().value( QStringLiteral( "name" ) ).toString() );
   return result;
}

TEST( FileBrowserController, ListsTheVolumesThenFoldersAndGoesBackUp )
{
   QTemporaryDir storage;
   const QString internal = storage.filePath( QStringLiteral( "emulated/0" ) );
   ASSERT_TRUE( QDir().mkpath( internal + QStringLiteral( "/ROMs/snes" ) ) );
   ASSERT_TRUE( QDir().mkpath( internal + QStringLiteral( "/.hidden" ) ) );
   ASSERT_TRUE( QDir().mkpath( storage.filePath( QStringLiteral( "1107-2E5F/Games" ) ) ) );
   ASSERT_TRUE( QDir().mkpath( storage.filePath( QStringLiteral( "self" ) ) ) );

   FileBrowserController browser( storage.path() );
   EXPECT_TRUE( browser.atRoots() );
   EXPECT_EQ( names( browser ), QStringList( { QStringLiteral( "Internal storage" ),
                                               QStringLiteral( "1107-2E5F" ) } ) );

   browser.open( internal );
   EXPECT_FALSE( browser.atRoots() );
   EXPECT_EQ( names( browser ),
              QStringList( { QStringLiteral( ".hidden" ), QStringLiteral( "ROMs" ) } ) );

   browser.open( internal + QStringLiteral( "/ROMs" ) );
   EXPECT_EQ( names( browser ), QStringList( QStringLiteral( "snes" ) ) );
   browser.up();
   EXPECT_EQ( browser.path(), internal );
   browser.up();
   EXPECT_TRUE( browser.atRoots() );

   browser.open( storage.filePath( QStringLiteral( "nowhere" ) ) );
   EXPECT_TRUE( browser.atRoots() );
}

TEST( FileBrowserController, ListsAVolumeTheSystemReportsOnceEvenWhenStorageCannotBeListed )
{
   QTemporaryDir storage;
   QTemporaryDir card;
   ASSERT_TRUE( QDir().mkpath( storage.filePath( QStringLiteral( "emulated/0" ) ) ) );
   const QString listed = storage.filePath( QStringLiteral( "1107-2E5F" ) );
   ASSERT_TRUE( QDir().mkpath( listed ) );

   FileBrowserController browser( storage.path() );
   browser.setVolumeSource( [&] {
      return QStringList( { card.path(), listed, storage.filePath( QStringLiteral( "gone" ) ) } );
   } );
   EXPECT_EQ( names( browser ),
              QStringList( { QStringLiteral( "Internal storage" ), QStringLiteral( "1107-2E5F" ),
                             QFileInfo( card.path() ).fileName() } ) );
}

TEST( GameEditController, TracksTypedValuesAndSavesThem )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   fixture.games.select( 2 );  // "Vanished", the last row

   EXPECT_EQ( edit.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Vanished" ) );
   EXPECT_EQ( edit.values().value( QStringLiteral( "romPath" ) ).toString(),
              QStringLiteral( "./Vanished.zip" ) );
   EXPECT_FALSE( edit.isDirty() );

   edit.setField( QStringLiteral( "name" ), QStringLiteral( "Renamed" ) );
   edit.setField( QStringLiteral( "favorite" ), 1 );
   edit.setField( QStringLiteral( "nonsense" ), 1 );
   EXPECT_TRUE( edit.isDirty() );
   edit.revert();
   EXPECT_FALSE( edit.isDirty() );
   EXPECT_EQ( edit.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Vanished" ) );

   edit.setField( QStringLiteral( "name" ), QStringLiteral( "Renamed" ) );
   edit.setField( QStringLiteral( "favorite" ), 1 );
   ASSERT_TRUE( edit.save() );
   EXPECT_FALSE( edit.isDirty() );

   const Gamelist again = reload( fixture );
   EXPECT_EQ( again.at( 2 ).name, QStringLiteral( "Renamed" ) );
   EXPECT_EQ( again.at( 2 ).favorite, 1 );
   fixture.games.setSearch( QStringLiteral( "renamed" ) );
   EXPECT_EQ( qobject_cast<QAbstractItemModel*>( fixture.games.model() )->rowCount(), 1 );
}

TEST( GameEditController, KeepsTheTypedValuesWhenTheSaveFails )
{
   MobileFixture fixture;
   fixture.games.select( 2 );
   breakSave( fixture, *fixture.library.gamelist() );

   fixture.edit.setField( QStringLiteral( "name" ), QStringLiteral( "Renamed" ) );
   EXPECT_FALSE( fixture.edit.save() );
   EXPECT_FALSE( fixture.edit.error().isEmpty() );
   EXPECT_TRUE( fixture.edit.isDirty() );
   EXPECT_EQ( fixture.edit.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Renamed" ) );
}

TEST( FileBrowserController, ListsFilesWithTheChosenSuffixesAfterTheFolders )
{
   QTemporaryDir storage;
   const QString internal = storage.filePath( QStringLiteral( "emulated/0" ) );
   ASSERT_TRUE( QDir().mkpath( internal + QStringLiteral( "/Pics" ) ) );
   writeFile( internal + QStringLiteral( "/b.PNG" ), "x" );
   writeFile( internal + QStringLiteral( "/a.jpg" ), "x" );
   writeFile( internal + QStringLiteral( "/notes.txt" ), "x" );

   FileBrowserController browser( storage.path() );
   browser.open( internal );
   EXPECT_EQ( names( browser ), QStringList( QStringLiteral( "Pics" ) ) );

   browser.setSuffixes( { QStringLiteral( "png" ), QStringLiteral( "jpg" ) } );
   EXPECT_EQ( browser.path(), internal );
   EXPECT_EQ( names( browser ), QStringList( { QStringLiteral( "Pics" ), QStringLiteral( "a.jpg" ),
                                               QStringLiteral( "b.PNG" ) } ) );
   EXPECT_FALSE( browser.entries().at( 1 ).toMap().value( QStringLiteral( "isDir" ) ).toBool() );
}

TEST( GameEditController, ChangesMediaWithoutLosingTypedValues )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   fixture.games.select( 2 );  // Vanished: no media yet
   ASSERT_TRUE( edit.imageSource().isEmpty() );
   ASSERT_FALSE( edit.hasVideo() );
   EXPECT_TRUE( edit.videoSource().isEmpty() );

   const QString picture = fixture.dir.filePath( QStringLiteral( "new.png" ) );
   QImage image( 4, 4, QImage::Format_RGB32 );
   image.fill( Qt::blue );
   ASSERT_TRUE( image.save( picture ) );
   const QString video = fixture.dir.filePath( QStringLiteral( "new.mp4" ) );
   writeFile( video, "mp4" );

   edit.setField( QStringLiteral( "genre" ), QStringLiteral( "Racing" ) );
   ASSERT_TRUE( edit.changeImage( picture ) ) << edit.error().toStdString();
   ASSERT_TRUE( edit.changeVideo( video ) ) << edit.error().toStdString();
   EXPECT_TRUE( edit.isBusy() );
   EXPECT_FALSE( edit.changeVideo( video ) ) << "one copy at a time";
   const auto waitForCopy = [&edit] {
      QEventLoop loop;
      QTimer::singleShot( 10000, &loop, &QEventLoop::quit );
      QObject::connect( &edit, &GameEditController::busyChanged, &loop, [&] {
         if ( !edit.isBusy() )
            loop.quit();
      } );
      if ( edit.isBusy() )
         loop.exec();
   };
   waitForCopy();
   ASSERT_FALSE( edit.isBusy() );
   EXPECT_TRUE( edit.error().isEmpty() ) << edit.error().toStdString();
   EXPECT_FALSE( edit.imageSource().isEmpty() );
   EXPECT_TRUE( edit.hasVideo() );
   EXPECT_EQ( edit.videoSource().toLocalFile().section( '/', -1 ),
              QStringLiteral( "Vanished.mp4" ) );
   EXPECT_TRUE( edit.isDirty() );

   const Gamelist again = reload( fixture );
   EXPECT_FALSE( again.at( 2 ).missingImage );
   EXPECT_FALSE( again.at( 2 ).missingVideo );

   const QString before = edit.imageSource();
   ASSERT_TRUE( edit.changeImage( picture ) );
   EXPECT_NE( edit.imageSource(), before ) << "same path must still reload in the Image";

   EXPECT_FALSE( edit.changeImage( fixture.dir.filePath( QStringLiteral( "missing.png" ) ) ) );
   EXPECT_FALSE( edit.error().isEmpty() );

   ASSERT_TRUE( edit.changeVideo( fixture.dir.filePath( QStringLiteral( "missing.mp4" ) ) ) );
   waitForCopy();
   EXPECT_FALSE( edit.isBusy() );
   EXPECT_FALSE( edit.error().isEmpty() ) << "a failed copy reports through error()";
}

TEST( GameEditController, ShowsTheDetailsAndHashesTheRomOffTheUiThread )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;

   fixture.games.select( 2 );  // Vanished.zip is not on disk
   EXPECT_TRUE( edit.info()
                   .value( QStringLiteral( "rom" ) )
                   .toString()
                   .endsWith( QStringLiteral( " (missing)" ) ) );
   edit.computeHashes();
   EXPECT_FALSE( edit.isHashing() ) << "nothing to hash";

   fixture.games.select( 0 );
   EXPECT_TRUE( edit.info()
                   .value( QStringLiteral( "gamelist" ) )
                   .toString()
                   .endsWith( QStringLiteral( "gamelist.xml" ) ) );
   ASSERT_TRUE( edit.info().value( QStringLiteral( "md5" ) ).toString().isEmpty() );

   QEventLoop loop;
   QTimer::singleShot( 10000, &loop, &QEventLoop::quit );
   QObject::connect( &edit, &GameEditController::infoChanged, &loop, [&] {
      if ( !edit.isHashing() )
         loop.quit();
   } );
   edit.computeHashes();
   EXPECT_TRUE( edit.isHashing() );
   loop.exec();

   ASSERT_FALSE( edit.isHashing() );
   const QString md5 = QString::fromLatin1(
      QCryptographicHash::hash( "rom", QCryptographicHash::Md5 ).toHex().toUpper() );
   EXPECT_EQ( edit.info().value( QStringLiteral( "md5" ) ).toString(), md5 );
   EXPECT_FALSE( edit.info().value( QStringLiteral( "crc32" ) ).toString().isEmpty() );
   EXPECT_FALSE( edit.info().value( QStringLiteral( "sha1" ) ).toString().isEmpty() );
}

TEST( GameEditController, AHashFinishingAfterTheListChangedLandsOnlyOnItsOwnRom )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   const auto waitForHash = [&] {
      QEventLoop loop;
      QTimer::singleShot( 10000, &loop, &QEventLoop::quit );
      QObject::connect( &edit, &GameEditController::infoChanged, &loop, [&] {
         if ( !edit.isHashing() )
            loop.quit();
      } );
      loop.exec();
      ASSERT_FALSE( edit.isHashing() );
   };

   fixture.games.select( 0 );
   edit.computeHashes();
   ASSERT_TRUE( edit.isHashing() );
   ASSERT_TRUE(
      fixture.library.selectSystem( systemIndex( fixture.library, QStringLiteral( "snes" ) ) ) );
   waitForHash();
   const Gamelist* reloaded = fixture.library.gamelist();
   ASSERT_TRUE( reloaded );
   EXPECT_EQ( reloaded->at( 0 ).crc32, fileHashes( reloaded->at( 0 ).physicalRomPath )->crc32 )
      << "a reload keeps the same ROM at the index";

   fixture.games.select( 1 );
   edit.computeHashes();
   ASSERT_TRUE( edit.isHashing() );
   Gamelist* list = fixture.library.gamelist();
   ASSERT_TRUE( list->removeGame( 0, false ) );
   waitForHash();
   EXPECT_TRUE( list->at( 0 ).crc32.isEmpty() ) << "the hashed game moved; its result is dropped";
   EXPECT_TRUE( list->at( 1 ).crc32.isEmpty() ) << "the game now at the index has another ROM";
}

TEST( GameEditController, OpensTheVideoThroughTheInjectedOpener )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   QString opened;
   bool answer = true;
   edit.setOpener( [&]( const QString& aPath ) {
      opened = aPath;
      return answer;
   } );

   fixture.games.select( 2 );  // Vanished: no video
   EXPECT_FALSE( edit.openVideoExternally() );
   EXPECT_TRUE( opened.isEmpty() );

   fixture.games.select( 0 );
   EXPECT_TRUE( edit.openVideoExternally() );
   EXPECT_EQ( opened, edit.videoSource().toLocalFile() );
   answer = false;
   EXPECT_FALSE( edit.openVideoExternally() );
}

TEST( GameEditController, RemovesMediaWithoutLosingTypedValues )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   fixture.games.select( 0 );  // the first Sonic, which has a picture and a video
   ASSERT_FALSE( edit.imageSource().isEmpty() );
   ASSERT_TRUE( edit.hasVideo() );

   edit.setField( QStringLiteral( "genre" ), QStringLiteral( "Racing" ) );
   EXPECT_TRUE( edit.removeImage() );
   EXPECT_TRUE( edit.removeVideo() );
   EXPECT_TRUE( edit.imageSource().isEmpty() );
   EXPECT_FALSE( edit.hasVideo() );
   EXPECT_TRUE( edit.isDirty() );

   fixture.library.selectSystem( fixture.library.current() );
   EXPECT_TRUE( edit.values().isEmpty() );
}

TEST( GameEditController, DeletesTheGameAndSelectsItsNeighbour )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   auto& games = fixture.games;
   const int before = fixture.library.gamelist()->count();
   games.select( 0 );

   ASSERT_TRUE( edit.deleteGame( false ) );
   EXPECT_EQ( fixture.library.gamelist()->count(), before - 1 );
   EXPECT_EQ( games.currentRow(), 0 ) << "the next game moved up into the removed row";
   EXPECT_FALSE( edit.values().isEmpty() );
}

TEST( GameEditController, DeletesTheFilesOnAWorkerAndReportsWhenDone )
{
   MobileFixture fixture;
   auto& edit = fixture.edit;
   const int before = fixture.library.gamelist()->count();
   fixture.games.select( 0 );

   QEventLoop loop;
   int deleted = 0;
   QObject::connect( &edit, &GameEditController::gameDeleted, &loop, [&] {
      ++deleted;
      loop.quit();
   } );
   QTimer::singleShot( 10000, &loop, &QEventLoop::quit );

   ASSERT_TRUE( edit.deleteGame( true ) ) << edit.error().toStdString();
   EXPECT_EQ( fixture.library.gamelist()->count(), before - 1 ) << "the entry goes at once";
   EXPECT_TRUE( edit.isBusy() );
   EXPECT_FALSE( edit.deleteGame( true ) ) << "one file job at a time";
   if ( deleted == 0 )
      loop.exec();

   EXPECT_EQ( deleted, 1 );
   EXPECT_FALSE( edit.isBusy() );
   EXPECT_TRUE( edit.error().isEmpty() ) << edit.error().toStdString();
   EXPECT_FALSE( QFileInfo::exists( fixture.path( "snes/Sonic.zip" ) ) );
}

TEST( SettingsController, WritesEveryChangeToQSettingsAndNormalisesThem )
{
   SettingsController settings;
   int changes = 0;
   QObject::connect( &settings, &SettingsController::valuesChanged, [&] { ++changes; } );

   settings.setValue( QStringLiteral( "ssUser" ), QStringLiteral( "mike" ) );
   settings.setValue( QStringLiteral( "proxyUse" ), true );
   settings.setValue( QStringLiteral( "godMode" ), true );
   settings.setValue( QStringLiteral( "proxyPort" ), QStringLiteral( "99999" ) );
   settings.setValue( QStringLiteral( "language" ), 99 );
   settings.setValue( QStringLiteral( "nonsense" ), 1 );
   EXPECT_EQ( changes, 5 );

   const QVariantMap values = settings.values();
   EXPECT_TRUE( values.value( QStringLiteral( "godMode" ) ).toBool() );
   EXPECT_EQ( values.value( QStringLiteral( "ssUser" ) ).toString(), QStringLiteral( "mike" ) );
   EXPECT_TRUE( values.value( QStringLiteral( "proxyUse" ) ).toBool() );
   EXPECT_EQ( values.value( QStringLiteral( "proxyPort" ) ).toString(), QStringLiteral( "65535" ) );
   EXPECT_EQ( values.value( QStringLiteral( "language" ) ).toInt(),
              static_cast<int>( Cst_IniLanguageDefault ) )
      << "an out-of-range language falls back to the default";

   QSettings stored;
   stored.beginGroup( Cst_IniOptions );
   EXPECT_EQ( stored.value( Cst_IniSSUser ).toString(), QStringLiteral( "mike" ) );

   settings.setValue( QStringLiteral( "ssUser" ), QString() );
   settings.setValue( QStringLiteral( "proxyUse" ), false );
   settings.setValue( QStringLiteral( "godMode" ), false );
   settings.setValue( QStringLiteral( "proxyPort" ), QString() );
   EXPECT_EQ( settings.values().value( QStringLiteral( "proxyPort" ) ).toString(), QString() );
}

ScrapedInfo sampleInfo()
{
   ScrapedInfo info;
   info.name = QStringLiteral( "Sonic the Hedgehog 2" );
   info.genre = QStringLiteral( "Platform" );
   info.publisher = QStringLiteral( "Sega" );
   return info;
}

QImage redSquare()
{
   QImage image( 4, 4, QImage::Format_RGB32 );
   image.fill( Qt::red );
   return image;
}

TEST( ScrapeController, KeepsAHugePictureAtMostAsLargeAsTheCap )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   emit scrape.scraper().mediaReady( 0, QImage( 4096, 1024, QImage::Format_RGB32 ) );
   emit scrape.scraper().mediaReady( 1, redSquare() );

   EXPECT_EQ( scrape.picture( 0 ).size(), QSize( 2048, 512 ) ) << "scaled, aspect kept";
   EXPECT_EQ( scrape.picture( 1 ).size(), QSize( 4, 4 ) ) << "a small one is left as it is";
}

// The write is deferred one event-loop turn; the signal count says whether it succeeded.
int saveAndCount( ScrapeController& aScrape )
{
   int saved = 0;
   QObject::connect( &aScrape, &ScrapeController::saved, [&] { ++saved; } );
   aScrape.save();
   QCoreApplication::processEvents();
   return saved;
}

TEST( ScrapeController, OnlyAGameWithItsRomCanBeScraped )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   EXPECT_FALSE( scrape.canScrape() );

   fixture.games.select( 0 );
   EXPECT_TRUE( scrape.canScrape() );

   fixture.games.select( 2 );  // Vanished.zip: nothing to hash
   EXPECT_FALSE( scrape.canScrape() );
   scrape.scrape();
   EXPECT_FALSE( scrape.isBusy() );
}

TEST( ScrapeController, ASuccessfulReplyFillsTheFieldsAndArmsSaveWhenTheMediaIsDone )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );

   // No pictures: the empty batch ends at once, inside the gameInfoReady handler.
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   EXPECT_EQ( scrape.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Sonic the Hedgehog 2" ) );
   EXPECT_TRUE( scrape.hasResult() );
   EXPECT_TRUE( scrape.canSave() );

   scrape.setSaveInfos( false );
   EXPECT_FALSE( scrape.canSave() );

   scrape.setSavePicture( true );
   EXPECT_FALSE( scrape.savePicture() ) << "no picture is selected yet";
   scrape.setSaveVideo( true );
   EXPECT_FALSE( scrape.saveVideo() ) << "the reply offered no video";

   emit scrape.scraper().mediaReady( 0, redSquare() );
   EXPECT_EQ( scrape.pictureCount(), 1 );
   EXPECT_EQ( scrape.selectedPicture(), -1 );
   scrape.selectPicture( 5 );
   EXPECT_EQ( scrape.selectedPicture(), -1 );
   scrape.selectPicture( 0 );
   EXPECT_TRUE( scrape.savePicture() );
   EXPECT_TRUE( scrape.canSave() );
}

TEST( ScrapeController, SaveWritesTheEditedFieldsAndTheSelectedPicture )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   emit scrape.scraper().mediaReady( 0, redSquare() );
   scrape.selectPicture( 0 );
   scrape.setField( QStringLiteral( "genre" ), QStringLiteral( "Racing" ) );

   EXPECT_EQ( saveAndCount( scrape ), 1 );
   EXPECT_FALSE( scrape.isBusy() );
   EXPECT_TRUE( scrape.error().isEmpty() );

   const Gamelist again = reload( fixture );
   EXPECT_EQ( again.at( 0 ).name, QStringLiteral( "Sonic the Hedgehog 2" ) );
   EXPECT_EQ( again.at( 0 ).genre, QStringLiteral( "Racing" ) );
   EXPECT_EQ( QImage( again.at( 0 ).physicalImagePath ).size(), QSize( 4, 4 ) );
}

TEST( ScrapeController, UntickedPartsAreLeftAlone )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   emit scrape.scraper().mediaReady( 0, redSquare() );
   scrape.setSaveInfos( false );
   scrape.selectPicture( 0 );
   scrape.setSavePicture( false );
   EXPECT_FALSE( scrape.canSave() );

   EXPECT_EQ( saveAndCount( scrape ), 0 );
   EXPECT_EQ( reload( fixture ).at( 0 ).name, QStringLiteral( "Sonic The Hedgehog" ) );
}

TEST( ScrapeController, AFailedSaveKeepsTheResultAndReportsTheError )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   breakSave( fixture, *fixture.library.gamelist() );

   EXPECT_EQ( saveAndCount( scrape ), 0 );
   EXPECT_FALSE( scrape.error().isEmpty() );
   EXPECT_TRUE( scrape.hasResult() );
   EXPECT_FALSE( scrape.isBusy() );
   EXPECT_EQ( fixture.library.gamelist()->at( 0 ).name, QStringLiteral( "Sonic The Hedgehog" ) );
}

TEST( ScrapeController, AFailureReportsItsMessageAndAnotherGameStartsClean )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   emit scrape.scraper().gameInfoFailed( QStringLiteral( "Server busy" ) );
   EXPECT_EQ( scrape.error(), QStringLiteral( "Server busy" ) );
   EXPECT_FALSE( scrape.isBusy() );

   const int before = scrape.generation();
   fixture.games.select( 1 );
   EXPECT_FALSE( scrape.hasResult() );
   EXPECT_TRUE( scrape.error().isEmpty() );
   EXPECT_EQ( scrape.pictureCount(), 0 );
   EXPECT_NE( scrape.generation(), before );
}

TEST( ScrapeController, GameNotFoundGoesToANameSearch )
{
   if ( devCredentialsConfigured() )
      GTEST_SKIP() << "would query the real server";

   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );

   // Without credentials the search fails on the spot, which shows the search was attempted.
   emit scrape.scraper().gameInfoFailed( QString( Cst_GameNotFound ) );
   EXPECT_NE( scrape.error(), QString( Cst_GameNotFound ) );
   EXPECT_EQ( scrape.searchText(), QStringLiteral( "Sonic The Hedgehog" ) );
   EXPECT_FALSE( scrape.isPicking() );
}

TEST( ScrapeController, ASearchReplyNobodyAskedForIsIgnored )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );

   emit scrape.scraper().searchReady( { ScrapeCandidate{ QStringLiteral( "Sonic" ), {}, {} } } );
   EXPECT_FALSE( scrape.isPicking() );
   EXPECT_TRUE( scrape.candidates().isEmpty() );
}

TEST( ScrapeController, AManualCrcSkipsTheHashingAndAsksAtOnce )
{
   if ( devCredentialsConfigured() )
      GTEST_SKIP() << "would query the real server";

   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   fixture.games.select( 0 );
   scrape.setManualCrc( QStringLiteral( " DEADBEEF " ) );
   EXPECT_EQ( scrape.manualCrc(), QStringLiteral( "DEADBEEF" ) );

   scrape.scrape();
   EXPECT_FALSE( scrape.isBusy() ) << "the missing credentials fail the request immediately";
   EXPECT_FALSE( scrape.error().isEmpty() );
}

TEST( ScrapeController, MediaChoicesFeedTheRequestByKey )
{
   MobileFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games );
   EXPECT_TRUE( scrape.media().value( QStringLiteral( "video" ) ).toBool() );

   scrape.setMedia( QStringLiteral( "wheel" ), false );
   scrape.setMedia( QStringLiteral( "nonsense" ), true );
   EXPECT_FALSE( scrape.media().value( QStringLiteral( "wheel" ) ).toBool() );
   EXPECT_FALSE( scrape.media().contains( QStringLiteral( "nonsense" ) ) );
}

const QByteArray Cst_LbMetadata = R"xml(<LaunchBox>
  <Game>
    <DatabaseID>1</DatabaseID>
    <Name>Sonic the Hedgehog</Name>
    <Platform>Super Nintendo Entertainment System</Platform>
    <ReleaseDate>1991-06-23</ReleaseDate>
    <Developer>Sega</Developer>
    <Overview>Fast.</Overview>
  </Game>
  <Game>
    <DatabaseID>2</DatabaseID>
    <Name>Sonic Spinball</Name>
    <Platform>Super Nintendo Entertainment System</Platform>
  </Game>
</LaunchBox>
)xml";

void waitFor( const std::function<bool()>& aDone )
{
   QEventLoop loop;
   QTimer poll;
   QObject::connect( &poll, &QTimer::timeout, [&] {
      if ( aDone() )
         loop.quit();
   } );
   poll.start( 20 );
   QTimer::singleShot( 10000, &loop, &QEventLoop::quit );
   if ( !aDone() )
      loop.exec();
}

// The source is stored in QSettings, which every other scrape test would read.
struct LaunchBoxFixture : MobileFixture
{
   QTemporaryDir dump;

   LaunchBoxFixture() { forgetSource(); }
   ~LaunchBoxFixture() { forgetSource(); }

   static void forgetSource()
   {
      QSettings settings;
      settings.beginGroup( Cst_IniOptions );
      settings.remove( QString( Cst_IniScrapeSource ) );
   }

   void cacheDump( const QByteArray& aMetadata = Cst_LbMetadata )
   {
      writeFile( dump.filePath( QStringLiteral( "Metadata.xml" ) ), aMetadata );
      writeFile( dump.filePath( QStringLiteral( "Files.xml" ) ), "<LaunchBox/>" );
      writeFile( dump.filePath( QStringLiteral( "Mame.xml" ) ), "<LaunchBox/>" );
   }
};

TEST( ScrapeController, LaunchBoxFillsTheFieldsFromTheLocalDump )
{
   LaunchBoxFixture fixture;
   fixture.cacheDump();
   ScrapeController scrape( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   scrape.setSource( ScrapeController::LaunchBox );
   fixture.games.select( 0 );

   scrape.scrape();
   EXPECT_TRUE( scrape.isBusy() ) << "the index is built on a worker";
   waitFor( [&] { return !scrape.isBusy(); } );

   EXPECT_TRUE( scrape.error().isEmpty() ) << scrape.error().toStdString();
   EXPECT_TRUE( scrape.hasResult() );
   EXPECT_EQ( scrape.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Sonic the Hedgehog" ) );
   EXPECT_EQ( scrape.values().value( QStringLiteral( "developer" ) ).toString(),
              QStringLiteral( "Sega" ) );
   EXPECT_FALSE( scrape.hasVideo() );
}

TEST( ScrapeController, LaunchBoxStoresItsDatabaseIdOnlyInALaunchBoxLibrary )
{
   LaunchBoxFixture fixture;
   fixture.cacheDump();
   const QString xml =
      fixture.path( "LaunchBox/Data/Platforms/Super Nintendo Entertainment System.xml" );
   const QString rom = fixture.path( "snes/Sonic.zip" );
   writeFile( xml,
              "<LaunchBox><Platform><Name>Super Nintendo Entertainment System</Name></Platform>"
              "<Game><Title>Sonic the Hedgehog</Title><ApplicationPath>" +
                 rom.toUtf8() + "</ApplicationPath></Game></LaunchBox>" );
   ScrapeController scrape( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   scrape.setSource( ScrapeController::LaunchBox );

   const auto scrapeAndSave = [&] {
      fixture.games.select( 0 );
      scrape.scrape();
      waitFor( [&] { return !scrape.isBusy(); } );
      ASSERT_TRUE( scrape.hasResult() ) << scrape.error().toStdString();
      scrape.save();
      waitFor( [&] { return !scrape.isBusy(); } );
      ASSERT_TRUE( scrape.error().isEmpty() ) << scrape.error().toStdString();
   };
   scrapeAndSave();
   EXPECT_TRUE( fixture.library.gamelist()->at( 0 ).databaseId.isEmpty() );

   ASSERT_TRUE( fixture.library.openRoot( fixture.path( "LaunchBox" ) ) );
   ASSERT_TRUE( fixture.library.selectSystem( 0 ) );
   scrapeAndSave();
   EXPECT_EQ( fixture.library.gamelist()->at( 0 ).databaseId, QStringLiteral( "1" ) );
}

TEST( ActionsController, LinksLaunchBoxGamesToTheDatabaseOnAWorker )
{
   MobileFixture fixture;
   ActionsController actions( &fixture.library, &fixture.games );
   EXPECT_FALSE( actions.find( ActionsController::LinkDatabase ) )
      << "a gamelist.xml has no field for the link";
   EXPECT_FALSE( actions.error().isEmpty() );

   const QString name = QStringLiteral( "/Super Nintendo Entertainment System.xml" );
   writeFile( fixture.path( "LaunchBox/Metadata" ) + name, Cst_LbMetadata );
   writeFile( fixture.path( "LaunchBox/Data/Platforms" ) + name,
              "<LaunchBox><Platform><Name>Super Nintendo Entertainment System</Name></Platform>"
              "<Game><Title>Sonic the Hedgehog</Title><ApplicationPath>/r/a.zip</ApplicationPath>"
              "</Game><Game><Title>Sonic Spinbal</Title><ApplicationPath>/r/b.zip"
              "</ApplicationPath></Game></LaunchBox>" );
   ASSERT_TRUE( fixture.library.openRoot( fixture.path( "LaunchBox" ) ) );
   ASSERT_TRUE( fixture.library.selectSystem( 0 ) );

   int finished = 0;
   QObject::connect( &actions, &ActionsController::finished,
                     [&]( bool aOk ) { finished += aOk ? 1 : 100; } );
   ASSERT_TRUE( actions.find( ActionsController::LinkDatabase ) ) << actions.error().toStdString();
   EXPECT_TRUE( actions.isBusy() );
   waitFor( [&] { return !actions.isBusy(); } );

   ASSERT_EQ( actions.items().size(), 2 ) << actions.error().toStdString();
   const auto ticked = [&]( int aRow ) {
      return actions.items().at( aRow ).toMap().value( QStringLiteral( "ticked" ) ).toBool();
   };
   EXPECT_TRUE( ticked( 0 ) );
   EXPECT_FALSE( ticked( 1 ) ) << "a similar title needs the user's tick";
   EXPECT_EQ( finished, 0 ) << "the page would close before the review";

   actions.apply( { 0 } );
   EXPECT_EQ( finished, 1 ) << actions.error().toStdString();
   EXPECT_EQ( fixture.library.gamelist()->at( 0 ).databaseId, QStringLiteral( "1" ) );
   EXPECT_TRUE( fixture.library.gamelist()->at( 1 ).databaseId.isEmpty() );
}

TEST( ScrapeController, LaunchBoxNeedsTheDumpAndAPlatform )
{
   LaunchBoxFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   scrape.setSource( ScrapeController::LaunchBox );
   fixture.games.select( 0 );
   EXPECT_FALSE( scrape.launchBoxReady() );

   scrape.scrape();
   EXPECT_FALSE( scrape.isBusy() );
   EXPECT_NE( scrape.error().indexOf( QStringLiteral( "not downloaded" ) ), -1 );

   fixture.cacheDump();
   EXPECT_TRUE( scrape.launchBoxReady() );
}

TEST( ScrapeController, LaunchBoxOffersSimilarNamesWhenNoneMatchesExactly )
{
   LaunchBoxFixture fixture;
   fixture.cacheDump( R"xml(<LaunchBox><Game><DatabaseID>2</DatabaseID><Name>Sonic Spinball</Name>
<Platform>Super Nintendo Entertainment System</Platform></Game></LaunchBox>)xml" );
   ScrapeController scrape( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   scrape.setSource( ScrapeController::LaunchBox );
   fixture.games.select( 0 );

   scrape.scrape();
   waitFor( [&] { return scrape.isPicking() || !scrape.isBusy(); } );
   ASSERT_TRUE( scrape.isPicking() ) << scrape.error().toStdString();
   EXPECT_EQ( scrape.searchText(), QStringLiteral( "Sonic The Hedgehog" ) );

   scrape.searchCandidates( QStringLiteral( "Sonic Spin" ) );
   ASSERT_FALSE( scrape.candidates().isEmpty() );
   EXPECT_EQ( scrape.candidates().first(), QStringLiteral( "Sonic Spinball" ) );

   scrape.pickCandidate( 0 );
   EXPECT_FALSE( scrape.isPicking() );
   waitFor( [&] { return !scrape.isBusy(); } );
   EXPECT_TRUE( scrape.hasResult() );
   EXPECT_EQ( scrape.values().value( QStringLiteral( "name" ) ).toString(),
              QStringLiteral( "Sonic Spinball" ) );
}

TEST( ScrapeController, TheSourceIsRememberedAndChangingItDropsTheResult )
{
   LaunchBoxFixture fixture;
   ScrapeController scrape( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   EXPECT_EQ( scrape.source(), static_cast<int>( ScrapeController::ScreenScraper ) );

   fixture.games.select( 0 );
   emit scrape.scraper().gameInfoReady( sampleInfo() );
   ASSERT_TRUE( scrape.hasResult() );

   scrape.setSource( ScrapeController::LaunchBox );
   EXPECT_FALSE( scrape.hasResult() );

   ScrapeController again( &fixture.library, &fixture.games, nullptr, fixture.dump.path() );
   EXPECT_EQ( again.source(), static_cast<int>( ScrapeController::LaunchBox ) );
}

TEST( ActionsController, ShrinksOversizedPicturesOnAWorkerAndReports )
{
   MobileFixture fixture;
   QImage noise( 400, 400, QImage::Format_RGB32 );
   quint32 seed = 12345;
   for ( int y = 0; y < noise.height(); ++y )
      for ( int x = 0; x < noise.width(); ++x ) {
         seed = seed * 1664525u + 1013904223u;
         noise.setPixel( x, y, seed | 0xFF000000u );
      }
   const QString picture = fixture.path( "snes/media/images/sonic.PNG" );
   ASSERT_TRUE( noise.save( picture, "PNG" ) );
   const qint64 before = QFileInfo( picture ).size();
   ASSERT_GT( before, 100 * 1024 );

   ActionsController actions( &fixture.library, &fixture.games );
   bool finished = false;
   QObject::connect( &actions, &ActionsController::finished, [&]( bool ) { finished = true; } );
   ASSERT_TRUE( actions.find( ActionsController::ShrinkImages, 0.1 ) );
   ASSERT_EQ( actions.items().size(), 1 );

   actions.apply( { 0 } );
   EXPECT_TRUE( actions.isBusy() );
   waitFor( [&] { return finished; } );

   EXPECT_TRUE( finished );
   EXPECT_FALSE( actions.isBusy() );
   EXPECT_TRUE( actions.report().startsWith( QStringLiteral( "1 picture(s) shrunk" ) ) )
      << actions.report().toStdString();
   EXPECT_LT( QFileInfo( picture ).size(), 100 * 1024 );
}

int gKeepAwake = 0;
bool gAwakeNow = false;

void recordKeepAwake( bool aOn )
{
   ++gKeepAwake;
   gAwakeNow = aOn;
}

TEST( SyncController, APullBringsTheSharedLibraryIntoTheOpenRoot )
{
   Fixture master;
   LibraryController masterLibrary;
   ASSERT_TRUE( masterLibrary.openRoot( master.dir.path() ) );
   SyncController sharer( &masterLibrary );
   ASSERT_TRUE( sharer.startSharing() ) << sharer.error().toStdString();
   EXPECT_TRUE( sharer.isSharing() );
   EXPECT_EQ( sharer.shareCode().size(), 6 );
   EXPECT_FALSE( sharer.shareCode().contains( QRegularExpression( QStringLiteral( "\\D" ) ) ) )
      << "digits only";

   QTemporaryDir targetDir;
   ASSERT_TRUE(
      createGamelist( systemAt( targetDir.path(), QStringLiteral( "snes" ) ).gamelistPath ) );
   LibraryController targetLibrary;
   ASSERT_TRUE( targetLibrary.openRoot( targetDir.path() ) );
   SyncController puller( &targetLibrary );
   gKeepAwake = 0;
   puller.setKeepAwake( &recordKeepAwake );

   int planned = -1;
   int finished = -1;
   QObject::connect( &puller, &SyncController::planned, [&]( bool aOk ) { planned = aOk; } );
   QObject::connect( &puller, &SyncController::finished, [&]( bool aOk ) { finished = aOk; } );

   puller.pull( QStringLiteral( "127.0.0.1" ), sharer.sharePort(), sharer.shareCode() );
   EXPECT_TRUE( puller.isBusy() ) << "reading the other side runs on a worker";
   EXPECT_TRUE( gAwakeNow );
   waitFor( [&] { return planned >= 0; } );
   ASSERT_EQ( planned, 1 ) << puller.error().toStdString();
   EXPECT_FALSE( puller.isBusy() );
   EXPECT_FALSE( gAwakeNow );
   ASSERT_FALSE( puller.items().isEmpty() );
   QString details;
   for ( const QVariant& item : puller.items() )
      details += item.toMap().value( QStringLiteral( "details" ) ).toString();
   EXPECT_TRUE( details.contains( QStringLiteral( "New games" ) ) ) << details.toStdString();
   QVariantList rows;
   for ( int i = 0; i < puller.items().size(); ++i )
      rows << i;
   puller.apply( rows );
   EXPECT_TRUE( puller.isBusy() );
   waitFor( [&] { return finished >= 0; } );
   ASSERT_EQ( finished, 1 ) << puller.report().toStdString();
   EXPECT_NE( puller.report().indexOf( QStringLiteral( "snes: 2 added" ) ), -1 )
      << puller.report().toStdString();

   QFile rom( targetDir.filePath( QStringLiteral( "snes/Sonic.zip" ) ) );
   ASSERT_TRUE( rom.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( rom.readAll(), QByteArray( "rom" ) );
   EXPECT_TRUE(
      targetLibrary.selectSystem( systemIndex( targetLibrary, QStringLiteral( "snes" ) ) ) );

   sharer.stopSharing();
   EXPECT_FALSE( sharer.isSharing() );
}

TEST( SyncController, ReportsAWrongCodeAndMissingInput )
{
   Fixture master;
   LibraryController masterLibrary;
   ASSERT_TRUE( masterLibrary.openRoot( master.dir.path() ) );
   SyncController sharer( &masterLibrary );
   ASSERT_TRUE( sharer.startSharing() );

   LibraryController empty;
   SyncController noRoot( &empty );
   noRoot.pull( QStringLiteral( "127.0.0.1" ), sharer.sharePort(), sharer.shareCode() );
   EXPECT_NE( noRoot.error().indexOf( QStringLiteral( "Choose a folder" ) ), -1 );
   EXPECT_FALSE( noRoot.startSharing() );

   QTemporaryDir targetDir;
   ASSERT_TRUE(
      createGamelist( systemAt( targetDir.path(), QStringLiteral( "snes" ) ).gamelistPath ) );
   LibraryController targetLibrary;
   ASSERT_TRUE( targetLibrary.openRoot( targetDir.path() ) );
   SyncController puller( &targetLibrary );
   int planned = -1;
   QObject::connect( &puller, &SyncController::planned, [&]( bool aOk ) { planned = aOk; } );

   puller.pull( QStringLiteral( "127.0.0.1" ), sharer.sharePort(), QStringLiteral( "WRONGCOD" ) );
   waitFor( [&] { return planned >= 0; } );
   EXPECT_EQ( planned, 0 );
   EXPECT_NE( puller.error().indexOf( QStringLiteral( "pairing code" ) ), -1 )
      << puller.error().toStdString();
   EXPECT_TRUE( puller.items().isEmpty() );

   planned = -1;
   puller.pull( QString(), 0, QString() );
   EXPECT_EQ( planned, 0 );
   EXPECT_FALSE( puller.isBusy() );
}

}  // namespace
