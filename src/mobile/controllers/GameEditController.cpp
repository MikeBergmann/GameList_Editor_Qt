#include "GameEditController.h"

#include "GamesController.h"
#include "LibraryController.h"
#include "MediaOps.h"
#include "PathUtil.h"
#include "Worker.h"

#include <QDesktopServices>
#include <QThread>
#include <QUrl>

#include <memory>
#include <optional>

namespace {

struct Field
{
   const char* key;
   QString GameFields::*text;
   int GameFields::*flag;
};

const Field Cst_Fields[] = {
   { "name", &GameFields::name, nullptr },
   { "genre", &GameFields::genre, nullptr },
   { "rating", &GameFields::rating, nullptr },
   { "players", &GameFields::players, nullptr },
   { "developer", &GameFields::developer, nullptr },
   { "publisher", &GameFields::publisher, nullptr },
   { "releaseDate", &GameFields::releaseDate, nullptr },
   { "description", &GameFields::description, nullptr },
   { "region", &GameFields::region, nullptr },
   { "kidGame", nullptr, &GameFields::kidGame },
   { "hidden", nullptr, &GameFields::hidden },
   { "favorite", nullptr, &GameFields::favorite },
};

}  // namespace

GameEditController::GameEditController( LibraryController* aLibrary, GamesController* aGames,
                                        QObject* aParent )
   : QObject( aParent ), FLibrary( aLibrary ), FGames( aGames )
{
   connect( FGames, &GamesController::currentChanged, this, [this] { load( FGames->current() ); } );
}

const Game* GameEditController::game() const
{
   const Gamelist* list = FLibrary->gamelist();
   return list && FIndex >= 0 && FIndex < list->count() ? &list->at( FIndex ) : nullptr;
}

QVariantMap GameEditController::values() const
{
   const Game* current = game();
   if ( !current )
      return {};

   QVariantMap result{ { QStringLiteral( "romPath" ), current->romPath } };
   for ( const Field& field : Cst_Fields )
      result.insert( QLatin1String( field.key ), field.text ? QVariant( FFields.*field.text )
                                                            : QVariant( FFields.*field.flag ) );
   return result;
}

bool GameEditController::hasKidGame() const
{
   const Gamelist* list = FLibrary->gamelist();
   return !list || ( list->storedFields() & gfKidGame );
}

bool GameEditController::isDirty() const
{
   const Game* current = game();
   return current && changedFields( *current, FFields );
}

QString GameEditController::imageSource() const
{
   const Game* current = game();
   if ( !current || current->missingImage )
      return {};

   QUrl url = QUrl::fromLocalFile( current->physicalImagePath );
   url.setQuery( QString::number( FMediaVersion ) );
   return url.toString();
}

bool GameEditController::hasVideo() const
{
   const Game* current = game();
   return current && !current->missingVideo;
}

QUrl GameEditController::videoSource() const
{
   const Game* current = game();
   return current && !current->missingVideo ? QUrl::fromLocalFile( current->physicalVideoPath )
                                            : QUrl();
}

QString GameEditController::videoCodec() const
{
   const Game* current = game();
   return current && !current->missingVideo ? videoCodecName( current->physicalVideoPath )
                                            : QString();
}

bool GameEditController::openVideoExternally() const
{
   const QUrl url = videoSource();
   if ( url.isEmpty() )
      return false;
   return FOpener ? FOpener( url.toLocalFile() ) : QDesktopServices::openUrl( url );
}

GameEditController::~GameEditController()
{
   FCancel = true;
   if ( FHashThread )
      FHashThread->wait();
   if ( FFileThread )
      FFileThread->wait();
}

QVariantMap GameEditController::info() const
{
   const Game* current = game();
   if ( !current )
      return {};

   const auto file = []( const QString& aPath, bool aMissing ) {
      return aMissing && !aPath.isEmpty() ? aPath + QStringLiteral( " (missing)" ) : aPath;
   };
   return {
      { QStringLiteral( "gamelist" ), FLibrary->gamelist()->system().gamelistPath },
      { QStringLiteral( "rom" ), file( current->physicalRomPath, current->isOrphan ) },
      { QStringLiteral( "image" ), file( current->physicalImagePath, current->missingImage ) },
      { QStringLiteral( "video" ), file( current->physicalVideoPath, current->missingVideo ) },
      { QStringLiteral( "playcount" ), current->playcount },
      { QStringLiteral( "lastPlayed" ), gamelistDateTimeToDisplay( current->lastplayed ) },
      { QStringLiteral( "crc32" ), current->crc32 },
      { QStringLiteral( "md5" ), current->md5 },
      { QStringLiteral( "sha1" ), current->sha1 },
   };
}

