#pragma once

#include "Result.h"

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QTimer>
#include <QUdpSocket>
#include <QVector>

constexpr quint16 Cst_DiscoveryPort = 47820;

// A share heard on the local network.
struct FoundShare
{
   QString name;
   QString host;
   quint16 port = 0;
};

// Tells the local network that a share is listening, once a second, so the other side can pick
// it from a list instead of typing the address. The announcement carries no pairing code.
// Limitation: UDP broadcast reaches the local subnet only, and some routers or guest Wi-Fi block
// it; the address can still be typed. Upgrade: mDNS.
class ShareAnnouncer : public QObject
{
   Q_OBJECT

public:
   // aTargets empty: every broadcast address of the network interfaces that are up.
   ShareAnnouncer( QString aName, quint16 aSharePort, quint16 aDiscoveryPort = Cst_DiscoveryPort,
                   QList<QHostAddress> aTargets = {}, QObject* aParent = nullptr );

   void start();
   void stop() { FTimer.stop(); }

private:
   void announce();

   QUdpSocket FSocket;
   QTimer FTimer;
   QByteArray FPacket;
   quint16 FDiscoveryPort;
   QList<QHostAddress> FTargets;
};

// Listens for announcements; shares() holds those heard in the last few seconds.
class ShareFinder : public QObject
{
   Q_OBJECT

public:
   explicit ShareFinder( QObject* aParent = nullptr );

   // aPort 0 picks a free one (tests); returns the port bound.
   Result<quint16> start( quint16 aPort = Cst_DiscoveryPort );
   void stop();

   QVector<FoundShare> shares() const;

signals:
   void changed();

private:
   struct Seen
   {
      FoundShare share;
      qint64 at = 0;
   };

   void readDatagrams();
   void prune();

   QUdpSocket FSocket;
   QTimer FPruneTimer;
   QHash<QString, Seen> FSeen;
};

// The name this device announces: its host name, or the OS name when the host name is useless.
QString shareDisplayName();
