#pragma once

#include "LaunchBoxDb.h"
#include "Result.h"

#include <QString>
#include <QVector>

#include <functional>

class Gamelist;

// Connects a LaunchBox library's games to the LaunchBox Games Database, which LaunchBox needs to
// download more media. The database is the copy LaunchBox keeps in the library's Metadata folder.

// What the search needs, copied from the Gamelist so that it can run on a worker.
struct DatabaseSearch
{
   struct Wanted
   {
      int index = -1;  // the game
      QString title;
      LaunchBoxQuery query;
   };

   QString folder;  // the library's Metadata
   QString platform;
   QVector<Wanted> games;  // those without a link
};

struct DatabaseLink
{
   int index = -1;  // the game
   QString id;
   QString text;       // the game and what was found, for a review list
   bool sure = false;  // false: only alike, or several games have the name
};

struct DatabaseLinks
{
   QVector<DatabaseLink> links;
   int notFound = 0;
};

// An Error when aList is not a LaunchBox library, which alone can store the link.
Result<DatabaseSearch> databaseSearch( const Gamelist& aList );

// aProgress gets how many games are done; returning false stops with an Error.
Result<DatabaseLinks> findDatabaseLinks( const DatabaseSearch& aSearch,
                                         const std::function<bool( int aDone )>& aProgress = {} );

// What a review list says above the links.
QString databaseLinkIntro( int aNotFound );

// What to say when there is nothing to review.
QString databaseLinkNothing( const DatabaseLinks& aFound );

// One save; nothing but the link changes. The value is how many games were linked.
Result<int> setDatabaseLinks( Gamelist& aList, const QVector<DatabaseLink>& aLinks );
