#pragma once

#include "Sync.h"

// "snes", or "snes -> snes2" when the target folder is named differently.
QString syncSystemName( const SystemPlan& aSystem );

QString syncSize( qint64 aBytes );

// What one system's plan would do, game by game, as plain text for a details view.
QString syncDetails( const SystemPlan& aSystem );
