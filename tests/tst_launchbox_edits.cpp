#include "GamelistFixture.h"
#include "LaunchBoxEdits.h"
#include "LaunchBoxLibrary.h"
#include "QtPrinters.h"

#include <gtest/gtest.h>

namespace {

const QByteArray Cst_Metadata = R"(<LaunchBox>
  <Game><DatabaseID>1</DatabaseID><Name>Sonic the Hedgehog</Name><Genres>Action; Platform</Genres><Platform>Nintendo Game Boy</Platform><ReleaseDate>1991-06-23</ReleaseDate></Game>
  <Game><DatabaseID>2</DatabaseID><Name>Tetris</Name><Platform>Nintendo Game Boy</Platform></Game>
  <Game><DatabaseID>3</DatabaseID><Name>Tetris</Name><Platform>Nintendo Game Boy</Platform></Game>
  <Game><DatabaseID>4</DatabaseID><Name>Super Mario Land</Name><Platform>Nintendo Game Boy</Platform></Game>
  <Game><DatabaseID>5</DatabaseID><Name>Kirby</Name><Platform>Nintendo Game Boy</Platform></Game>
</LaunchBox>)";

QByteArray game( const QByteArray& aTitle, const QByteArray& aMore = {} )
{
   return "<Game><ApplicationPath>/roms/gb/" + aTitle + ".gb</ApplicationPath><Title>" + aTitle +
          "</Title>" + aMore + "</Game>";
}

struct LaunchBoxEditsTest : testing::Test
{
   QTemporaryDir dir;
   QString metadata = dir.filePath( QStringLiteral( "Metadata/Nintendo Game Boy.xml" ) );
   Gamelist list;

   void SetUp() override
   {
      writeFile( metadata, Cst_Metadata );
      writeFile( dir.filePath( QStringLiteral( "Data/Platforms/Nintendo Game Boy.xml" ) ),
                 "<LaunchBox><Platform><Name>Nintendo Game Boy</Name></Platform>" +
                    game( "Kirby", "<DatabaseID>77</DatabaseID>" ) +
                    game( "Sonic the Hedgehog", "<Notes>My own text</Notes>" ) + game( "Tetris" ) +
                    game( "Super Mario Lend" ) + game( "Homebrew Quest" ) + "</LaunchBox>" );
      load();
   }

   void load()
   {
      const QVector<SystemEntry> systems = scanSystems( dir.path() );
      ASSERT_EQ( systems.size(), 1 );
      const Result<> loaded = list.load( systems.first() );
      ASSERT_TRUE( loaded ) << loaded.error().toStdString();
   }
};

}  // namespace

TEST_F( LaunchBoxEditsTest, OffersUnlinkedGamesAndTrustsOnlyAUniqueName )
{
   const Result<LaunchBoxSearch> search = launchBoxSearch( list, LaunchBoxTask::Link );
   ASSERT_TRUE( search ) << search.error().toStdString();
   const Result<LaunchBoxEdits> found = findLaunchBoxEdits( search.value() );
   ASSERT_TRUE( found ) << found.error().toStdString();

   const QVector<LaunchBoxEdit>& links = found.value().edits;
   ASSERT_EQ( links.size(), 3 ) << "the linked game and the unknown one are not offered";
   EXPECT_EQ( links.at( 0 ).index, 1 );
   EXPECT_EQ( links.at( 0 ).value, QStringLiteral( "1" ) );
   EXPECT_TRUE( links.at( 0 ).sure );
   EXPECT_TRUE( links.at( 0 ).text.endsWith( QStringLiteral( "Sonic the Hedgehog (1991)" ) ) )
      << links.at( 0 ).text.toStdString();
   EXPECT_EQ( links.at( 1 ).index, 2 );
   EXPECT_FALSE( links.at( 1 ).sure ) << "two games are called Tetris";
   EXPECT_EQ( links.at( 2 ).value, QStringLiteral( "4" ) );
   EXPECT_FALSE( links.at( 2 ).sure ) << "the title is only alike";
   EXPECT_EQ( found.value().notFound, 1 );
}

