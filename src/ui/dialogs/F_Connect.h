#pragma once

#include "ShareDiscovery.h"

#include <QDialog>

class QComboBox;
class QLineEdit;

// Asks for the address, port and pairing code another instance shows in its share window.
class Frm_Connect : public QDialog
{
   Q_OBJECT

public:
   explicit Frm_Connect( QWidget* aParent = nullptr );

   // False if the user cancelled. The address and port are remembered; the code is not.
   bool Execute();

   QString host() const;
   quint16 port() const;
   QString code() const;

private:
   QLineEdit* Edt_Host = nullptr;
   QLineEdit* Edt_Port = nullptr;
   QLineEdit* Edt_Code = nullptr;
   QComboBox* Cbx_Found = nullptr;
   ShareFinder FFinder;
};
