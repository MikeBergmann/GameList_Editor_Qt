#include "GamelistFixture.h"
#include "PathUtil.h"
#include "QtPrinters.h"
#include "Snapshot.h"

#include <gtest/gtest.h>

namespace {

const SnapshotFile* find( const SystemSnapshot& aSnapshot, const QString& aPath )
{
   for ( const SnapshotFile& file : aSnapshot.files ) {
      if ( file.path == aPath )
         return &file;
   }
   return nullptr;
}

TEST( Snapshot, ListsTheFilesTheGamelistResolvesTo )
{
   Fixture fixture;
   const Result<SystemSnapshot> built = buildSnapshot( fixture.snes );
   ASSERT_TRUE( built ) << built.error().toStdString();
   const SystemSnapshot& snapshot = built.value();

   EXPECT_EQ( snapshot.gamelist, Cst_Gamelist );
   EXPECT_EQ( snapshot.layout, SystemLayout::Legacy );
   ASSERT_NE( find( snapshot, QStringLiteral( "Sonic.zip" ) ), nullptr );
   EXPECT_EQ( find( snapshot, QStringLiteral( "Sonic.zip" ) )->kind, SnapshotFile::Rom );
   EXPECT_EQ( find( snapshot, QStringLiteral( "Sonic.zip" ) )->size, 3 );
   EXPECT_EQ( find( snapshot, QStringLiteral( "Vanished.zip" ) ), nullptr )
      << "a missing ROM is left out";
   EXPECT_EQ( find( snapshot, QStringLiteral( "media/images/absent.png" ) ), nullptr );

   const SnapshotFile* video = find( snapshot, QStringLiteral( "media/videos/Sonic.mp4" ) );
   ASSERT_NE( video, nullptr );
   EXPECT_EQ( video->md5,
              fileHash( fixture.path( "snes/media/videos/Sonic.mp4" ), QCryptographicHash::Md5 ) );
}

TEST( Snapshot, StopsWhenToldTo )
{
   Fixture fixture;
   EXPECT_FALSE( buildSnapshot( fixture.snes, false, [] { return false; } ) );
   EXPECT_TRUE( buildSnapshot( fixture.snes, false, [] { return true; } ) );
}

TEST( Snapshot, HashesRomsOnlyWhenAsked )
{
   Fixture fixture;
   const SystemSnapshot unhashed = buildSnapshot( fixture.snes ).value();
   const SnapshotFile* plain = find( unhashed, QStringLiteral( "Sonic.zip" ) );
   ASSERT_NE( plain, nullptr );
   EXPECT_TRUE( plain->md5.isEmpty() );

   const SystemSnapshot hashed = buildSnapshot( fixture.snes, true ).value();
   EXPECT_FALSE( find( hashed, QStringLiteral( "Sonic.zip" ) )->md5.isEmpty() );
}

TEST( Snapshot, SurvivesJsonAndResolvesFilesByIndex )
{
   Fixture fixture;
   const SystemSnapshot built = buildSnapshot( fixture.snes, true ).value();

   const Result<SystemSnapshot> parsed = SystemSnapshot::fromJson( built.toJson() );
   ASSERT_TRUE( parsed ) << parsed.error().toStdString();
   EXPECT_EQ( parsed.value().gamelist, built.gamelist );
   ASSERT_EQ( parsed.value().files.size(), built.files.size() );
   for ( int i = 0; i < built.files.size(); ++i ) {
      EXPECT_EQ( parsed.value().files.at( i ).path, built.files.at( i ).path );
      EXPECT_EQ( parsed.value().files.at( i ).md5, built.files.at( i ).md5 );
      EXPECT_TRUE( QFileInfo( snapshotFilePath( fixture.snes, parsed.value(), i ) ).isFile() );
   }

   EXPECT_TRUE( snapshotFilePath( fixture.snes, built, -1 ).isEmpty() );
   EXPECT_TRUE(
      snapshotFilePath( fixture.snes, built, static_cast<int>( built.files.size() ) ).isEmpty() );
}

TEST( Snapshot, RejectsGarbage )
{
   EXPECT_FALSE( SystemSnapshot::fromJson( "not json" ) );
   EXPECT_FALSE( SystemSnapshot::fromJson( "{}" ) );
   EXPECT_FALSE( SystemSnapshot::fromJson( R"({"gamelist":"","files":[{"kind":9,"path":"a"}]})" ) );
   EXPECT_FALSE( SystemSnapshot::fromJson(
      R"({"folder":"../../.config/autostart","gamelist":"","files":[]})" ) );
}

TEST( Snapshot, AnOutOfRangeKindBecomesOther )
{
   for ( const char* kind : { "-1", "9999" } ) {
      const QByteArray json =
         QByteArray( R"({"folder":"x","kind":)" ) + kind + R"(,"gamelist":"","files":[]})";
      const Result<SystemSnapshot> parsed = SystemSnapshot::fromJson( json );
      ASSERT_TRUE( parsed ) << kind;
      EXPECT_EQ( parsed.value().kind, skOther ) << kind;
   }
}

}  // namespace

TEST( Snapshot, ReadsTheLayoutOfAnOlderSenderAndRefusesAnUnknownOne )
{
   const QByteArray rest = R"("folder":"gb","gamelist":"<gameList/>","files":[]})";
   const auto layoutOf = [&]( const QByteArray& aFields ) {
      const Result<SystemSnapshot> snapshot = SystemSnapshot::fromJson( '{' + aFields + rest );
      EXPECT_TRUE( snapshot ) << snapshot.error().toStdString();
      return snapshot ? snapshot.value().layout : SystemLayout::LaunchBox;
   };
   EXPECT_EQ( layoutOf( R"("esde":true,)" ), SystemLayout::Esde );
   EXPECT_EQ( layoutOf( R"("esde":false,)" ), SystemLayout::Legacy );
   EXPECT_FALSE( SystemSnapshot::fromJson( R"({"layout":9,)" + rest ) );
}
