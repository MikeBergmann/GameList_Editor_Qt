#include "F_LinkMedia.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QVBoxLayout>

namespace {

QString kindName( bool aIsImage )
{
   return aIsImage ? QStringLiteral( "image" ) : QStringLiteral( "video" );
}

}  // namespace

Frm_LinkMedia::Frm_LinkMedia( QWidget* aParent ) : QDialog( aParent )
{
   resize( 560, 420 );

   Lbl_Intro = new QLabel( this );
   Lbl_Intro->setWordWrap( true );

   Chk_Strict =
      new QCheckBox( QStringLiteral(
                        "Also rename files ending in -image or -video (x-image.png \u2192 x.png)" ),
                     this );
   Chk_Strict->setVisible( false );

   Lst_Media = new QListWidget( this );
   Lst_Media->setObjectName( QStringLiteral( "Lst_Media" ) );

   QDialogButtonBox* buttons =
      new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this );
   connect( buttons, &QDialogButtonBox::accepted, this, &QDialog::accept );
   connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );

   QVBoxLayout* layout = new QVBoxLayout( this );
   layout->addWidget( Lbl_Intro );
   layout->addWidget( Chk_Strict );
   layout->addWidget( Lst_Media, 1 );
   layout->addWidget( buttons );
}

QVector<int> Frm_LinkMedia::review( const QString& aTitle, const QString& aIntro,
                                    const QVector<Row>& aRows )
{
   setWindowTitle( aTitle );
   Lbl_Intro->setText( aIntro );
   fill( aRows );

   if ( exec() != QDialog::Accepted )
      return {};

   QVector<int> chosen;
   for ( int row = 0; row < Lst_Media->count(); ++row ) {
      const QListWidgetItem* item = Lst_Media->item( row );
      if ( item->checkState() == Qt::Checked )
         chosen.append( item->data( Qt::UserRole ).toInt() );
   }
   return chosen;
}

void Frm_LinkMedia::fill( const QVector<Row>& aRows )
{
   Lst_Media->clear();
   for ( int row = 0; row < aRows.size(); ++row ) {
      QListWidgetItem* item = new QListWidgetItem( aRows.at( row ).text, Lst_Media );
      item->setData( Qt::UserRole, row );
      if ( aRows.at( row ).enabled ) {
         item->setFlags( item->flags() | Qt::ItemIsUserCheckable );
         item->setCheckState( aRows.at( row ).ticked ? Qt::Checked : Qt::Unchecked );
      } else {
         item->setFlags( item->flags() & ~( Qt::ItemIsEnabled | Qt::ItemIsSelectable ) );
         item->setCheckState( Qt::Unchecked );
      }
   }
}

QVector<MediaLink> Frm_LinkMedia::Execute( const Gamelist& aGamelist,
                                           const QVector<MediaLink>& aCandidates )
{
   const QDir systemDir( aGamelist.romDir() );

   QVector<Row> rows;
   for ( const MediaLink& link : aCandidates ) {
      rows.append(
         { QStringLiteral( "%1: %2 %3 %4" )
              .arg( aGamelist.at( link.index ).romName(), kindName( link.isImage ),
                    QString( QChar( 0x2192 ) ), systemDir.relativeFilePath( link.path ) ) } );
   }

   QVector<MediaLink> chosen;
   for ( const int row : review( QStringLiteral( "Link existing media" ),
                                 QStringLiteral( "Pictures and videos found for games that do not "
                                                 "link them. Untick what you do not want." ),
                                 rows ) )
      chosen.append( aCandidates.at( row ) );
   return chosen;
}

QVector<OversizedImage> Frm_LinkMedia::ExecuteShrink( const Gamelist& aGamelist, qint64 aMaxBytes,
                                                      const QVector<OversizedImage>& aCandidates )
{
   const QDir systemDir( aGamelist.romDir() );
   const QLocale locale;

   QVector<Row> rows;
   for ( const OversizedImage& image : aCandidates ) {
      rows.append(
         { QStringLiteral( "%1: %2 (%3)" )
              .arg( aGamelist.at( image.index ).romName(), systemDir.relativeFilePath( image.path ),
                    locale.formattedDataSize( image.size, 1,
                                              QLocale::DataSizeTraditionalFormat ) ) } );
   }

   QVector<OversizedImage> chosen;
   for ( const int row :
         review( QStringLiteral( "Shrink large pictures" ),
                 QStringLiteral( "Pictures over %1. They are re-encoded in place, in "
                                 "the same format, to just under that size. The "
                                 "originals are overwritten. Untick what you want "
                                 "left alone." )
                    .arg( locale.formattedDataSize( aMaxBytes, 1,
                                                    QLocale::DataSizeTraditionalFormat ) ),
                 rows ) )
      chosen.append( aCandidates.at( row ) );
   return chosen;
}

QVector<LaunchBoxEdit> Frm_LinkMedia::ExecuteLaunchBox( LaunchBoxTask aTask,
                                                        const LaunchBoxEdits& aFound )
{
   QVector<Row> rows;
   for ( const LaunchBoxEdit& edit : aFound.edits )
      rows.append( { edit.text, true, edit.sure } );

   QVector<LaunchBoxEdit> chosen;
   for ( const int row :
         review( launchBoxTaskTitle( aTask ), launchBoxTaskIntro( aTask, aFound.notFound ), rows ) )
      chosen.append( aFound.edits.at( row ) );
   return chosen;
}

QVector<MediaRename> Frm_LinkMedia::ExecuteRename( const Gamelist& aGamelist )
{
   const QDir systemDir( aGamelist.romDir() );

   QVector<MediaRename> candidates;
   const auto rows = [&]() {
      candidates = misnamedMedia( aGamelist, Chk_Strict->isChecked() );

      QVector<Row> result;
      for ( const MediaRename& rename : candidates ) {
         QString text =
            QStringLiteral( "%1: %2 %3 %4 %5" )
               .arg( aGamelist.at( rename.index ).romName(), kindName( rename.isImage ),
                     systemDir.relativeFilePath( rename.path ), QString( QChar( 0x2192 ) ),
                     QFileInfo( rename.newPath ).fileName() );
         if ( !rename.problem.isEmpty() )
            text += QStringLiteral( " (not renamed: %1)" ).arg( rename.problem );
         result.append( { text, rename.problem.isEmpty() } );
      }
      return result;
   };

   Chk_Strict->setChecked( false );
   Chk_Strict->setVisible( true );
   const QMetaObject::Connection toggled =
      connect( Chk_Strict, &QCheckBox::toggled, this, [&]() { fill( rows() ); } );

   QVector<MediaRename> chosen;
   for ( const int row : review( QStringLiteral( "Rename media after their ROM" ),
                                 QStringLiteral( "Pictures and videos whose file name is not their "
                                                 "ROM's. Untick what you do not want renamed." ),
                                 rows() ) )
      chosen.append( candidates.at( row ) );

   disconnect( toggled );
   return chosen;
}
