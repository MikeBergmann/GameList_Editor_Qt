#include "F_Connect.h"

#include "Resources.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

Frm_Connect::Frm_Connect( QWidget* aParent ) : QDialog( aParent )
{
   setWindowTitle( QStringLiteral( "Sync from another device" ) );
   setMinimumWidth( 380 );

   QLabel* intro = new QLabel(
      QStringLiteral(
         "Choose Actions > Share this library on the other device, then enter what it shows." ),
      this );
   intro->setWordWrap( true );

   Edt_Host = new QLineEdit( this );
   Edt_Host->setObjectName( QStringLiteral( "Edt_Host" ) );
   Edt_Port = new QLineEdit( this );
   Edt_Port->setObjectName( QStringLiteral( "Edt_Port" ) );
   Edt_Port->setValidator( new QIntValidator( 1, 65535, Edt_Port ) );
   Edt_Code = new QLineEdit( this );
   Edt_Code->setObjectName( QStringLiteral( "Edt_Code" ) );
   Edt_Code->setMaxLength( 6 );
   Edt_Code->setValidator( new QIntValidator( 0, 999999, Edt_Code ) );

   Cbx_Found = new QComboBox( this );
   Cbx_Found->setObjectName( QStringLiteral( "Cbx_Found" ) );
   Cbx_Found->addItem( QStringLiteral( "(searching the network...)" ) );

   QFormLayout* form = new QFormLayout;
   form->addRow( QStringLiteral( "Found" ), Cbx_Found );
   form->addRow( QStringLiteral( "Address" ), Edt_Host );
   form->addRow( QStringLiteral( "Port" ), Edt_Port );
   form->addRow( QStringLiteral( "Pairing code" ), Edt_Code );

   QDialogButtonBox* buttons =
      new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this );
   QPushButton* connectButton = buttons->button( QDialogButtonBox::Ok );
   connectButton->setText( QStringLiteral( "Connect" ) );
   const auto update = [this, connectButton] {
      connectButton->setEnabled( !host().isEmpty() && port() != 0 && !code().isEmpty() );
   };
   connect( Edt_Host, &QLineEdit::textChanged, this, update );
   connect( Edt_Port, &QLineEdit::textChanged, this, update );
   connect( Edt_Code, &QLineEdit::textChanged, this, update );
   connect( buttons, &QDialogButtonBox::accepted, this, &QDialog::accept );
   connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );

   QVBoxLayout* layout = new QVBoxLayout( this );
   layout->addWidget( intro );
   layout->addLayout( form );
   layout->addWidget( buttons );

   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   Edt_Host->setText( settings.value( Cst_IniShareHost ).toString() );
   Edt_Port->setText( settings.value( Cst_IniSharePort ).toString() );
   update();

   connect( &FFinder, &ShareFinder::changed, this, [this] {
      const QVector<FoundShare> shares = FFinder.shares();
      Cbx_Found->clear();
      Cbx_Found->addItem( shares.isEmpty() ? QStringLiteral( "(searching the network...)" )
                                           : QStringLiteral( "(choose a device)" ) );
      for ( const FoundShare& share : shares ) {
         Cbx_Found->addItem(
            QStringLiteral( "%1 (%2:%3)" ).arg( share.name, share.host ).arg( share.port ),
            QStringList{ share.host, QString::number( share.port ) } );
      }
   } );
   connect( Cbx_Found, &QComboBox::activated, this, [this] {
      const QStringList address = Cbx_Found->currentData().toStringList();
      if ( address.size() != 2 )
         return;
      Edt_Host->setText( address.at( 0 ) );
      Edt_Port->setText( address.at( 1 ) );
      Edt_Code->setFocus();
   } );
   static_cast<void>( FFinder.start() );  // without it the address is typed
}

bool Frm_Connect::Execute()
{
   if ( exec() != QDialog::Accepted )
      return false;

   QSettings settings;
   settings.beginGroup( Cst_IniOptions );
   settings.setValue( Cst_IniShareHost, host() );
   settings.setValue( Cst_IniSharePort, Edt_Port->text() );
   return true;
}

QString Frm_Connect::host() const
{
   return Edt_Host->text().trimmed();
}

quint16 Frm_Connect::port() const
{
   return static_cast<quint16>( Edt_Port->text().toUInt() );
}

QString Frm_Connect::code() const
{
   return Edt_Code->text().trimmed().toUpper();
}
