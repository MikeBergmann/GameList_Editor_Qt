#include "GameEditPanel.h"

#include "Gamelist.h"
#include "Resources.h"

#include <QAudioOutput>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

namespace {

constexpr int Cst_ImageTab = 0;
constexpr int Cst_VideoTab = 1;

// The bundled generic picture.
const QString Cst_DefaultPicture = Cst_DefaultPicsFolderPath + Cst_DefaultImageName;

// A No/Yes combo. -1 is "no answer", which is what several selected games show and
// what the batch save reads as "leave it".
QComboBox* flagCombo( QWidget* aParent, const char* aName )
{
   QComboBox* combo = new QComboBox( aParent );
   combo->setObjectName( QLatin1String( aName ) );
   combo->addItem( QStringLiteral( "No" ) );
   combo->addItem( QStringLiteral( "Yes" ) );
   combo->setCurrentIndex( -1 );
   return combo;
}

// These delete the file from disk, so they ask first.
bool confirmDelete( QWidget* aParent, const QString& aWhat )
{
   return QMessageBox::question(
             aParent, QStringLiteral( "GameList Editor Qt" ),
             QStringLiteral( "Delete the %1 of this game?\n"
                             "The file goes to the trash (deleted where there is none) unless "
                             "another game uses it." )
                .arg( aWhat ) ) == QMessageBox::Yes;
}

}  // namespace

GameEditPanel::GameEditPanel( QWidget* aParent ) : QWidget( aParent )
{
   buildLayout();
   setSelection( {} );
}

