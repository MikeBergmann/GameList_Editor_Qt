// Frm_Editor, driven the way a user would drive it: point it at a ROM root and
// then work the widgets that decide what the list shows and what the editor holds.

#include "F_AdvNameEditor.h"
#include "F_Main.h"
#include "GamelistFilter.h"
#include "GamelistFixture.h"
#include "QtPrinters.h"
#include "ScrapePanel.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSettings>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTimer>

namespace {

QStringList shown( const Frm_Editor& aEditor )
{
   const QAbstractItemModel* model =
      aEditor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) )->model();

   QStringList rows;
   for ( int row = 0; row < model->rowCount(); ++row )
      rows.append( model->index( row, 0 ).data().toString() );
   return rows;
}

// Picks the combo item by what it filters, not by where it sits in the list.
void select( QComboBox* aFilter, FilterCategory aCategory )
{
   const int item = aFilter->findData( static_cast<int>( aCategory ) );
   ASSERT_GE( item, 0 );
   aFilter->setCurrentIndex( item );
}

TEST( MainWindow, ConstructsWithNothingLoaded )
{
   Frm_Editor editor;

   EXPECT_FALSE( editor.windowTitle().isEmpty() );
   EXPECT_EQ( editor.menuBar()->actions().size(), 4 );

   // No folder chosen yet: the system and filter combos stay out of reach.
   EXPECT_FALSE( editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->isEnabled() );
   EXPECT_TRUE( shown( editor ).isEmpty() );
}

TEST( MainWindow, TheTitleSaysES_DEOnlyForAnEsdeFolder )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   EXPECT_FALSE( editor.windowTitle().contains( QStringLiteral( "ES-DE" ) ) );

   writeFile( fixture.path( "ES-DE/settings/es_settings.xml" ),
              "<bool name=\"DebugMode\" value=\"false\" />\n" );
   writeFile( fixture.path( "ES-DE/gamelists/snes/gamelist.xml" ), Cst_Gamelist );
   editor.openRootFolder( fixture.path( "ES-DE" ) );
   EXPECT_TRUE( editor.windowTitle().contains( QStringLiteral( "ES-DE" ) ) );
}

TEST( MainWindow, ListsTheGamesOfTheSelectedSystem )
{
   Fixture fixture;
   Frm_Editor editor;

   editor.openRootFolder( fixture.dir.path() );

   QComboBox* systems = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) );
   ASSERT_EQ( systems->count(), 2 );
   EXPECT_TRUE( systems->isEnabled() );
   // Folder names, resolved through the tables: "megadrive" and "snes".
   EXPECT_EQ( systems->itemText( 0 ), QStringLiteral( "MegaDrive" ) );

   EXPECT_EQ( shown( editor ).size(), 3 );
   EXPECT_EQ( editor.findChild<QLabel*>( QStringLiteral( "Lbl_NbGamesFound" ) )->text(),
              QStringLiteral( "3 game(s) found." ) );

   // Switching systems reloads: the other folder holds the same gamelist.
   systems->setCurrentIndex( 1 );
   EXPECT_EQ( shown( editor ).size(), 3 );
}

TEST( MainWindow, AMappedFolderIsTreatedAsTheKnownSystem )
{
   Fixture fixture;
   writeFile( fixture.path( "amiga500/gamelist.xml" ), Cst_Gamelist );
   Frm_Editor editor;
   QComboBox* systems = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) );

   editor.openRootFolder( fixture.dir.path() );
   ASSERT_EQ( systems->itemText( 0 ), QStringLiteral( "amiga500" ) );  // unknown: its own name
   EXPECT_EQ( systems->itemData( 0 ).value<SystemEntry>().kind, skOther );

   QSettings settings;
   settings.setValue( QStringLiteral( "SystemMap/amiga500" ), QStringLiteral( "amiga" ) );
   editor.openRootFolder( fixture.dir.path() );
   settings.remove( QStringLiteral( "SystemMap" ) );

   EXPECT_EQ( systems->itemText( 0 ), QStringLiteral( "Amiga (amiga500)" ) );
   EXPECT_EQ( systems->itemData( 0 ).value<SystemEntry>().kind, skAM );
}

