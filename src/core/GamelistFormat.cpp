#include "GamelistFormat.h"

#include "Resources.h"

namespace {

const GamelistFormat& emulationStationFormat()
{
   static const GamelistFormat format{
      QLatin1StringView( "gameList" ),
      Cst_Game,
      Cst_Path,
      Cst_Name,
      Cst_ImageLink,
      Cst_VideoLink,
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

}  // namespace

const GamelistFormat& gamelistFormat( SystemLayout aLayout )
{
   switch ( aLayout ) {
      case SystemLayout::Legacy:
      case SystemLayout::Esde: break;
   }
   return emulationStationFormat();
}