void GameEditPanel::buildLayout()
{
   const auto edit = [this]( const char* aName ) {
      QLineEdit* line = new QLineEdit( this );
      line->setObjectName( QLatin1String( aName ) );
      connect( line, &QLineEdit::textChanged, this, &GameEditPanel::updateDirty );
      return line;
   };

   Edt_Name = edit( "Edt_Name" );
   Edt_ReleaseDate = edit( "Edt_ReleaseDate" );
   Edt_ReleaseDate->setPlaceholderText( QStringLiteral( "dd/mm/yyyy" ) );
   Edt_ReleaseDate->setToolTip(
      QStringLiteral( "Following formats are accepted:\n\ndd/mm/yyyy\nmm/yyyy\nyyyy\n\n"
                      "Everything else will be saved as blank." ) );
   Edt_Genre = edit( "Edt_Genre" );
   Edt_Region = edit( "Edt_Region" );
   Edt_NbPlayers = edit( "Edt_NbPlayers" );
   Edt_Rating = edit( "Edt_Rating" );
   Edt_Developer = edit( "Edt_Developer" );
   Edt_Publisher = edit( "Edt_Publisher" );

   // Read-only: the ROM path identifies the game, it is not one of its fields.
   Edt_RomPath = new QLineEdit( this );
   Edt_RomPath->setObjectName( QStringLiteral( "Edt_RomPath" ) );
   Edt_RomPath->setReadOnly( true );

   Mmo_Description = new QPlainTextEdit( this );
   Mmo_Description->setObjectName( QStringLiteral( "Mmo_Description" ) );
   Mmo_Description->setTabChangesFocus( true );
   connect( Mmo_Description, &QPlainTextEdit::textChanged, this, &GameEditPanel::updateDirty );

   Cbx_KidGame = flagCombo( this, "Cbx_KidGame" );
   Cbx_Hidden = flagCombo( this, "Cbx_Hidden" );
   Cbx_Favorite = flagCombo( this, "Cbx_Favorite" );
   for ( QComboBox* combo : { Cbx_KidGame, Cbx_Hidden, Cbx_Favorite } )
      connect( combo, &QComboBox::currentIndexChanged, this, &GameEditPanel::updateDirty );

   QFormLayout* fields = new QFormLayout;
   FFieldRows = fields;
   fields->addRow( QStringLiteral( "Name" ), Edt_Name );
   fields->addRow( QStringLiteral( "Rom" ), Edt_RomPath );
   fields->addRow( QStringLiteral( "Date" ), Edt_ReleaseDate );
   fields->addRow( QStringLiteral( "Genre" ), Edt_Genre );
   fields->addRow( QStringLiteral( "Region" ), Edt_Region );
   fields->addRow( QStringLiteral( "Players" ), Edt_NbPlayers );
   fields->addRow( QStringLiteral( "Rating" ), Edt_Rating );
   fields->addRow( QStringLiteral( "Developer" ), Edt_Developer );
   fields->addRow( QStringLiteral( "Publisher" ), Edt_Publisher );
   fields->addRow( QStringLiteral( "Kid Game" ), Cbx_KidGame );
   fields->addRow( QStringLiteral( "Hidden" ), Cbx_Hidden );
   fields->addRow( QStringLiteral( "Favorite" ), Cbx_Favorite );

   Img_Game = new QLabel( this );
   Img_Game->setObjectName( QStringLiteral( "Img_Game" ) );
   Img_Game->setAlignment( Qt::AlignCenter );
   Img_Game->setMinimumSize( 200, 200 );
   // A QLabel's size hints follow its pixmap; Ignored stops the art from
   // driving the layout, so the label is sized by the window alone.
   Img_Game->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Ignored );
   Img_Game->setFrameShape( QFrame::StyledPanel );
   Img_Game->installEventFilter( this );

   // The video page. Muted and paused by default: clicking through the list must
   // not make noise, and the player is not even loaded until the tab is shown.
   QVideoWidget* video = new QVideoWidget( this );
   video->setMinimumSize( 200, 200 );
   video->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Ignored );

   QAudioOutput* audio = new QAudioOutput( this );
   audio->setMuted( true );
   FPlayer = new QMediaPlayer( this );
   FPlayer->setAudioOutput( audio );
   FPlayer->setVideoOutput( video );

   Btn_PlayVideo = new QPushButton( QStringLiteral( "Play" ), this );
   Btn_PlayVideo->setObjectName( QStringLiteral( "Btn_PlayVideo" ) );
   connect( Btn_PlayVideo, &QPushButton::clicked, this, [this] {
      if ( FPlayer->playbackState() == QMediaPlayer::PlayingState )
         FPlayer->pause();
      else
         FPlayer->play();
   } );
   connect( FPlayer, &QMediaPlayer::playbackStateChanged, this,
            [this]( QMediaPlayer::PlaybackState aState ) {
               Btn_PlayVideo->setText( aState == QMediaPlayer::PlayingState
                                          ? QStringLiteral( "Pause" )
                                          : QStringLiteral( "Play" ) );
            } );

   QCheckBox* mute = new QCheckBox( QStringLiteral( "Mute" ), this );
   mute->setObjectName( QStringLiteral( "Chk_MuteVideo" ) );
   mute->setChecked( true );
   connect( mute, &QCheckBox::toggled, audio, &QAudioOutput::setMuted );

   Lbl_VideoStatus = new QLabel( this );
   Lbl_VideoStatus->setObjectName( QStringLiteral( "Lbl_VideoStatus" ) );
   connect( FPlayer, &QMediaPlayer::errorOccurred, this,
            [this]( QMediaPlayer::Error, const QString& aText ) {
               Lbl_VideoStatus->setText( aText );
            } );

   QHBoxLayout* controls = new QHBoxLayout;
   controls->addWidget( Btn_PlayVideo );
   controls->addWidget( mute );
   controls->addWidget( Lbl_VideoStatus, 1 );

   QWidget* videoPage = new QWidget( this );
   QVBoxLayout* videoColumn = new QVBoxLayout( videoPage );
   videoColumn->setContentsMargins( 0, 0, 0, 0 );
   videoColumn->addWidget( video, 1 );
   videoColumn->addLayout( controls );

   Tbs_Media = new QTabWidget( this );
   Tbs_Media->setObjectName( QStringLiteral( "Tbs_Media" ) );
   Tbs_Media->addTab( Img_Game, QStringLiteral( "Image" ) );
   Tbs_Media->addTab( videoPage, QStringLiteral( "Video" ) );
   // Sized by the window alone, like the picture label: Ignored drops the content's
   // own minimum too, so pin the one the pages need (the video must not spill
   // over the buttons below).
   Tbs_Media->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Ignored );
   Tbs_Media->setMinimumSize( Tbs_Media->minimumSizeHint() );
   connect( Tbs_Media, &QTabWidget::currentChanged, this, [this]( int aIndex ) {
      if ( FSyncingTabs )
         return;
      FPreferVideo = aIndex == Cst_VideoTab;
      syncVideo();
   } );

   const auto button = [this]( const char* aName, const QString& aText,
                               void ( GameEditPanel::*aSlot )() ) {
      QPushButton* push = new QPushButton( aText, this );
      push->setObjectName( QLatin1String( aName ) );
      connect( push, &QPushButton::clicked, this, aSlot );
      return push;
   };

   Btn_ChangeImage =
      button( "Btn_ChangeImage", QStringLiteral( "Change Picture" ), &GameEditPanel::chooseImage );
   Btn_SetDefaultPicture = button( "Btn_SetDefaultPicture", QStringLiteral( "Picture to default" ),
                                   &GameEditPanel::setDefaultPicture );
   Btn_ChangeAll = button( "Btn_ChangeAll", QStringLiteral( "All missing to default" ),
                           &GameEditPanel::setDefaultPictureForAll );
   Btn_ChangeAll->setToolTip( QStringLiteral( "Change all missing pictures to default" ) );
   Btn_ChangeVideo =
      button( "Btn_ChangeVideo", QStringLiteral( "Change Video" ), &GameEditPanel::chooseVideo );

   Btn_RemovePicture = button( "Btn_RemovePicture", QStringLiteral( "Delete Picture" ),
                               &GameEditPanel::removePicture );
   Btn_RemoveVideo =
      button( "Btn_RemoveVideo", QStringLiteral( "Delete Video" ), &GameEditPanel::removeVideo );

   Btn_MoreInfos = new QPushButton( QStringLiteral( "More infos..." ), this );
   Btn_MoreInfos->setObjectName( QStringLiteral( "Btn_MoreInfos" ) );
   connect( Btn_MoreInfos, &QPushButton::clicked, this,
            [this] { emit moreInfosRequested( FSelection.value( 0, -1 ) ); } );

   Btn_DeleteGame =
      button( "Btn_DeleteGame", QStringLiteral( "Delete Game" ), &GameEditPanel::deleteGame );
   Btn_DeleteGame->setVisible( false );

   Btn_SaveChanges = new QPushButton( QStringLiteral( "Save Changes" ), this );
   Btn_SaveChanges->setObjectName( QStringLiteral( "Btn_SaveChanges" ) );
   Btn_SaveChanges->setEnabled( false );
   connect( Btn_SaveChanges, &QPushButton::clicked, this, &GameEditPanel::save );

   QGridLayout* media = new QGridLayout;
   media->addWidget( Tbs_Media, 0, 0, 1, 2 );
   media->setRowStretch( 0, 1 );
   media->addWidget( Btn_ChangeImage, 1, 0 );
   media->addWidget( Btn_RemovePicture, 1, 1 );
   media->addWidget( Btn_ChangeVideo, 2, 0 );
   media->addWidget( Btn_RemoveVideo, 2, 1 );
   media->addWidget( Btn_SetDefaultPicture, 3, 0 );
   media->addWidget( Btn_ChangeAll, 3, 1 );

   QHBoxLayout* top = new QHBoxLayout;
   top->addLayout( fields, 1 );
   top->addLayout( media );

   QHBoxLayout* bottom = new QHBoxLayout;
   bottom->addWidget( Btn_MoreInfos );
   bottom->addWidget( Btn_DeleteGame );
   bottom->addStretch( 1 );
   bottom->addWidget( Btn_SaveChanges );

   QLabel* description = new QLabel( QStringLiteral( "Description" ), this );
   description->setBuddy( Mmo_Description );

   QVBoxLayout* column = new QVBoxLayout( this );
   column->addLayout( top );
   column->addWidget( description );
   column->addWidget( Mmo_Description, 1 );
   column->addLayout( bottom );

   // Tab follows creation order by default, which is not screen order.
   const QList<QWidget*> tabOrder = {
      Edt_Name,        Edt_RomPath,       Edt_ReleaseDate, Edt_Genre,       Edt_Region,
      Edt_NbPlayers,   Edt_Rating,        Edt_Developer,   Edt_Publisher,   Cbx_KidGame,
      Cbx_Hidden,      Cbx_Favorite,      Tbs_Media,       Btn_PlayVideo,   mute,
      Btn_ChangeImage, Btn_RemovePicture, Btn_ChangeVideo, Btn_RemoveVideo, Btn_SetDefaultPicture,
      Btn_ChangeAll,   Mmo_Description,   Btn_MoreInfos,   Btn_DeleteGame,  Btn_SaveChanges
   };
   for ( qsizetype i = 1; i < tabOrder.size(); ++i )
      setTabOrder( tabOrder[i - 1], tabOrder[i] );
}