TEST( MainWindow, TheFilterComboOffersEveryCategoryOnceWithAName )
{
   Frm_Editor editor;
   QComboBox* filter = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Filter" ) );

   ASSERT_EQ( filter->count(), static_cast<int>( FilterCategory::Count ) );
   for ( int item = 0; item < filter->count(); ++item ) {
      EXPECT_EQ( filter->itemData( item ).toInt(), item );
      EXPECT_FALSE( filter->itemText( item ).isEmpty() ) << item;
   }
   EXPECT_EQ( filter->itemText( static_cast<int>( FilterCategory::Orphan ) ),
              QStringLiteral( "Orphan" ) );
}

TEST( MainWindow, TheKidGameFilterLeavesForLaunchBoxAndComesBack )
{
   Fixture fixture;
   writeFile( fixture.path( "LaunchBox/Data/Platforms/Nintendo Game Boy.xml" ),
              "<LaunchBox><Platform><Name>Nintendo Game Boy</Name></Platform><Game><Title>A</Title>"
              "<ApplicationPath>/x/a.gb</ApplicationPath></Game></LaunchBox>" );
   Frm_Editor editor;
   QComboBox* filter = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Filter" ) );
   const int kidGame = static_cast<int>( FilterCategory::KidGame );
   editor.openRootFolder( fixture.dir.path() );
   select( filter, FilterCategory::KidGame );

   editor.openRootFolder( fixture.path( "LaunchBox" ) );
   EXPECT_EQ( filter->findData( kidGame ), -1 );
   EXPECT_EQ( filter->currentIndex(), 0 );
   EXPECT_EQ( shown( editor ), QStringList( QStringLiteral( "A" ) ) );

   editor.openRootFolder( fixture.dir.path() );
   EXPECT_EQ( filter->findData( kidGame ), kidGame );
   EXPECT_EQ( filter->count(), static_cast<int>( FilterCategory::Count ) );
}

TEST( MainWindow, TheFourListWidgetsDriveTheFilter )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );

   QComboBox* filter = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Filter" ) );
   QLineEdit* search = editor.findChild<QLineEdit*>( QStringLiteral( "Edt_Search" ) );
   QCheckBox* listByRom = editor.findChild<QCheckBox*>( QStringLiteral( "Chk_ListByRom" ) );
   QCheckBox* fullRomName = editor.findChild<QCheckBox*>( QStringLiteral( "Chk_FullRomName" ) );

   // "snes" is the system whose ROMs are actually on disk; "megadrive" holds the
   // same gamelist with nothing behind it, so there every game is an orphan.
   editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->setCurrentIndex( 1 );

   select( filter, FilterCategory::Orphan );
   EXPECT_EQ( shown( editor ), QStringList( { QStringLiteral( "Vanished" ) } ) );
   // Off "All", the count says how much of the system is being hidden.
   EXPECT_EQ( editor.findChild<QLabel*>( QStringLiteral( "Lbl_NbGamesFound" ) )->text(),
              QStringLiteral( "1 / 3 game(s) found." ) );

   select( filter, FilterCategory::All );
   search->setText( QStringLiteral( "sonic" ) );
   EXPECT_EQ( shown( editor ).size(), 2 );

   // Show full Rom name is meaningless until the list is by ROM, so it is only
   // reachable then.
   EXPECT_FALSE( fullRomName->isEnabled() );
   listByRom->setChecked( true );
   EXPECT_TRUE( fullRomName->isEnabled() );
   EXPECT_EQ( shown( editor ),
              QStringList( { QStringLiteral( "Sonic.zip" ), QStringLiteral( "Sonic.zip" ) } ) );

   fullRomName->setChecked( true );
   EXPECT_EQ( shown( editor ),
              QStringList( { QStringLiteral( "Sonic.zip" ), QStringLiteral( "sub/Sonic.zip" ) } ) );

   // A search that only the ROM path can satisfy, to prove the display string
   // and the searched string are the same string.
   search->setText( QStringLiteral( "sub/" ) );
   EXPECT_EQ( shown( editor ), QStringList( { QStringLiteral( "sub/Sonic.zip" ) } ) );
}

