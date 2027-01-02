#include "SyncText.h"

#include <QFileInfo>
#include <QLocale>

namespace {

// The names of the fields in aFields, in the editor's order.
QString fieldNames( GameFieldSet aFields )
{
   static const struct
   {
      GameField field;
      const char* name;
   } Cst_Names[] = { { gfName, "name" },
                     { gfGenre, "genre" },
                     { gfRating, "rating" },
                     { gfPlayers, "players" },
                     { gfDeveloper, "developer" },
                     { gfPublisher, "publisher" },
                     { gfReleaseDate, "release date" },
                     { gfDescription, "description" },
                     { gfRegion, "region" } };

   QStringList names;
   for ( const auto& entry : Cst_Names ) {
      if ( aFields.testFlag( entry.field ) )
         names << QLatin1String( entry.name );
   }
   return names.join( QStringLiteral( ", " ) );
}

QString gameLine( const SyncGame& aGame )
{
   QStringList parts;
   if ( aGame.fields )
      parts << QStringLiteral( "fields: %1" ).arg( fieldNames( aGame.fields ) );
   if ( !aGame.rom.files.isEmpty() )
      parts << QStringLiteral( "ROM: %1 file(s), %2" )
                  .arg( aGame.rom.files.size() )
                  .arg( syncSize( aGame.rom.bytes ) );
   if ( !aGame.imageSource.isEmpty() )
      parts << QStringLiteral( "cover: %1" ).arg( QFileInfo( aGame.imageSource ).fileName() );
   if ( !aGame.videoSource.isEmpty() )
      parts << QStringLiteral( "video: %1" ).arg( QFileInfo( aGame.videoSource ).fileName() );
   return QStringLiteral( "   %1%2" )
      .arg( aGame.name,
            parts.isEmpty()
               ? QString()
               : QStringLiteral( "  [%1]" ).arg( parts.join( QStringLiteral( "; " ) ) ) );
}

}  // namespace

QString syncSize( qint64 aBytes )
{
   return QLocale().formattedDataSize( aBytes, 1, QLocale::DataSizeTraditionalFormat );
}

QString syncSystemName( const SystemPlan& aSystem )
{
   const QString source = aSystem.pair.source.folderName;
   const QString target = aSystem.pair.target.folderName;
   return source == target || target.isEmpty()
             ? source
             : QStringLiteral( "%1 %2 %3" ).arg( source, QString( QChar( 0x2192 ) ), target );
}

QString syncDetails( const SystemPlan& aSystem )
{
   QStringList added;
   QStringList updated;
   for ( const SyncGame& game : aSystem.games )
      ( game.targetIndex < 0 ? added : updated ) << gameLine( game );

   const auto section = [&]( const QString& aTitle, const QStringList& aLines ) {
      return aLines.isEmpty() ? QString()
                              : QStringLiteral( "\n%1 (%2):\n%3\n" )
                                   .arg( aTitle )
                                   .arg( aLines.size() )
                                   .arg( aLines.join( QLatin1Char( '\n' ) ) );
   };
   const auto indented = []( const QStringList& aLines ) {
      QStringList result;
      for ( const QString& line : aLines )
         result << QStringLiteral( "   " ) + line;
      return result;
   };

   QString text =
      QStringLiteral( "%1\nTarget gamelist: %2%3\nROM files are %4.\n" )
         .arg( syncSystemName( aSystem ), aSystem.pair.target.gamelistPath,
               aSystem.createTarget ? QStringLiteral( " (will be created)" ) : QString(),
               aSystem.copyRoms ? QStringLiteral( "copied" )
               : aSystem.targetRomDir.isEmpty()
                  ? QStringLiteral( "not copied: the ROM folder is not reachable here" )
                  : QStringLiteral( "not copied: the ROM folder is shared" ) );
   text += section( QStringLiteral( "New games" ), added );
   text += section( QStringLiteral( "Updated games" ), updated );
   text += QStringLiteral( "\nUnchanged: %1\n" ).arg( aSystem.unchanged );
   text += section( QStringLiteral( "Only on the target, kept" ), indented( aSystem.targetOnly ) );
   text += section( QStringLiteral( "Problems" ), indented( aSystem.problems ) );
   return text;
}