void GameEditController::computeHashes()
{
   const Game* current = game();
   if ( FHashThread || !current || current->isOrphan )
      return;

   // A large disc image would run into Android's ~5 s ANR limit on the UI thread.
   const int index = FIndex;
   const QString path = current->physicalRomPath;
   const auto hashes = std::make_shared<std::optional<FileHashes>>();
   const auto keepGoing = [this] { return !FCancel.load(); };
   FCancel = false;
   FHashThread = runOnWorker(
      this, [path, hashes, keepGoing] { *hashes = fileHashes( path, keepGoing ); },
      [this, index, path, hashes] {
         FHashThread = nullptr;
         if ( Gamelist* list = FLibrary->gamelist(); list && *hashes )
            list->setMissingHashes( index, path, **hashes );
         emit infoChanged();
      } );
   emit infoChanged();
}

void GameEditController::setField( const QString& aKey, const QVariant& aValue )
{
   if ( !game() )
      return;

   for ( const Field& field : Cst_Fields ) {
      if ( aKey != QLatin1String( field.key ) )
         continue;

      if ( field.text )
         FFields.*field.text = aValue.toString();
      else
         FFields.*field.flag = aValue.toInt();

      emit valuesChanged();
      emit dirtyChanged();
      return;
   }
}

bool GameEditController::save()
{
   Gamelist* list = FLibrary->gamelist();
   const Game* current = game();
   if ( !list || !current )
      return false;

   const GameFieldSet which = changedFields( *current, FFields );
   if ( which ) {
      if ( const Result<> saved = list->setFields( { FIndex }, FFields, which ); !saved ) {
         setError( saved.error() );
         return false;
      }
      FGames->refresh();
   }

   // A date that would not parse comes back blank, so show what was stored.
   revert();
   return true;
}

void GameEditController::revert()
{
   load( FIndex );
}

bool GameEditController::removeImage()
{
   Gamelist* list = FLibrary->gamelist();
   return list && game() && finishMedia( list->removeImage( FIndex ) );
}

bool GameEditController::removeVideo()
{
   Gamelist* list = FLibrary->gamelist();
   return list && game() && finishMedia( list->removeVideo( FIndex ) );
}

bool GameEditController::changeImage( const QString& aPath )
{
   Gamelist* list = FLibrary->gamelist();
   return list && game() && finishMedia( list->setImage( FIndex, aPath ) );
}

bool GameEditController::changeVideo( const QString& aPath )
{
   Gamelist* list = FLibrary->gamelist();
   if ( FFileThread || !list || !game() )
      return false;

   // ponytail: an indeterminate bar; real progress needs a chunked copy in stageAndSwap.
   const int index = FIndex;
   const auto result = std::make_shared<Result<>>();
   FBusyText = QStringLiteral( "Copying video..." );
   FFileThread = runOnWorker(
      this, [list, index, aPath, result] { *result = list->setVideo( index, aPath ); },
      [this, result] {
         FFileThread = nullptr;
         finishMedia( *result );
         emit busyChanged();
      } );
   emit busyChanged();
   return true;
}

bool GameEditController::deleteGame( bool aDeleteFiles )
{
   Gamelist* list = FLibrary->gamelist();
   if ( FFileThread || !list || !game() )
      return false;

   // The entry goes on this thread; the worker only gets the paths, never the Gamelist.
   const Result<QStringList> files =
      aDeleteFiles ? list->detachGame( FIndex ) : list->removeGame( FIndex, false );
   if ( !files ) {
      setError( files.error() );
      return false;
   }

   FGames->removed();
   setError( {} );
   if ( files.value().isEmpty() ) {
      emit gameDeleted();
      return true;
   }

   const auto stuck = std::make_shared<QStringList>();
   FBusyText = QStringLiteral( "Deleting files..." );
   FFileThread = runOnWorker(
      this, [paths = files.value(), stuck] { *stuck = discardFiles( paths ); },
      [this, stuck] {
         FFileThread = nullptr;
         if ( !stuck->isEmpty() )
            setError( QStringLiteral( "Removed from the gamelist, but could not delete:\n%1" )
                         .arg( stuck->join( QLatin1Char( '\n' ) ) ) );
         emit busyChanged();
         emit gameDeleted();
      } );
   emit busyChanged();
   return true;
}

bool GameEditController::finishMedia( const Result<>& aResult )
{
   if ( !aResult ) {
      setError( aResult.error() );
      return false;
   }

   setError( {} );
   ++FMediaVersion;
   FGames->refresh();
   emit mediaChanged();
   emit infoChanged();
   return true;
}

void GameEditController::load( int aIndex )
{
   FIndex = aIndex;
   FFields = game() ? gameFields( *game() ) : GameFields();
   FError.clear();
   ++FMediaVersion;

   emit valuesChanged();
   emit dirtyChanged();
   emit errorChanged();
   emit mediaChanged();
   emit infoChanged();
}

void GameEditController::setError( const QString& aError )
{
   FError = aError;
   emit errorChanged();
}
