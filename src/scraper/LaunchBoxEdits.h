#pragma once

#include "LaunchBoxDb.h"
#include "Result.h"

#include <QString>
#include <QVector>

#include <functional>

class Gamelist;

// Changes to a LaunchBox library, for review, from the LaunchBox Games Database: the copy
// LaunchBox keeps in the library's Metadata folder.

enum class LaunchBoxTask
{
   Link,   // the database id, which LaunchBox needs to download more media
   Genres  // LaunchBox's own genre names, the only ones it has pictures for
};

// What the search needs, copied from the Gamelist so that it can run on a worker.
struct LaunchBoxSearch
{
   struct Wanted
   {
      int index = -1;  // the game
      QString title;
      QString genre;
      QString databaseId;
      LaunchBoxQuery query;
   };

   LaunchBoxTask task = LaunchBoxTask::Link;
   QString folder;  // the library's Metadata
   QString platform;
   QVector<Wanted> games;  // those the task is for
};

struct LaunchBoxEdit
{
   int index = -1;  // the game
   QString value;
   QString text;       // the game and what changes, for a review list
   bool sure = false;  // false: only alike, or several games have the name
};

struct LaunchBoxEdits
{
   QVector<LaunchBoxEdit> edits;
   int notFound = 0;
};

// An Error when aList is not a LaunchBox library, which alone has these fields.
Result<LaunchBoxSearch> launchBoxSearch( const Gamelist& aList, LaunchBoxTask aTask );

// aProgress gets how many games are done; returning false stops with an Error.
Result<LaunchBoxEdits> findLaunchBoxEdits( const LaunchBoxSearch& aSearch,
                                           const std::function<bool( int aDone )>& aProgress = {} );

QString launchBoxTaskTitle( LaunchBoxTask aTask );

// What a review list says above the edits.
QString launchBoxTaskIntro( LaunchBoxTask aTask, int aNotFound );

// What to say when there is nothing to review.
QString launchBoxTaskNothing( LaunchBoxTask aTask, int aNotFound );

// One save; nothing but the task's field changes. The value is how many games changed.
Result<int> applyLaunchBoxEdits( Gamelist& aList, LaunchBoxTask aTask,
                                 const QVector<LaunchBoxEdit>& aEdits );