void GameEditPanel::setGamelist( Gamelist* aGamelist )
{
   FGamelist = aGamelist;
   FFieldRows->setRowVisible( Cbx_KidGame,
                              !aGamelist || ( aGamelist->storedFields() & gfKidGame ) );
   setSelection( {} );
}

void GameEditPanel::setSelection( const QVector<int>& aIndices )
{
   FSelection = aIndices;

   FIsLoading = true;
   setFields( {} );
   Edt_RomPath->clear();
   FPicture = QPixmap();
   Img_Game->clear();

   // One game shows what is stored; several start blank, so that every field
   // left alone stays as it is on each of them.
   if ( FGamelist && aIndices.size() == 1 )
      loadGame( aIndices.first() );

   FIsLoading = false;

   enableComponents();
   updateDirty();
}

void GameEditPanel::loadGame( int aIndex )
{
   if ( aIndex < 0 || aIndex >= FGamelist->count() )
      return;

   const Game& game = FGamelist->at( aIndex );
   setFields( gameFields( game ) );
   Edt_RomPath->setText( game.romPath );
   showPicture( aIndex );
}

void GameEditPanel::showPicture( int aIndex )
{
   const Game& game = FGamelist->at( aIndex );

   // No extension test: QPixmap sniffs the content, so the extension's case or
   // spelling (.PNG, .jpeg) does not matter.
   if ( game.missingImage || !FPicture.load( game.physicalImagePath ) ) {
      FPicture = QPixmap();
      Img_Game->setText( QStringLiteral( "No picture" ) );
      return;
   }

   scalePicture();
}

