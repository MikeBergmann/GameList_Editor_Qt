#pragma once

#include "Game.h"
#include "Systems.h"

#include <QString>
#include <QStringList>

#include <memory>

// Where one layout keeps a game's media and how it names new files. Reads the disk only:
// Gamelist writes the files and the document.
class MediaLayout
{
public:
   virtual ~MediaLayout() = default;

   // Whether the gamelist links to the media; otherwise the ROM's name finds it.
   virtual bool linked() const = 0;

   // Rereads the media folders, for a layout that looks files up there.
   virtual void scan() {}

   // Fills the physical media paths and the missing flags.
   virtual void resolve( Game& aGame ) const = 0;

   // New media follows the folder and the name style of the first game that has any.
   virtual void learnStyle( const Game& ) {}
   virtual QString folder( bool aIsImage ) const;

   // The path of media the game does not have. Empty when nothing says where it would be.
   virtual QString missingPath( const Game&, bool ) const { return {}; }

   // Where new media goes, aSuffix with its dot. A higher aAttempt gives another name, for
   // when a different game has the file; a layout that is not linked has only one.
   virtual QString newLink( const Game& aGame, bool aIsImage, const QString& aSuffix,
                            int aAttempt ) const = 0;

   // The extension a file with extension aSuffix is copied under. Empty: not usable as it is.
   virtual QString keptSuffix( bool, const QString& aSuffix ) const { return aSuffix; }

   // Games with the same non-empty key share all their media files.
   virtual QString sharedKey( const Game& ) const { return {}; }

   // Every media file under the game's name, for a layout that is not linked.
   virtual QStringList filesOf( const Game& ) const { return {}; }
};

std::unique_ptr<MediaLayout> makeMediaLayout( const SystemEntry& aSystem, const QString& aRomDir,
                                              bool aFoldsCase );

// The folder part of a link, with its closing slash.
QString folderOf( const QString& aLink );

// The lowercase extension ES-DE looks for in its picture or video folders; empty when it
// does not read aSuffix.
QString esdeMediaSuffix( bool aIsImage, const QString& aSuffix );
