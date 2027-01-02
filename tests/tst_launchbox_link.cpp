#include "GamelistFixture.h"
#include "LaunchBoxLibrary.h"
#include "LaunchBoxLink.h"
#include "QtPrinters.h"

#include <gtest/gtest.h>

namespace {

const QByteArray Cst_Metadata = R"(<LaunchBox>
  <Game><DatabaseID>1</DatabaseID><Name>Sonic the Hedgehog</Name><Platform>Nintendo Game Boy</Platform><ReleaseDate>1991-06-23</ReleaseDate></Game>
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

struct LaunchBoxLink : testing::Test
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

TEST_F( LaunchBoxLink, OffersUnlinkedGamesAndTrustsOnlyAUniqueName )
{
   const Result<DatabaseSearch> search = databaseSearch( list );
   ASSERT_TRUE( search ) << search.error().toStdString();
   const Result<DatabaseLinks> found = findDatabaseLinks( search.value() );
   ASSERT_TRUE( found ) << found.error().toStdString();

   const QVector<DatabaseLink>& links = found.value().links;
   ASSERT_EQ( links.size(), 3 ) << "the linked game and the unknown one are not offered";
   EXPECT_EQ( links.at( 0 ).index, 1 );
   EXPECT_EQ( links.at( 0 ).id, QStringLiteral( "1" ) );
   EXPECT_TRUE( links.at( 0 ).sure );
   EXPECT_TRUE( links.at( 0 ).text.endsWith( QStringLiteral( "Sonic the Hedgehog (1991)" ) ) )
      << links.at( 0 ).text.toStdString();
   EXPECT_EQ( links.at( 1 ).index, 2 );
   EXPECT_FALSE( links.at( 1 ).sure ) << "two games are called Tetris";
   EXPECT_EQ( links.at( 2 ).id, QStringLiteral( "4" ) );
   EXPECT_FALSE( links.at( 2 ).sure ) << "the title is only alike";
   EXPECT_EQ( found.value().notFound, 1 );
}

TEST_F( LaunchBoxLink, WritesOnlyTheLink )
{
   const Game before = list.at( 1 );
   const Result<int> linked =
      setDatabaseLinks( list, { { 1, QStringLiteral( "1" ), QString(), true } } );
   ASSERT_TRUE( linked ) << linked.error().toStdString();
   EXPECT_EQ( linked.value(), 1 );

   load();
   EXPECT_EQ( list.at( 1 ).databaseId, QStringLiteral( "1" ) );
   EXPECT_EQ( list.at( 1 ).name, before.name );
   EXPECT_EQ( list.at( 1 ).description, QStringLiteral( "My own text" ) );
   EXPECT_EQ( list.at( 0 ).databaseId, QStringLiteral( "77" ) );
   EXPECT_TRUE( list.at( 2 ).databaseId.isEmpty() );
}

TEST_F( LaunchBoxLink, NamesTheMissingDatabaseAndStopsOnCancel )
{
   const Result<DatabaseSearch> search = databaseSearch( list );
   ASSERT_TRUE( search );
   EXPECT_FALSE( findDatabaseLinks( search.value(), []( int ) { return false; } ) );

   ASSERT_TRUE( QFile::remove( metadata ) );
   const Result<DatabaseLinks> found = findDatabaseLinks( search.value() );
   ASSERT_FALSE( found );
   EXPECT_TRUE( found.error().contains( QStringLiteral( "Nintendo Game Boy.xml" ) ) );
}

TEST( LaunchBoxLinkLayout, OnlyALaunchBoxLibraryCanStoreTheLink )
{
   EXPECT_FALSE( databaseSearch( Gamelist() ) );
}
