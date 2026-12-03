#include "ShareDiscovery.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QSysInfo>

namespace {

constexpr int Cst_AnnounceMs = 1000;
constexpr int Cst_ExpireMs = 4500;
constexpr int Cst_Magic = 1;
constexpr int Cst_MaxDatagram = 512;

}  // namespace

QString shareDisplayName()
{
   const QString host = QSysInfo::machineHostName();
   return host.isEmpty() || host.compare( QStringLiteral( "localhost" ), Qt::CaseInsensitive ) == 0
             ? QSysInfo::prettyProductName()
             : host;
}

ShareAnnouncer::ShareAnnouncer( QString aName, quint16 aSharePort, quint16 aDiscoveryPort,
                                QList<QHostAddress> aTargets, QObject* aParent )
   : QObject( aParent ), FDiscoveryPort( aDiscoveryPort ), FTargets( std::move( aTargets ) )
{
   const QJsonObject packet{ { QStringLiteral( "gle" ), Cst_Magic },
                             { QStringLiteral( "name" ), aName },
                             { QStringLiteral( "port" ), aSharePort } };
   FPacket = QJsonDocument( packet ).toJson( QJsonDocument::Compact );
   FTimer.setInterval( Cst_AnnounceMs );
   connect( &FTimer, &QTimer::timeout, this, &ShareAnnouncer::announce );
}

void ShareAnnouncer::start()
{
   announce();
   FTimer.start();
}

void ShareAnnouncer::announce()
{
   QList<QHostAddress> targets = FTargets;
   if ( targets.isEmpty() ) {
      for ( const QNetworkInterface& iface : QNetworkInterface::allInterfaces() ) {
         const auto flags = iface.flags();
         if ( !flags.testFlag( QNetworkInterface::IsUp ) ||
              !flags.testFlag( QNetworkInterface::IsRunning ) ||
              flags.testFlag( QNetworkInterface::IsLoopBack ) )
            continue;
         for ( const QNetworkAddressEntry& entry : iface.addressEntries() ) {
            if ( !entry.broadcast().isNull() )
               targets << entry.broadcast();
         }
      }
   }
   for ( const QHostAddress& target : std::as_const( targets ) )
      FSocket.writeDatagram( FPacket, target, FDiscoveryPort );
}

ShareFinder::ShareFinder( QObject* aParent ) : QObject( aParent )
{
   connect( &FSocket, &QUdpSocket::readyRead, this, &ShareFinder::readDatagrams );
   FPruneTimer.setInterval( Cst_AnnounceMs );
   connect( &FPruneTimer, &QTimer::timeout, this, &ShareFinder::prune );
}

Result<quint16> ShareFinder::start( quint16 aPort )
{
   stop();
   if ( !FSocket.bind( QHostAddress::AnyIPv4, aPort,
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint ) )
      return Error{ QStringLiteral( "Cannot listen for shares: %1" ).arg( FSocket.errorString() ) };
   FPruneTimer.start();
   return FSocket.localPort();
}

void ShareFinder::stop()
{
   FSocket.close();
   FPruneTimer.stop();
   if ( !FSeen.isEmpty() ) {
      FSeen.clear();
      emit changed();
   }
}

QVector<FoundShare> ShareFinder::shares() const
{
   QVector<FoundShare> found;
   for ( const Seen& seen : FSeen )
      found << seen.share;
   std::sort( found.begin(), found.end(), []( const FoundShare& aA, const FoundShare& aB ) {
      return aA.name != aB.name ? aA.name < aB.name : aA.host < aB.host;
   } );
   return found;
}

void ShareFinder::readDatagrams()
{
   bool changedNow = false;
   while ( FSocket.hasPendingDatagrams() ) {
      const QNetworkDatagram datagram = FSocket.receiveDatagram( Cst_MaxDatagram );
      const QJsonObject packet = QJsonDocument::fromJson( datagram.data() ).object();
      const int port = packet.value( QStringLiteral( "port" ) ).toInt();
      if ( packet.value( QStringLiteral( "gle" ) ).toInt() != Cst_Magic || port < 1 ||
           port > 65535 )
         continue;

      bool v4 = false;
      const quint32 ip = datagram.senderAddress().toIPv4Address( &v4 );
      if ( !v4 )
         continue;
      FoundShare share;
      share.host = QHostAddress( ip ).toString();
      share.port = static_cast<quint16>( port );
      share.name = packet.value( QStringLiteral( "name" ) ).toString().left( 64 );

      const QString key = share.host + QLatin1Char( ':' ) + QString::number( share.port );
      const auto known = FSeen.constFind( key );
      changedNow = changedNow || known == FSeen.constEnd() || known->share.name != share.name;
      FSeen.insert( key, Seen{ share, QDateTime::currentMSecsSinceEpoch() } );
   }
   if ( changedNow )
      emit changed();
}

void ShareFinder::prune()
{
   const qint64 limit = QDateTime::currentMSecsSinceEpoch() - Cst_ExpireMs;
   bool removed = false;
   for ( auto it = FSeen.begin(); it != FSeen.end(); ) {
      if ( it->at < limit ) {
         it = FSeen.erase( it );
         removed = true;
      } else {
         ++it;
      }
   }
   if ( removed )
      emit changed();
}
