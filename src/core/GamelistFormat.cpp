#include "GamelistFormat.h"

#include "Resources.h"

#include <QRegularExpression>

namespace {

const GamelistFormat& emulationStationFormat()
{
   static const GamelistFormat format{
      QLatin1StringView( "gameList" ),
      Cst_Game,
      Cst_Path,
      Cst_Name,
      { Cst_ImageLink },
      { Cst_VideoLink },
      3,
      {
         { Cst_Name, &Game::name, gfName, &GameFields::name },
         { Cst_Genre, &Game::genre, gfGenre, &GameFields::genre },
         { Cst_Rating, &Game::rating, gfRating, &GameFields::rating },
         { Cst_Players, &Game::players, gfPlayers, &GameFields::players },
         { Cst_Developer, &Game::developer, gfDeveloper, &GameFields::developer },
         { Cst_Publisher, &Game::publisher, gfPublisher, &GameFields::publisher },
         { Cst_Description, &Game::description, gfDescription, &GameFields::description },
         { Cst_Region, &Game::region, gfRegion, &GameFields::region },
         { Cst_ReleaseDate, &Game::releaseDate, gfReleaseDate, &GameFields::releaseDate,
           gamelistDateToDisplay, displayDateToGamelist },
         { Cst_Playcount, &Game::playcount },
         { Cst_LastPlayed, &Game::lastplayed },
      },
      {
         { Cst_KidGame, &Game::kidGame, gfKidGame, &GameFields::kidGame },
         { Cst_Hidden, &Game::hidden, gfHidden, &GameFields::hidden },
         { Cst_Favorite, &Game::favorite, gfFavorite, &GameFields::favorite },
      }
   };
   return format;
}

QString launchBoxDateToDisplay( const QString& aValue )
{
   return isoDateToDisplay( aValue.left( 10 ) );
}

// Limitation: LaunchBox has no partly known date, so a year becomes its first day.
QString displayDateToLaunchBox( const QString& aDate )
{
   return displayDateToDate( aDate ).toString( Qt::ISODate );
}

// 0 to 5 stars, where 0 is unrated; the editor has 0 to 1.
QString starsToRating( const QString& aStars )
{
   const double stars = aStars.toDouble();
   return stars > 0 ? QString::number( stars / 5 ) : QString();
}

QString ratingToStars( const QString& aRating )
{
   QString rating = aRating;
   rating.replace( QLatin1Char( ',' ), QLatin1Char( '.' ) );
   double value = rating.toDouble();
   // Older scrapers stored screenscraper.fr's 0 to 20 note as it came.
   if ( value > 1 )
      value = qMin( value / 20, 1.0 );
   return QString::number( value * 5 );
}

QString maxPlayersToDisplay( const QString& aValue )
{
   return aValue == QLatin1String( "0" ) ? QString() : aValue;
}

QString playersToMaxPlayers( const QString& aPlayers )
{
   static const QRegularExpression lastNumber( QStringLiteral( "(\\d+)\\D*$" ) );
   const QString players = lastNumber.match( aPlayers ).captured( 1 );
   return players.isEmpty() ? QStringLiteral( "0" ) : players;
}

// The device's local time, as <lastplayed> is; the offset is dropped.
QString launchBoxTimeToGamelist( const QString& aValue )
{
   return QDateTime::fromString( aValue.left( 19 ), Qt::ISODate )
      .toString( QStringLiteral( "yyyyMMdd'T'HHmmss" ) );
}

const GamelistFormat& launchBoxFormat()
{
   static const GamelistFormat format{
      QLatin1StringView( "LaunchBox" ),
      QLatin1StringView( "Game" ),
      QLatin1StringView( "ApplicationPath" ),
      QLatin1StringView( "Title" ),
      { QLatin1StringView( "AndroidBoxFrontFullPath" ),
        QLatin1StringView( "AndroidBoxFrontThumbPath" ),
        QLatin1StringView( "BoxFrontImageDownloaded" ),
        QLatin1StringView( "MissingBoxFrontImage" ) },
      { QLatin1StringView( "AndroidVideoPath" ),
        {},
        QLatin1StringView( "VideoDownloaded" ),
        QLatin1StringView( "MissingVideo" ) },
      2,
      {
         { QLatin1StringView( "Title" ), &Game::name, gfName, &GameFields::name },
         { QLatin1StringView( "Genre" ), &Game::genre, gfGenre, &GameFields::genre },
         // <Rating> is the age rating.
         { QLatin1StringView( "StarRatingFloat" ), &Game::rating, gfRating, &GameFields::rating,
           starsToRating, ratingToStars },
         { QLatin1StringView( "MaxPlayers" ), &Game::players, gfPlayers, &GameFields::players,
           maxPlayersToDisplay, playersToMaxPlayers },
         { QLatin1StringView( "Developer" ), &Game::developer, gfDeveloper,
           &GameFields::developer },
         { QLatin1StringView( "Publisher" ), &Game::publisher, gfPublisher,
           &GameFields::publisher },
         { QLatin1StringView( "Notes" ), &Game::description, gfDescription,
           &GameFields::description },
         { QLatin1StringView( "Region" ), &Game::region, gfRegion, &GameFields::region },
         { QLatin1StringView( "ReleaseDate" ), &Game::releaseDate, gfReleaseDate,
           &GameFields::releaseDate, launchBoxDateToDisplay, displayDateToLaunchBox },
         { QLatin1StringView( "DatabaseID" ), &Game::databaseId, gfDatabaseId,
           &GameFields::databaseId },
         { QLatin1StringView( "PlayCount" ), &Game::playcount },
         { QLatin1StringView( "LastPlayedDate" ),
           &Game::lastplayed,
           {},
           nullptr,
           launchBoxTimeToGamelist },
      },
      {
         { QLatin1StringView( "Hide" ), &Game::hidden, gfHidden, &GameFields::hidden },
         { QLatin1StringView( "Favorite" ), &Game::favorite, gfFavorite, &GameFields::favorite },
      }
   };
   return format;
}

}  // namespace

const GamelistFormat& gamelistFormat( SystemLayout aLayout )
{
   switch ( aLayout ) {
      case SystemLayout::LaunchBox: return launchBoxFormat();
      case SystemLayout::Legacy:
      case SystemLayout::Esde: break;
   }
   return emulationStationFormat();
}