// The "same as" categories compare against the selected game, so the list has to
// re-filter when the selection moves.
TEST( MainWindow, SameAsSelectedFollowsTheSelection )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );

   QListView* games = editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) );
   QComboBox* filter = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Filter" ) );

   // The first game is selected on load, and it is the only one in "wor".
   select( filter, FilterCategory::SameRegion );
   EXPECT_EQ( shown( editor ), QStringList( { QStringLiteral( "Sonic The Hedgehog" ) } ) );

   // Select the game in ./sub, then ask for everything in its folder: it is the
   // only one there, so the answer has to follow the selection, not the load.
   select( filter, FilterCategory::All );
   games->setCurrentIndex( games->model()->index( 1, 0 ) );

   select( filter, FilterCategory::SameFolder );
   EXPECT_EQ( shown( editor ), QStringList( { QStringLiteral( "Sonic The Hedgehog" ) } ) );

   // Back to a game in the system root, and the other two come back with it.
   select( filter, FilterCategory::All );
   games->setCurrentIndex( games->model()->index( 0, 0 ) );
   select( filter, FilterCategory::SameFolder );
   EXPECT_EQ( shown( editor ).size(), 2 );
}

// The editor follows the selection, and the list follows a save.
TEST( MainWindow, TheEditorFollowsTheSelectionAndTheListFollowsTheEditor )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );

   QLineEdit* name = editor.findChild<QLineEdit*>( QStringLiteral( "Edt_Name" ) );
   ASSERT_NE( name, nullptr );
   // The first game is selected on load, so the editor is showing it.
   EXPECT_EQ( name->text(), QStringLiteral( "Sonic The Hedgehog" ) );

   QListView* games = editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) );
   games->setCurrentIndex( games->model()->index( 2, 0 ) );  // sorted last
   EXPECT_EQ( name->text(), QStringLiteral( "Vanished" ) );

   QPushButton* save = editor.findChild<QPushButton*>( QStringLiteral( "Btn_SaveChanges" ) );
   ASSERT_FALSE( save->isEnabled() );

   name->setText( QStringLiteral( "Found" ) );
   ASSERT_TRUE( save->isEnabled() );
   save->click();

   // The list is sorted, so "Found" moves up ahead of the two Sonics.
   EXPECT_EQ( shown( editor ).at( 0 ), QStringLiteral( "Found" ) );
   EXPECT_FALSE( save->isEnabled() );
}

// Moving to another game with an unsaved edit asks first, and Cancel puts the
// list back where it was with the edit still on screen.
TEST( MainWindow, CancellingTheUnsavedChangesPromptKeepsTheEditAndTheSelection )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );

   QLineEdit* name = editor.findChild<QLineEdit*>( QStringLiteral( "Edt_Name" ) );
   QListView* games = editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) );
   name->setText( QStringLiteral( "Edited" ) );

   bool asked = false;
   QTimer::singleShot( 0, [&asked] {
      if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) ) {
         asked = true;
         box->button( QMessageBox::Cancel )->click();
      }
   } );
   games->setCurrentIndex( games->model()->index( 2, 0 ) );

   EXPECT_TRUE( asked );
   EXPECT_EQ( name->text(), QStringLiteral( "Edited" ) );
   EXPECT_EQ( games->currentIndex().row(), 0 );
   EXPECT_TRUE( games->selectionModel()->isRowSelected( 0 ) );
   EXPECT_FALSE( games->selectionModel()->isRowSelected( 2 ) );
}

QAction* findAction( const Frm_Editor& aEditor, const QString& aText )
{
   for ( QAction* action : aEditor.findChildren<QAction*>() )
      if ( action->text() == aText )
         return action;
   return nullptr;
}

// Answers the next modal message box on the next event-loop turn.
void answerNextBox( QMessageBox::StandardButton aButton )
{
   QTimer::singleShot( 0, [aButton] {
      if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
         box->button( aButton )->click();
   } );
}