void GameEditPanel::scalePicture()
{
   if ( FPicture.isNull() )
      return;

   const QSize fit = Img_Game->contentsRect().size().expandedTo( Img_Game->minimumSize() );
   Img_Game->setPixmap( FPicture.scaled( fit, Qt::KeepAspectRatio, Qt::SmoothTransformation ) );
}

bool GameEditPanel::eventFilter( QObject* aWatched, QEvent* aEvent )
{
   if ( aWatched == Img_Game && aEvent->type() == QEvent::Resize )
      scalePicture();

   return QWidget::eventFilter( aWatched, aEvent );
}

void GameEditPanel::showEvent( QShowEvent* aEvent )
{
   QWidget::showEvent( aEvent );
   syncVideo();
}

void GameEditPanel::hideEvent( QHideEvent* aEvent )
{
   QWidget::hideEvent( aEvent );
   FPlayer->setSource( QUrl() );
}

void GameEditPanel::syncVideo()
{
   FPlayer->setSource( QUrl() );
   Lbl_VideoStatus->clear();

   if ( !isVisible() || Tbs_Media->currentIndex() != Cst_VideoTab || !FGamelist ||
        FSelection.size() != 1 )
      return;

   const Game& game = FGamelist->at( FSelection.first() );
   if ( game.missingVideo )
      return;

   FPlayer->setSource( QUrl::fromLocalFile( game.physicalVideoPath ) );
   if ( FAutoplay )
      FPlayer->play();
   else
      FPlayer->pause();  // shows the first frame instead of starting
}

// The Video tab is only there for a game that has one. The user's choice of tab
// is remembered, so browsing a list on the Video tab stays on it.
void GameEditPanel::updateVideoTab( bool aHasVideo )
{
   FSyncingTabs = true;
   Tbs_Media->setTabEnabled( Cst_VideoTab, aHasVideo );
   Tbs_Media->setCurrentIndex( aHasVideo && FPreferVideo ? Cst_VideoTab : Cst_ImageTab );
   FSyncingTabs = false;

   syncVideo();
}

GameFields GameEditPanel::fields() const
{
   GameFields fields;
   fields.name = Edt_Name->text();
   fields.genre = Edt_Genre->text();
   fields.rating = Edt_Rating->text();
   fields.players = Edt_NbPlayers->text();
   fields.developer = Edt_Developer->text();
   fields.publisher = Edt_Publisher->text();
   fields.releaseDate = Edt_ReleaseDate->text();
   fields.description = Mmo_Description->toPlainText();
   fields.region = Edt_Region->text();
   fields.kidGame = Cbx_KidGame->currentIndex();
   fields.hidden = Cbx_Hidden->currentIndex();
   fields.favorite = Cbx_Favorite->currentIndex();
   return fields;
}

