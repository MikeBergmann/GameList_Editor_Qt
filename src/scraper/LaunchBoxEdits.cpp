#include "LaunchBoxEdits.h"

#include "Gamelist.h"
#include "LaunchBoxLibrary.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace {

// Below this, the best candidate is mostly another game of the same series.
constexpr double Cst_WorthAsking = 0.8;

const QString& arrow()
{
   static const QString text = QStringLiteral( " %1 " ).arg( QChar( 0x2192 ) );
   return text;
}

// An edit without a value when nothing was found.
LaunchBoxEdit linkOf( const LaunchBoxDb& aDb, const LaunchBoxSearch::Wanted& aGame )
{
   ScrapedInfo info;
   bool sure = false;
   if ( const Result<LaunchBoxMatch> match = aDb.find( aGame.query ) ) {
      info = match.value().info;
      sure = !match.value().ambiguous;
   } else {
      const QVector<LaunchBoxCandidate> alike = aDb.similar( aGame.title, 1 );
      if ( !alike.isEmpty() && alike.first().score >= Cst_WorthAsking )
         info = aDb.infoAt( alike.first().index, aGame.query );
   }

   QString text = aGame.title + arrow() + info.name;
   if ( !info.releaseDate.isEmpty() )
      text += QStringLiteral( " (%1)" ).arg( info.releaseDate.right( 4 ) );
   if ( !sure )
      text += QStringLiteral( " - please check" );
   return { aGame.index, info.databaseId, text, sure };
}

LaunchBoxEdit genresOf( const LaunchBoxDb& aDb, const LaunchBoxSearch::Wanted& aGame )
{
   QString genres = launchBoxGenres( aDb.genresOf( aGame.databaseId ) );
   if ( genres.isEmpty() )
      genres = launchBoxGenres( aGame.genre );
   return { aGame.index, genres,
            QStringLiteral( "%1: %2" ).arg( aGame.title, aGame.genre ) + arrow() + genres, true };
}

}  // namespace

Result<LaunchBoxSearch> launchBoxSearch( const Gamelist& aList, LaunchBoxTask aTask )
{
   const SystemEntry& system = aList.system();
   if ( system.layout != SystemLayout::LaunchBox )
      return Error{ QStringLiteral( "This works only in a LaunchBox library. Open the LaunchBox "
                                    "folder, the one with Data and Images." ) };

   LaunchBoxSearch search;
   search.task = aTask;
   search.folder = QDir( system.mediaDir ).filePath( QStringLiteral( "Metadata" ) );
   search.platform = QLatin1String( systemInfo( system.kind ).lbName );
   if ( search.platform.isEmpty() )
      search.platform = system.folderName;
   for ( int i = 0; i < aList.count(); ++i ) {
      const Game& game = aList.at( i );
      const bool wanted = aTask == LaunchBoxTask::Link
                             ? game.databaseId.isEmpty()
                             : !game.genre.isEmpty() && launchBoxGenres( game.genre ) != game.genre;
      if ( wanted )
         search.games.append( { i,
                                game.name,
                                game.genre,
                                game.databaseId,
                                { game.romNameWoExt(), game.name, game.region, {} } } );
   }
   return search;
}

Result<LaunchBoxEdits> findLaunchBoxEdits( const LaunchBoxSearch& aSearch,
                                           const std::function<bool( int )>& aProgress )
{
   LaunchBoxEdits found;
   const bool linking = aSearch.task == LaunchBoxTask::Link;
   const QDir folder( aSearch.folder );
   const QString metadata =
      folder.filePath( launchBoxFileName( aSearch.platform ) + QStringLiteral( ".xml" ) );
   const bool hasDatabase = QFileInfo::exists( metadata );
   const bool needsDatabase =
      std::any_of( aSearch.games.cbegin(), aSearch.games.cend(),
                   [&]( const LaunchBoxSearch::Wanted& aGame ) {
                      return linking || ( hasDatabase && !aGame.databaseId.isEmpty() );
                   } );
   if ( needsDatabase && !hasDatabase )
      return Error{ QStringLiteral( "LaunchBox has no database for %1: %2 is missing." )
                       .arg( aSearch.platform, metadata ) };

   LaunchBoxDb db;
   if ( needsDatabase ) {
      const Result<> loaded =
         db.loadDump( metadata, folder.filePath( QStringLiteral( "Files.xml" ) ),
                      folder.filePath( QStringLiteral( "Mame.xml" ) ), aSearch.platform,
                      [&] { return !aProgress || aProgress( 0 ); } );
      if ( !loaded )
         return loaded;
   }

   int done = 0;
   for ( const LaunchBoxSearch::Wanted& game : aSearch.games ) {
      if ( aProgress && !aProgress( done++ ) )
         return Error{ QStringLiteral( "Canceled." ) };
      const LaunchBoxEdit edit = linking ? linkOf( db, game ) : genresOf( db, game );
      if ( edit.value.isEmpty() )
         ++found.notFound;
      else
         found.edits.append( edit );
   }
   return found;
}

QString launchBoxTaskTitle( LaunchBoxTask aTask )
{
   return aTask == LaunchBoxTask::Link ? QStringLiteral( "Link to LaunchBox database" )
                                       : QStringLiteral( "Use LaunchBox genres" );
}

QString launchBoxTaskIntro( LaunchBoxTask aTask, int aNotFound )
{
   const bool linking = aTask == LaunchBoxTask::Link;
   QString text =
      linking ? QStringLiteral(
                   "Games found in LaunchBox's own database. With the link LaunchBox can download "
                   "more media, such as logos. Only the link is written. Close LaunchBox first. "
                   "Unsure matches are not ticked." )
              : QStringLiteral(
                   "Genres LaunchBox has no picture for, and its own names for them: from its "
                   "database when the game is linked, else from the text. Only the genre is "
                   "written. Close LaunchBox first." );
   if ( aNotFound > 0 )
      text += ( linking ? QStringLiteral( " %1 game(s) were not found." )
                        : QStringLiteral( " %1 game(s) have a genre it does not know." ) )
                 .arg( aNotFound );
   return text;
}

QString launchBoxTaskNothing( LaunchBoxTask aTask, int aNotFound )
{
   if ( aTask == LaunchBoxTask::Link )
      return aNotFound == 0 ? QStringLiteral( "Every game is already linked." )
                            : QStringLiteral( "None of the %1 game(s) without a link was found." )
                                 .arg( aNotFound );
   return aNotFound == 0
             ? QStringLiteral( "Every genre is already one of LaunchBox's." )
             : QStringLiteral( "%1 game(s) have a genre LaunchBox does not know; the others are "
                               "fine." )
                  .arg( aNotFound );
}

Result<int> applyLaunchBoxEdits( Gamelist& aList, LaunchBoxTask aTask,
                                 const QVector<LaunchBoxEdit>& aEdits )
{
   const bool linking = aTask == LaunchBoxTask::Link;
   QVector<FieldUpdate> updates;
   for ( const LaunchBoxEdit& edit : aEdits ) {
      GameFields values;
      ( linking ? values.databaseId : values.genre ) = edit.value;
      updates.append( { edit.index, values, linking ? gfDatabaseId : gfGenre } );
   }
   if ( updates.isEmpty() )
      return 0;
   if ( const Result<> saved = aList.setFields( updates ); !saved )
      return saved;
   return static_cast<int>( updates.size() );
}