// A system command runs through Frm_Editor::runAction: the games go, the file is
// saved, and the views start over on what is left.
TEST( MainWindow, DeleteOrphansDropsTheGameSavesAndResetsTheViews )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->setCurrentIndex( 1 );  // snes

   ASSERT_EQ( shown( editor ).size(), 3 );
   QAction* action = findAction( editor, QStringLiteral( "Delete orphans from gamelist..." ) );
   ASSERT_NE( action, nullptr );

   answerNextBox( QMessageBox::Yes );
   action->trigger();

   EXPECT_EQ( shown( editor ).size(), 2 );
   EXPECT_EQ( reload( fixture ).count(), 2 );
   EXPECT_EQ( editor.findChild<QLabel*>( QStringLiteral( "Lbl_NbGamesFound" ) )->text(),
              QStringLiteral( "2 game(s) found." ) );
   // The first row is selected again, so the editor shows a game, not a stale one.
   EXPECT_EQ( editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) )->currentIndex().row(),
              0 );
}

// Saying No leaves the gamelist alone.
TEST( MainWindow, DecliningADeleteChangesNothing )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->setCurrentIndex( 1 );  // snes

   answerNextBox( QMessageBox::No );
   findAction( editor, QStringLiteral( "Delete orphans from gamelist..." ) )->trigger();

   EXPECT_EQ( shown( editor ).size(), 3 );
   EXPECT_EQ( reload( fixture ).count(), 3 );
}

TEST( MainWindow, BusyScrapeLocksTheSelectionControls )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );

   ScrapePanel* scrape = editor.findChild<ScrapePanel*>();
   QListView* games = editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) );
   QComboBox* systems = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) );
   QComboBox* filter = editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Filter" ) );
   QLineEdit* search = editor.findChild<QLineEdit*>( QStringLiteral( "Edt_Search" ) );
   QCheckBox* fullRomName = editor.findChild<QCheckBox*>( QStringLiteral( "Chk_FullRomName" ) );
   ASSERT_NE( scrape, nullptr );

   const auto expectLocked = [&]( bool aLocked ) {
      for ( QWidget* widget : { static_cast<QWidget*>( games ), static_cast<QWidget*>( systems ),
                                static_cast<QWidget*>( filter ), static_cast<QWidget*>( search ) } )
         EXPECT_EQ( widget->isEnabled(), !aLocked ) << qPrintable( widget->objectName() );
      EXPECT_EQ( editor.menuBar()->isEnabled(), !aLocked );
   };

   expectLocked( false );
   EXPECT_FALSE( fullRomName->isEnabled() );

   emit scrape->busyChanged( true );
   expectLocked( true );

   emit scrape->busyChanged( false );
   expectLocked( false );
   EXPECT_FALSE( fullRomName->isEnabled() );
}

// A scrape or save in flight must not be cut off by the window's close button.
TEST( MainWindow, CloseIsIgnoredWhileAScrapeIsBusy )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   editor.show();

   ScrapePanel* scrape = editor.findChild<ScrapePanel*>();
   ASSERT_NE( scrape, nullptr );

   emit scrape->busyChanged( true );
   EXPECT_FALSE( editor.close() );
   EXPECT_TRUE( editor.isVisible() );

   emit scrape->busyChanged( false );
   EXPECT_TRUE( editor.close() );
}

// The window geometry and the list | editor split come back on the next start.
TEST( MainWindow, WindowLayoutIsRestoredOnTheNextStart )
{
   QList<int> columns;
   QSize size;
   {
      Frm_Editor first;
      const int screenWidth = first.screen()->availableGeometry().width();
      first.resize( qMin( 1300, screenWidth ), 650 );
      first.show();
      QSplitter* split = first.findChild<QSplitter*>();
      ASSERT_NE( split, nullptr );
      split->setSizes( { split->width() / 4, split->width() * 3 / 4 } );
      columns = split->sizes();
      size = first.size();
      ASSERT_TRUE( first.close() );
   }

   Frm_Editor second;
   second.show();
   EXPECT_EQ( second.size(), size ) << "restoreGeometry clamps a window wider than the screen";
   EXPECT_EQ( second.findChild<QSplitter*>()->sizes(), columns );
}

