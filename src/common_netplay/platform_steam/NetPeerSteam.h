#ifndef NETWORK_PEER_STEAM_H
#define NETWORK_PEER_STEAM_H

#include "NetworkInterface.h"

#include <steam/steam_api.h>
#include <steam/isteamnetworkingsockets.h>

#include <cstddef>
#include <stdint.h>
#include <string>

// NetPeer adapter for a Steam Networking Sockets connection.
// SteamID64 is used as the stable peer identity. The legacy address methods
// remain available for diagnostics and for code shared with the ENet backend.
class NetPeerSteam : public NetPeer
{
public:
    explicit NetPeerSteam(HSteamNetConnection connection);
    ~NetPeerSteam() override = default;

    bool send(const void*, size_t) override;
    bool sendReliable(const void*, size_t) override;
    void disconnect() override;

    uint32_t addressHost() override;
    uint16_t addressPort() override;
    std::string addressAsString() override;

    uint32_t averageRTT() const override;

    bool operator==(const NetPeer&) const override;
    bool operator==(const NetPeer*) const override;

    HSteamNetConnection connection() const { return connectionHandle; }

private:
    HSteamNetConnection connectionHandle;
};

#endif // NETWORK_PEER_STEAM_H
