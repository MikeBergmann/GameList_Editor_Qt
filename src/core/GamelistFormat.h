#pragma once

#include "Game.h"
#include "Systems.h"

#include <QLatin1StringView>
#include <QVector>

// How one layout writes its games as XML: element names, value encodings, indentation.
struct GamelistFormat
{
   struct TextTag
   {
      QLatin1StringView tag;
      QString Game::*stored;

      // Unset: the editor reads the tag but never writes it.
      GameFieldSet field = {};
      QString GameFields::*value = nullptr;

      // Null: the file holds the text as the editor shows it.
      QString ( *toDisplay )( const QString& ) = nullptr;
      QString ( *toFile )( const QString& ) = nullptr;
   };

   struct FlagTag
   {
      QLatin1StringView tag;
      int Game::*stored;
      GameFieldSet field;
      int GameFields::*value;
   };

   // The elements for one picture or video. Only link is set where the others do not exist.
   struct MediaTag
   {
      QLatin1StringView link;
      QLatin1StringView thumb = {};
      QLatin1StringView downloaded = {};
      QLatin1StringView missing = {};
   };

   QLatin1StringView root;
   QLatin1StringView game;
   QLatin1StringView path;
   QLatin1StringView name;
   MediaTag image;
   MediaTag video;
   int indent;

   // Written in this order, so it is also the order of elements a game did not have yet.
   QVector<TextTag> texts;
   QVector<FlagTag> flags;
};

const GamelistFormat& gamelistFormat( SystemLayout aLayout );