void GameEditPanel::setFields( const GameFields& aFields )
{
   const bool wasLoading = FIsLoading;
   FIsLoading = true;

   Edt_Name->setText( aFields.name );
   Edt_Genre->setText( aFields.genre );
   Edt_Rating->setText( aFields.rating );
   Edt_NbPlayers->setText( aFields.players );
   Edt_Developer->setText( aFields.developer );
   Edt_Publisher->setText( aFields.publisher );
   Edt_ReleaseDate->setText( aFields.releaseDate );
   Mmo_Description->setPlainText( aFields.description );
   Edt_Region->setText( aFields.region );
   Cbx_KidGame->setCurrentIndex( aFields.kidGame );
   Cbx_Hidden->setCurrentIndex( aFields.hidden );
   Cbx_Favorite->setCurrentIndex( aFields.favorite );

   FIsLoading = wasLoading;
   updateDirty();
}

bool GameEditPanel::isDirty() const
{
   if ( !FGamelist || FSelection.isEmpty() )
      return false;

   if ( FSelection.size() > 1 )
      return filledFields( fields() ) != GameFieldSet();

   return changedFields( FGamelist->at( FSelection.first() ), fields() ) != GameFieldSet();
}

void GameEditPanel::updateDirty()
{
   if ( FIsLoading )
      return;

   const bool dirty = isDirty();
   Btn_SaveChanges->setEnabled( dirty );

   if ( dirty == FDirty )
      return;

   FDirty = dirty;
   emit dirtyChanged( FDirty );
}

void GameEditPanel::enableComponents()
{
   const bool any = FGamelist && !FSelection.isEmpty();
   const bool single = FGamelist && FSelection.size() == 1;

   // The eight text fields and the three flags edit every selected game at once; the
   // name and the ROM path are one game's own, so they are single-only.
   const QList<QWidget*> batchEditable = { Edt_Genre,       Edt_Region,      Edt_NbPlayers,
                                           Edt_Rating,      Edt_Developer,   Edt_Publisher,
                                           Edt_ReleaseDate, Mmo_Description, Cbx_KidGame,
                                           Cbx_Hidden,      Cbx_Favorite };
   for ( QWidget* widget : batchEditable )
      widget->setEnabled( any );

   Edt_Name->setEnabled( single );
   Edt_RomPath->setEnabled( single );
   Btn_MoreInfos->setEnabled( single );

   Btn_ChangeImage->setEnabled( single );
   Btn_SetDefaultPicture->setEnabled( single );
   Btn_ChangeVideo->setEnabled( single );
   Btn_DeleteGame->setEnabled( single );

   // Btn_ChangeAll is the system's, not the selection's. It is safe to leave enabled
   // because setDefaultImageForMissing only touches games that have no picture.
   Btn_ChangeAll->setEnabled( FGamelist != nullptr );

   const bool hasPicture = single && !FGamelist->at( FSelection.first() ).missingImage;
   const bool hasVideo = single && !FGamelist->at( FSelection.first() ).missingVideo;
   Btn_RemovePicture->setEnabled( hasPicture );
   Btn_RemoveVideo->setEnabled( hasVideo );
   updateVideoTab( hasVideo );
}

bool GameEditPanel::save()
{
   if ( !FGamelist || FSelection.isEmpty() )
      return true;

   const GameFields values = fields();

   // Which fields count is the only difference between a single and a batch save.
   const GameFieldSet which = FSelection.size() > 1
                                 ? filledFields( values )
                                 : changedFields( FGamelist->at( FSelection.first() ), values );
   if ( !which )
      return true;

   if ( const Result<> saved = FGamelist->setFields( FSelection, values, which ); !saved ) {
      QMessageBox::warning( this, QStringLiteral( "GameList Editor Qt" ), saved.error() );
      return false;
   }

   reload();
   return true;
}

void GameEditPanel::reload()
{
   // Reload before announcing: a date that would not parse has come back blank,
   // and the filter may now reject the game, which moves the selection.
   setSelection( FSelection );
   emit gamesChanged();
}

void GameEditPanel::setGodMode( bool aEnabled, bool aSkipPrompt )
{
   FGodMode = aEnabled;
   FSkipDeletePrompt = aEnabled && aSkipPrompt;
   Btn_DeleteGame->setVisible( aEnabled );
}

