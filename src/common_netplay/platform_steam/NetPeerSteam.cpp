#include "NetPeerSteam.h"

#include "ProtocolDefinitions.h"

#include <cassert>
#include <limits>

NetPeerSteam::NetPeerSteam(HSteamNetConnection connection)
    : NetPeer()
    , connectionHandle(connection)
{
    player_id = 0;

    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    SteamNetConnectionInfo_t info;
    if (sockets && connectionHandle != k_HSteamNetConnection_Invalid
        && sockets->GetConnectionInfo(connectionHandle, &info)) {
        player_id = info.m_identityRemote.GetSteamID64();
    }
}

bool NetPeerSteam::send(const void* data, size_t length)
{
    if (connectionHandle == k_HSteamNetConnection_Invalid || !data || length == 0
        || length > static_cast<size_t>(std::numeric_limits<uint32_t>::max()))
        return false;

    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    return sockets && sockets->SendMessageToConnection(
        connectionHandle,
        data,
        static_cast<uint32>(length),
        k_nSteamNetworkingSend_UnreliableNoNagle,
        nullptr) == k_EResultOK;
}

bool NetPeerSteam::sendReliable(const void* data, size_t length)
{
    if (connectionHandle == k_HSteamNetConnection_Invalid || !data || length == 0
        || length > static_cast<size_t>(std::numeric_limits<uint32_t>::max()))
        return false;

    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    return sockets && sockets->SendMessageToConnection(
        connectionHandle,
        data,
        static_cast<uint32>(length),
        k_nSteamNetworkingSend_ReliableNoNagle,
        nullptr) == k_EResultOK;
}

void NetPeerSteam::disconnect()
{
    if (connectionHandle != k_HSteamNetConnection_Invalid) {
        ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
        if (sockets)
            sockets->CloseConnection(connectionHandle, 0, "client disconnected", false);
    }
}

uint32_t NetPeerSteam::addressHost()
{
    return CSteamID(player_id).GetAccountID();
}

uint16_t NetPeerSteam::addressPort()
{
    return NET_GAMEHOST_PORT;
}

std::string NetPeerSteam::addressAsString()
{
    return std::string("steam:") + std::to_string(player_id);
}

uint32_t NetPeerSteam::averageRTT() const
{
    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    if (!sockets || connectionHandle == k_HSteamNetConnection_Invalid)
        return 0;

    SteamNetConnectionRealTimeStatus_t status;
    if (sockets->GetConnectionRealTimeStatus(connectionHandle, &status, 0, nullptr) != k_EResultOK)
        return 0;

    return status.m_nPing > 0 ? static_cast<uint32_t>(status.m_nPing) : 0;
}

bool NetPeerSteam::operator==(const NetPeer& peer) const
{
    const NetPeerSteam* other = dynamic_cast<const NetPeerSteam*>(&peer);
    return other && connectionHandle == other->connectionHandle;
}

bool NetPeerSteam::operator==(const NetPeer* peer) const
{
    if (!peer)
        return false;

    const NetPeerSteam* other = dynamic_cast<const NetPeerSteam*>(peer);
    return other && connectionHandle == other->connectionHandle;
}