TEST_F( LaunchBoxEditsTest, WritesOnlyTheLink )
{
   const Game before = list.at( 1 );
   const Result<int> linked =
      applyLaunchBoxEdits( list, LaunchBoxTask::Link,
                           { { 1, QStringLiteral( "1" ), QString(), true } } );
   ASSERT_TRUE( linked ) << linked.error().toStdString();
   EXPECT_EQ( linked.value(), 1 );

   load();
   EXPECT_EQ( list.at( 1 ).databaseId, QStringLiteral( "1" ) );
   EXPECT_EQ( list.at( 1 ).name, before.name );
   EXPECT_EQ( list.at( 1 ).description, QStringLiteral( "My own text" ) );
   EXPECT_EQ( list.at( 0 ).databaseId, QStringLiteral( "77" ) );
   EXPECT_TRUE( list.at( 2 ).databaseId.isEmpty() );
}

TEST_F( LaunchBoxEditsTest, NamesTheMissingDatabaseAndStopsOnCancel )
{
   const Result<LaunchBoxSearch> search = launchBoxSearch( list, LaunchBoxTask::Link );
   ASSERT_TRUE( search );
   EXPECT_FALSE( findLaunchBoxEdits( search.value(), []( int ) { return false; } ) );

   ASSERT_TRUE( QFile::remove( metadata ) );
   const Result<LaunchBoxEdits> found = findLaunchBoxEdits( search.value() );
   ASSERT_FALSE( found );
   EXPECT_TRUE( found.error().contains( QStringLiteral( "Nintendo Game Boy.xml" ) ) );
}

TEST( LaunchBoxEditsLayout, OnlyALaunchBoxLibraryHasTheFields )
{
   EXPECT_FALSE( launchBoxSearch( Gamelist(), LaunchBoxTask::Link ) );
   EXPECT_FALSE( launchBoxSearch( Gamelist(), LaunchBoxTask::Genres ) );
}

TEST_F( LaunchBoxEditsTest, GenresComeFromTheDatabaseWhenLinkedElseFromTheText )
{
   writeFile( dir.filePath( QStringLiteral( "Data/Platforms/Nintendo Game Boy.xml" ) ),
              "<LaunchBox>" +
                 game( "Linked", "<DatabaseID>1</DatabaseID><Genre>Plattform</Genre>" ) +
                 game( "Text", "<Genre>Shoot'em Up / Horizontal</Genre>" ) +
                 game( "Unknown", "<Genre>Various</Genre>" ) +
                 game( "Good", "<Genre>Puzzle; Action</Genre>" ) + game( "Empty" ) +
                 "</LaunchBox>" );
   load();
   const Result<LaunchBoxSearch> search = launchBoxSearch( list, LaunchBoxTask::Genres );
   ASSERT_TRUE( search ) << search.error().toStdString();
   const Result<LaunchBoxEdits> found = findLaunchBoxEdits( search.value() );
   ASSERT_TRUE( found ) << found.error().toStdString();
   ASSERT_EQ( found.value().edits.size(), 2 );
   EXPECT_EQ( found.value().edits.at( 0 ).value, QStringLiteral( "Action; Platform" ) );
   EXPECT_EQ( found.value().edits.at( 1 ).value, QStringLiteral( "Shooter" ) );
   EXPECT_EQ( found.value().notFound, 1 ) << "a game without a genre is not a failure";

   ASSERT_TRUE( applyLaunchBoxEdits( list, LaunchBoxTask::Genres, found.value().edits ) );
   load();
   EXPECT_EQ( list.at( 0 ).genre, QStringLiteral( "Action; Platform" ) );
   EXPECT_EQ( list.at( 0 ).databaseId, QStringLiteral( "1" ) );
   EXPECT_EQ( list.at( 2 ).genre, QStringLiteral( "Various" ) );

   ASSERT_TRUE( QFile::remove( metadata ) );
   const Result<LaunchBoxSearch> again = launchBoxSearch( list, LaunchBoxTask::Genres );
   ASSERT_TRUE( again );
   EXPECT_TRUE( findLaunchBoxEdits( again.value() ) )
      << "genres can be read from the text without the database";
}
