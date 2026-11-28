#include "F_Connect.h"

#include "Resources.h"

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
      QStringLiteral( "Choose Actions > Share this library on the other device, then enter what it shows." ), this );
   intro->setWordWrap( true );

   Edt_Host = new QLineEdit( this );
   Edt_Host->setObjectName( QStringLiteral( "Edt_Host" ) );
   Edt_Port = new QLineEdit( this );
   Edt_Port->setObjectName( QStringLiteral( "Edt_Port" ) );
   Edt_Port->setValidator( new QIntValidator( 1, 65535, Edt_Port ) );
   Edt_Code = new QLineEdit( this );
   Edt_Code->setObjectName( QStringLiteral( "Edt_Code" ) );
   Edt_Code->setMaxLength( 8 );

   QFormLayout* form = new QFormLayout;
   form->addRow( QStringLiteral( "Address" ), Edt_Host );
   form->addRow( QStringLiteral( "Port" ), Edt_Port );
   form->addRow( QStringLiteral( "Pairing code" ), Edt_Code );

   QDialogButtonBox* buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this );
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
