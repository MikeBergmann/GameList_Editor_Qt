// GameEditPanel: the dirty flag and the two save paths it chooses between.

#include "GameEditPanel.h"
#include "GamelistFixture.h"
#include "QtPrinters.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>

namespace {

// The panel edits a Gamelist by index, so both come together.
struct Panel
{
   Fixture fixture;
   Gamelist list;
   GameEditPanel panel;

   Panel()
   {
      EXPECT_TRUE( list.load( fixture.snes ) );
      panel.setGamelist( &list );
   }

   QLineEdit* edit( const char* aName ) const
   {
      return panel.findChild<QLineEdit*>( QLatin1String( aName ) );
   }

   QPushButton* button( const char* aName ) const
   {
      return panel.findChild<QPushButton*>( QLatin1String( aName ) );
   }
};

TEST( GameEditPanel, LoadsTheSelectedGameAndIsNotDirtyForIt )
{
   Panel panel;
   panel.panel.setSelection( { 0 } );

   EXPECT_EQ( panel.edit( "Edt_Name" )->text(), QStringLiteral( "Sonic The Hedgehog" ) );
   EXPECT_EQ( panel.edit( "Edt_ReleaseDate" )->text(), QStringLiteral( "23/06/1991" ) );
   EXPECT_EQ( panel.edit( "Edt_RomPath" )->text(), QStringLiteral( "./Sonic.zip" ) );
   EXPECT_EQ( panel.panel.fields().favorite, 1 );

   // Loading is not editing.
   EXPECT_FALSE( panel.panel.isDirty() );
   EXPECT_FALSE( panel.button( "Btn_SaveChanges" )->isEnabled() );
}

TEST( GameEditPanel, KidGameIsHiddenWhereTheLayoutHasNone )
{
   Panel panel;
   const QComboBox* kidGame = panel.panel.findChild<QComboBox*>( QStringLiteral( "Cbx_KidGame" ) );
   EXPECT_FALSE( kidGame->isHidden() );

   SystemEntry system;
   system.layout = SystemLayout::LaunchBox;
   system.folderName = QStringLiteral( "Nintendo Game Boy" );
   system.mediaDir = panel.fixture.path( "LaunchBox" );
   system.gamelistPath = panel.fixture.path( "LaunchBox/Data/Platforms/Nintendo Game Boy.xml" );
   writeFile( system.gamelistPath, "<LaunchBox><Game><Title>A</Title></Game></LaunchBox>" );
   Gamelist launchBox;
   ASSERT_TRUE( launchBox.load( system ) );
   panel.panel.setGamelist( &launchBox );
   EXPECT_TRUE( kidGame->isHidden() );

   panel.panel.setGamelist( &panel.list );
   EXPECT_FALSE( kidGame->isHidden() );
}

TEST( GameEditPanel, TypingMakesItDirtyAndSavingClearsIt )
{
   Panel panel;
   panel.panel.setSelection( { 0 } );

   // QSignalSpy lives in Qt6::Test, which this build does not link for one
   // counter; the counter is the counter.
   int dirtyChanges = 0;
   bool lastDirty = false;
   QObject::connect( &panel.panel, &GameEditPanel::dirtyChanged, [&]( bool aDirty ) {
      ++dirtyChanges;
      lastDirty = aDirty;
   } );
   int listChanges = 0;
   QObject::connect( &panel.panel, &GameEditPanel::gamesChanged, [&] { ++listChanges; } );

   panel.edit( "Edt_Genre" )->setText( QStringLiteral( "Platformer" ) );

   EXPECT_TRUE( panel.panel.isDirty() );
   EXPECT_TRUE( panel.button( "Btn_SaveChanges" )->isEnabled() );
   EXPECT_EQ( dirtyChanges, 1 );
   EXPECT_TRUE( lastDirty );

   panel.panel.save();

   EXPECT_EQ( panel.list.at( 0 ).genre, QStringLiteral( "Platformer" ) );
   EXPECT_EQ( listChanges, 1 );
   EXPECT_FALSE( panel.panel.isDirty() );
   EXPECT_FALSE( lastDirty );
   EXPECT_FALSE( panel.button( "Btn_SaveChanges" )->isEnabled() );

   // And it reached the file, not just the vector.
   Gamelist saved;
   ASSERT_TRUE( saved.load( panel.fixture.snes ) );
   EXPECT_EQ( saved.at( 0 ).genre, QStringLiteral( "Platformer" ) );
}

TEST( GameEditPanel, DeleteGameNeedsGodModeAndDropsUnsavedEdits )
{
   Panel panel;
   panel.panel.setSelection( { 0 } );
   EXPECT_TRUE( panel.button( "Btn_DeleteGame" )->isHidden() );

   // Prompt skipped, so the click goes straight through.
   panel.panel.setGodMode( true, true );
   EXPECT_FALSE( panel.button( "Btn_DeleteGame" )->isHidden() );

   panel.edit( "Edt_Genre" )->setText( QStringLiteral( "Platformer" ) );
   int deleted = -1;
   QObject::connect( &panel.panel, &GameEditPanel::gameDeleted,
                     [&]( int aIndex ) { deleted = aIndex; } );

   panel.button( "Btn_DeleteGame" )->click();

   EXPECT_EQ( deleted, 0 );
   EXPECT_EQ( panel.list.count(), 2 );
   EXPECT_FALSE( panel.panel.isDirty() );
   EXPECT_TRUE( panel.panel.selection().isEmpty() );

   // Switching God Mode off hides the button again, and a skip never outlives it.
   panel.panel.setGodMode( false, true );
   EXPECT_TRUE( panel.button( "Btn_DeleteGame" )->isHidden() );
}

// A failed write must not leave the edit in the Gamelist only: the panel would
// then compare clean against it, and closing would lose it without asking.
TEST( GameEditPanel, AFailedSaveKeepsTheEditAndLeavesTheGamelistAlone )
{
   Panel panel;
   panel.panel.setSelection( { 0 } );
   panel.edit( "Edt_Genre" )->setText( QStringLiteral( "Platformer" ) );

   // No folder, no write - and unlike permissions, this holds when run as root.
   ASSERT_TRUE( QDir( panel.fixture.path( "snes" ) ).removeRecursively() );

   QTimer::singleShot( 0, [] {
      if ( QWidget* box = QApplication::activeModalWidget() )
         box->close();
   } );
   EXPECT_FALSE( panel.panel.save() );

   EXPECT_EQ( panel.list.at( 0 ).genre, QStringLiteral( "Platform" ) );
   EXPECT_EQ( panel.edit( "Edt_Genre" )->text(), QStringLiteral( "Platformer" ) );
   EXPECT_TRUE( panel.panel.isDirty() );
}

TEST( GameEditPanel, MediaButtonsAskBeforeDroppingTypedEdits )
{
   Panel panel;
   panel.panel.setSelection( { 1 } );
   panel.edit( "Edt_Genre" )->setText( QStringLiteral( "Platformer" ) );

   int asked = 0;
   bool allow = false;
   panel.panel.setLeaveGuard( [&] {
      ++asked;
      return allow;
   } );

   panel.button( "Btn_SetDefaultPicture" )->click();
   EXPECT_EQ( asked, 1 );
   EXPECT_TRUE( panel.list.at( 1 ).missingImage );
   EXPECT_EQ( panel.edit( "Edt_Genre" )->text(), QStringLiteral( "Platformer" ) );
   EXPECT_TRUE( panel.panel.isDirty() );

   allow = true;
   panel.button( "Btn_SetDefaultPicture" )->click();
   EXPECT_EQ( asked, 2 );
   EXPECT_FALSE( panel.list.at( 1 ).missingImage );
}

// Several games: the fields start blank and only the filled-in ones are written.
TEST( GameEditPanel, SeveralGamesStartBlankAndWriteOnlyWhatIsFilledIn )
{
   Panel panel;
   panel.panel.setSelection( { 0, 1, 2 } );

   EXPECT_TRUE( panel.edit( "Edt_Genre" )->text().isEmpty() );
   EXPECT_EQ( panel.panel.fields().favorite, -1 );
   EXPECT_FALSE( panel.panel.isDirty() );

   // The name is one game's own, so it is not on offer for a batch.
   EXPECT_FALSE( panel.edit( "Edt_Name" )->isEnabled() );
   EXPECT_TRUE( panel.edit( "Edt_Genre" )->isEnabled() );
   EXPECT_FALSE( panel.button( "Btn_ChangeImage" )->isEnabled() );

   panel.edit( "Edt_Developer" )->setText( QStringLiteral( "Sega AM7" ) );
   EXPECT_TRUE( panel.panel.isDirty() );
   panel.panel.save();

   for ( int index = 0; index < panel.list.count(); ++index )
      EXPECT_EQ( panel.list.at( index ).developer, QStringLiteral( "Sega AM7" ) );

   // Untouched fields stayed as they were on each game, rather than being
   // flattened to the blank the editor was showing.
   EXPECT_EQ( panel.list.at( 0 ).name, QStringLiteral( "Sonic The Hedgehog" ) );
   EXPECT_EQ( panel.list.at( 0 ).description, QStringLiteral( "Gotta go fast" ) );
   EXPECT_EQ( panel.list.at( 1 ).kidGame, 1 );
}

TEST( GameEditPanel, NoSelectionMeansNothingToEditAndNothingToSave )
{
   Panel panel;
   panel.panel.setSelection( { 0 } );
   panel.panel.setSelection( {} );

   EXPECT_TRUE( panel.edit( "Edt_Name" )->text().isEmpty() );
   EXPECT_FALSE( panel.edit( "Edt_Genre" )->isEnabled() );
   EXPECT_FALSE( panel.panel.isDirty() );
   EXPECT_FALSE( panel.button( "Btn_MoreInfos" )->isEnabled() );

   // Nothing to write to, and no crash for asking.
   panel.panel.save();
}

// The remove-media buttons are not simply "is one game selected": they are also "is
// there anything to remove".
TEST( GameEditPanel, TheDeleteMediaButtonsFollowWhatTheGameHas )
{
   Panel panel;

   panel.panel.setSelection( { 0 } );  // picture and video both on disk
   EXPECT_TRUE( panel.button( "Btn_RemovePicture" )->isEnabled() );
   EXPECT_TRUE( panel.button( "Btn_RemoveVideo" )->isEnabled() );

   panel.panel.setSelection( { 1 } );  // <image> points at a file that is gone
   EXPECT_FALSE( panel.button( "Btn_RemovePicture" )->isEnabled() );
   EXPECT_FALSE( panel.button( "Btn_RemoveVideo" )->isEnabled() );
}

TEST( GameEditPanel, TabFollowsTheScreenNotTheCreationOrder )
{
   Panel panel;
   const QStringList expected = { "Edt_Name",
                                  "Edt_RomPath",
                                  "Edt_ReleaseDate",
                                  "Edt_Genre",
                                  "Edt_Region",
                                  "Edt_NbPlayers",
                                  "Edt_Rating",
                                  "Edt_Developer",
                                  "Edt_Publisher",
                                  "Cbx_KidGame",
                                  "Cbx_Hidden",
                                  "Cbx_Favorite",
                                  "Btn_PlayVideo",
                                  "Chk_MuteVideo",
                                  "Btn_ChangeImage",
                                  "Btn_RemovePicture",
                                  "Btn_ChangeVideo",
                                  "Btn_RemoveVideo",
                                  "Btn_SetDefaultPicture",
                                  "Btn_ChangeAll",
                                  "Mmo_Description",
                                  "Btn_MoreInfos",
                                  "Btn_DeleteGame",
                                  "Btn_SaveChanges" };

   QStringList chain;
   QWidget* const first = panel.edit( "Edt_Name" );
   QWidget* widget = first;
   do {
      if ( expected.contains( widget->objectName() ) )
         chain << widget->objectName();
      widget = widget->nextInFocusChain();
   } while ( widget != first );

   EXPECT_EQ( chain, expected );
}

}  // namespace
