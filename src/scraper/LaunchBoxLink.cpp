#include "LaunchBoxLink.h"

#include "Gamelist.h"
#include "LaunchBoxLibrary.h"

#include <QDir>
#include <QFileInfo>

namespace {

// Below this, the best candidate is mostly another game of the same series.
constexpr double Cst_WorthAsking = 0.8;

}  // namespace

Result<DatabaseSearch> databaseSearch( const Gamelist& aList )
{
   const SystemEntry& system = aList.system();
   if ( system.layout != SystemLayout::LaunchBox )
      return Error{ QStringLiteral( "Only a LaunchBox library can store this link. Open the "
                                    "LaunchBox folder, the one with Data and Images." ) };

   DatabaseSearch search;
   search.folder = QDir( system.mediaDir ).filePath( QStringLiteral( "Metadata" ) );
   search.platform = QLatin1String( systemInfo( system.kind ).lbName );
   if ( search.platform.isEmpty() )
      search.platform = system.folderName;
   for ( int i = 0; i < aList.count(); ++i ) {
      const Game& game = aList.at( i );
      if ( game.databaseId.isEmpty() )
         search.games.append(
            { i, game.name, { game.romNameWoExt(), game.name, game.region, {} } } );
   }
   return search;
}

Result<DatabaseLinks> findDatabaseLinks( const DatabaseSearch& aSearch,
                                         const std::function<bool( int )>& aProgress )
{
   DatabaseLinks found;
   if ( aSearch.games.isEmpty() )
      return found;

   const QDir folder( aSearch.folder );
   const QString metadata =
      folder.filePath( launchBoxFileName( aSearch.platform ) + QStringLiteral( ".xml" ) );
   if ( !QFileInfo::exists( metadata ) )
      return Error{ QStringLiteral( "LaunchBox has no database for %1: %2 is missing." )
                       .arg( aSearch.platform, metadata ) };

   LaunchBoxDb db;
   const Result<> loaded =
      db.loadDump( metadata, folder.filePath( QStringLiteral( "Files.xml" ) ),
                   folder.filePath( QStringLiteral( "Mame.xml" ) ), aSearch.platform,
                   [&] { return !aProgress || aProgress( 0 ); } );
   if ( !loaded )
      return loaded;

   int done = 0;
   for ( const DatabaseSearch::Wanted& game : aSearch.games ) {
      if ( aProgress && !aProgress( done++ ) )
         return Error{ QStringLiteral( "Canceled." ) };

      ScrapedInfo info;
      bool sure = false;
      if ( const Result<LaunchBoxMatch> match = db.find( game.query ) ) {
         info = match.value().info;
         sure = !match.value().ambiguous;
      } else {
         const QVector<LaunchBoxCandidate> alike = db.similar( game.title, 1 );
         if ( !alike.isEmpty() && alike.first().score >= Cst_WorthAsking )
            info = db.infoAt( alike.first().index, game.query );
      }
      if ( info.databaseId.isEmpty() ) {
         ++found.notFound;
         continue;
      }

      QString text =
         QStringLiteral( "%1 %2 %3" ).arg( game.title, QString( QChar( 0x2192 ) ), info.name );
      if ( !info.releaseDate.isEmpty() )
         text += QStringLiteral( " (%1)" ).arg( info.releaseDate.right( 4 ) );
      if ( !sure )
         text += QStringLiteral( " - please check" );
      found.links.append( { game.index, info.databaseId, text, sure } );
   }
   return found;
}

QString databaseLinkIntro( int aNotFound )
{
   QString text = QStringLiteral(
      "Games found in LaunchBox's own database. With the link LaunchBox can download more media, "
      "such as logos. Only the link is written. Close LaunchBox first. Unsure matches are not "
      "ticked." );
   if ( aNotFound > 0 )
      text += QStringLiteral( " %1 game(s) were not found." ).arg( aNotFound );
   return text;
}

QString databaseLinkNothing( const DatabaseLinks& aFound )
{
   return aFound.notFound == 0
             ? QStringLiteral( "Every game is already linked." )
             : QStringLiteral( "None of the %1 game(s) without a link was found." )
                  .arg( aFound.notFound );
}

Result<int> setDatabaseLinks( Gamelist& aList, const QVector<DatabaseLink>& aLinks )
{
   QVector<FieldUpdate> updates;
   for ( const DatabaseLink& link : aLinks ) {
      GameFields values;
      values.databaseId = link.id;
      updates.append( { link.index, values, gfDatabaseId } );
   }
   if ( updates.isEmpty() )
      return 0;
   if ( const Result<> saved = aList.setFields( updates ); !saved )
      return saved;
   return static_cast<int>( updates.size() );
}