// The logo belongs to the loaded system, so it goes when that system does.
TEST( MainWindow, ChoosingAFolderWithNoSystemsClearsTheSystemLogo )
{
   Fixture fixture;
   QTemporaryDir empty;
   Frm_Editor editor;
   QLabel* logo = editor.findChild<QLabel*>( QStringLiteral( "Img_System" ) );
   ASSERT_NE( logo, nullptr );

   editor.openRootFolder( fixture.dir.path() );
   ASSERT_FALSE( logo->pixmap().isNull() );

   answerNextBox( QMessageBox::Ok );
   editor.openRootFolder( empty.path() );
   EXPECT_TRUE( logo->pixmap().isNull() );
}

// Every command that works on the loaded system follows one rule, including after a
// folder with no systems replaces the loaded one.
TEST( MainWindow, SystemCommandsAreOnlyEnabledWhileASystemIsLoaded )
{
   Fixture fixture;
   QTemporaryDir empty;
   Frm_Editor editor;

   const QStringList commands = { QStringLiteral( "Add missing ROMs..." ),
                                  QStringLiteral( "Link existing media..." ),
                                  QStringLiteral( "Rename media after ROMs..." ),
                                  QStringLiteral( "Shrink large pictures..." ),
                                  QStringLiteral( "Set system type..." ),
                                  QStringLiteral( "Delete orphans from gamelist..." ),
                                  QStringLiteral( "Delete duplicates from gamelist..." ),
                                  QStringLiteral( "Export games list to txt file..." ) };
   const auto expectAll = [&]( bool aEnabled ) {
      for ( const QString& text : commands ) {
         QAction* action = findAction( editor, text );
         ASSERT_NE( action, nullptr ) << qPrintable( text );
         EXPECT_EQ( action->isEnabled(), aEnabled ) << qPrintable( text );
      }
   };

   expectAll( false );
   editor.openRootFolder( fixture.dir.path() );
   expectAll( true );

   answerNextBox( QMessageBox::Ok );  // "you selected the wrong folder"
   editor.openRootFolder( empty.path() );
   expectAll( false );
}

TEST( MainWindow, SelectionMenuSetsFavoriteAndHiddenOnEveryGameSelected )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->setCurrentIndex( 1 );  // snes
   editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) )->selectAll();

   findAction( editor, QStringLiteral( "Add to Hidden" ) )->trigger();
   findAction( editor, QStringLiteral( "Remove from Favorites" ) )->trigger();

   const Gamelist saved = reload( fixture );
   for ( int index = 0; index < saved.count(); ++index ) {
      EXPECT_EQ( saved.at( index ).hidden, 1 ) << index;
      EXPECT_EQ( saved.at( index ).favorite, 0 ) << index;
   }
   EXPECT_EQ( saved.at( 1 ).kidGame, 1 ) << "the flags not asked for stay as they were";

   findAction( editor, QStringLiteral( "Add to Favorites" ) )->trigger();
   EXPECT_EQ( reload( fixture ).at( 2 ).favorite, 1 );
}

TEST( MainWindow, AdvancedNameEditorRenamesTheSelection )
{
   Fixture fixture;
   Frm_Editor editor;
   editor.openRootFolder( fixture.dir.path() );
   editor.findChild<QComboBox*>( QStringLiteral( "Cbx_Systems" ) )->setCurrentIndex( 1 );  // snes
   editor.findChild<QListView*>( QStringLiteral( "Lbx_Games" ) )->selectAll();

   QTimer::singleShot( 0, [] {
      auto* dialog = qobject_cast<Frm_AdvNameEditor*>( QApplication::activeModalWidget() );
      ASSERT_NE( dialog, nullptr );
      for ( QGroupBox* group : dialog->findChildren<QGroupBox*>() )
         if ( group->title() == QStringLiteral( "Case" ) )
            group->setChecked( true );
      dialog->findChildren<QRadioButton*>().at( 1 )->setChecked( true );  // Uppercase
      dialog->accept();
   } );
   findAction( editor, QStringLiteral( "Advanced name editor" ) )->trigger();

   const Gamelist saved = reload( fixture );
   EXPECT_EQ( saved.at( 0 ).name, QStringLiteral( "SONIC THE HEDGEHOG" ) );
   EXPECT_EQ( saved.at( 2 ).name, QStringLiteral( "VANISHED" ) );
   EXPECT_EQ( shown( editor ).first(), QStringLiteral( "SONIC THE HEDGEHOG" ) );
}

}  // namespace
