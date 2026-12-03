#include "F_Share.h"

#include "ShareDiscovery.h"
#include "ShareServer.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

QStringList localAddresses()
{
   QStringList addresses;
   for ( const QHostAddress& address : QNetworkInterface::allAddresses() ) {
      if ( address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback() )
         addresses << address.toString();
   }
   return addresses;
}

}  // namespace

Frm_Share::Frm_Share( QWidget* aParent ) : QDialog( aParent )
{
   setWindowTitle( QStringLiteral( "Share this library" ) );
   setMinimumWidth( 440 );
}

void Frm_Share::Execute( const QVector<SystemEntry>& aSystems )
{
   ShareServer server( aSystems, this );
   const Result<quint16> port = server.start();
   if ( !port ) {
      QMessageBox::warning( this, QStringLiteral( "GameList Editor Qt" ), port.error() );
      return;
   }

   const QStringList addresses = localAddresses();
   ShareAnnouncer announcer( shareDisplayName(), port.value() );
   announcer.start();
   QLabel* where =
      new QLabel( QStringLiteral( "<b>Address:</b> %1<br><b>Port:</b> %2<br><b>Pairing code:</b> "
                                  "<span style='font-size:18pt'>%3</span>" )
                     .arg( addresses.isEmpty() ? QStringLiteral( "(no network found)" )
                                               : addresses.join( QStringLiteral( ", " ) ) )
                     .arg( port.value() )
                     .arg( server.pairingCode() ),
                  this );
   where->setTextInteractionFlags( Qt::TextSelectableByMouse );

   QLabel* note = new QLabel(
      QStringLiteral(
         "On the other device choose Actions > Sync from another device and enter these. "
         "It only reads: nothing here is changed.\n\n"
         "Nothing is encrypted, so use a network you trust. Leave this window open "
         "while it syncs and do not edit this library meanwhile. Closing it stops sharing." ),
      this );
   note->setWordWrap( true );

   QLabel* status = new QLabel( QStringLiteral( "Sharing..." ), this );
   status->setObjectName( QStringLiteral( "Lbl_ShareStatus" ) );
   connect( &server, &ShareServer::locked, this, [status, &announcer] {
      announcer.stop();
      status->setText(
         QStringLiteral( "Too many wrong codes: sharing has stopped. Close this window "
                         "and share again for a new code." ) );
   } );

   QDialogButtonBox* buttons = new QDialogButtonBox( QDialogButtonBox::Close, this );
   buttons->button( QDialogButtonBox::Close )->setText( QStringLiteral( "Stop sharing" ) );
   connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );

   QVBoxLayout* layout = new QVBoxLayout( this );
   layout->addWidget( where );
   layout->addWidget( note );
   layout->addWidget( status );
   layout->addWidget( buttons );

   exec();
   server.stop();
}