void GameEditPanel::deleteGame()
{
   if ( !FGodMode || !FGamelist || FSelection.size() != 1 )
      return;

   const int index = FSelection.first();
   bool deleteFiles = true;
   if ( !FSkipDeletePrompt ) {
      QMessageBox box( QMessageBox::Question, QStringLiteral( "GameList Editor Qt" ),
                       QStringLiteral( "Remove \"%1\" from the gamelist?\n"
                                       "You can also send its ROM and %2 to the trash "
                                       "(deleted where there is no trash), unless another game "
                                       "uses them." )
                          .arg( FGamelist->at( index ).name,
                                FGamelist->conventionalMedia()
                                   ? QStringLiteral( "all its media" )
                                   : QStringLiteral( "picture and video" ) ),
                       QMessageBox::NoButton, this );
      QPushButton* entryOnly =
         box.addButton( QStringLiteral( "Remove entry only" ), QMessageBox::ActionRole );
      QPushButton* withFiles = box.addButton( QStringLiteral( "Remove entry and delete files" ),
                                              QMessageBox::ActionRole );
      // Same role for all three: Qt then keeps this order, Cancel last, on every platform.
      QPushButton* cancel = box.addButton( QStringLiteral( "Cancel" ), QMessageBox::ActionRole );
      box.setDefaultButton( entryOnly );
      box.setEscapeButton( cancel );
      box.exec();

      if ( box.clickedButton() != entryOnly && box.clickedButton() != withFiles )
         return;
      deleteFiles = box.clickedButton() == withFiles;
   }

   FPlayer->setSource( QUrl() );  // let go of the file before it is deleted
   const Result<QStringList> removed = FGamelist->removeGame( index, deleteFiles );
   if ( !removed ) {
      QMessageBox::warning( this, QStringLiteral( "GameList Editor Qt" ), removed.error() );
      syncVideo();
      return;
   }

   if ( !removed.value().isEmpty() )
      QMessageBox::warning( this, QStringLiteral( "GameList Editor Qt" ),
                            QStringLiteral( "Removed from the gamelist, but could not delete:\n%1" )
                               .arg( removed.value().join( QLatin1Char( '\n' ) ) ) );

   // The edits were for a game that no longer exists, so they must not prompt.
   setSelection( {} );
   emit gameDeleted( index );
}

void GameEditPanel::report( const Result<>& aResult )
{
   if ( !aResult )
      QMessageBox::warning( this, QStringLiteral( "GameList Editor Qt" ), aResult.error() );

   reload();
}

void GameEditPanel::chooseImage()
{
   // Asked before the dialog, so a Cancel does not throw a picked file away.
   if ( !mayLeave() )
      return;

   const QString file =
      QFileDialog::getOpenFileName( this, QStringLiteral( "Choose a picture" ), QString(),
                                    QStringLiteral( "Images (*.png *.jpg *.jpeg *.webp)" ) );
   if ( file.isEmpty() )
      return;

   const int index = FSelection.value( 0, -1 );
   report( FGamelist->setImage( index, file ) );
}

void GameEditPanel::chooseVideo()
{
   if ( !mayLeave() )
      return;

   const QString file =
      QFileDialog::getOpenFileName( this, QStringLiteral( "Choose a video" ), QString(),
                                    QStringLiteral( "Videos (*.mp4)" ) );
   if ( file.isEmpty() )
      return;

   const int index = FSelection.value( 0, -1 );
   FPlayer->setSource( QUrl() );  // the new file replaces the one that is open
   report( FGamelist->setVideo( index, file ) );
}

void GameEditPanel::removePicture()
{
   const int index = FSelection.value( 0, -1 );
   if ( !confirmDelete( this, QStringLiteral( "picture" ) ) || !mayLeave() )
      return;

   report( FGamelist ? FGamelist->removeImage( index ) : Result<>() );
}

void GameEditPanel::removeVideo()
{
   const int index = FSelection.value( 0, -1 );
   if ( !confirmDelete( this, QStringLiteral( "video" ) ) || !mayLeave() )
      return;

   FPlayer->setSource( QUrl() );  // let go of the file before it is deleted
   report( FGamelist ? FGamelist->removeVideo( index ) : Result<>() );
}

void GameEditPanel::setDefaultPicture()
{
   const int index = FSelection.value( 0, -1 );
   if ( !mayLeave() )
      return;

   report( FGamelist->setImage( index, Cst_DefaultPicture ) );
}

void GameEditPanel::setDefaultPictureForAll()
{
   if ( !mayLeave() )
      return;

   const Result<int> changed = FGamelist->setDefaultImageForMissing( Cst_DefaultPicture );
   if ( !changed ) {
      report( changed );
      return;
   }

   QMessageBox::information( this, QStringLiteral( "GameList Editor Qt" ),
                             QStringLiteral(
                                "%1 game(s) had no picture and now have the default one." )
                                .arg( changed.value() ) );
   report( Result<>() );
}
