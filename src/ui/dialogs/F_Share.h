#pragma once

#include "Systems.h"

#include <QDialog>

// Shares the loaded library read-only with another instance for as long as it is open, and
// shows the address and pairing code to type there.
class Frm_Share : public QDialog
{
   Q_OBJECT

public:
   explicit Frm_Share( QWidget* aParent = nullptr );

   void Execute( const QVector<SystemEntry>& aSystems );
};
