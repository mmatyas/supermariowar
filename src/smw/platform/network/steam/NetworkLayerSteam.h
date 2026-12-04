#ifndef NETWORK_LAYER_STEAM_H
#define NETWORK_LAYER_STEAM_H

#include "network/NetworkLayer.h"

#include <steam/steam_api.h>
#include <steam/isteamnetworkingsockets.h>
#include <steam/isteamfriends.h>
#include <steam/isteamuser.h>
#include <steam/isteamnetworkingutils.h>
#include <enet/enet.h>

#include <deque>
#include <set>
#include <stdint.h>
#include <string>

// Hybrid transport used by Steam-enabled clients:
// - the existing ENet lobby protocol remains unchanged at the transport level;
// - game-host connections use Steam Networking Sockets when the lobby server
//   supplied a SteamID64;
// - ordinary IP:port game-host connections still fall back to ENet.
class NetworkLayerSteam : public NetworkLayer
{
public:
    NetworkLayerSteam();
    ~NetworkLayerSteam() override;

    bool init();
    void cleanup();

    bool client_restart();
    void client_listen(NetworkEventHandler&);
    void client_shutdown();

    bool gamehost_restart();
    void gamehost_listen(NetworkEventHandler&);
    void gamehost_shutdown();

    bool connectToLobbyServer(const char* hostname, const uint16_t port);
    bool connectToForeignGameHost(const char* hostname, const uint16_t port);
    bool natPunch(uint32_t host, uint16_t port);

    static bool isActive();
    static bool canHostSteamPeers();
    static uint64_t localSteamID64();
    static std::string personaName();
    static void runCallbacks();

    // The rich-presence connect string is an existing lobby endpoint plus room ID,
    // not a raw SteamID: the lobby server still owns room membership and state.
    static void setJoinableRoom(bool joinable,
        const std::string& lobbyEndpoint = std::string(),
        uint32_t roomID = 0,
        const std::string& roomName = std::string());
    static bool takePendingJoin(std::string& connectString);

private:
    enum { STEAM_GAMEHOST_VPORT = 1 };

    struct SteamEvent {
        enum Type { Connected, Disconnected } type;
        HSteamNetConnection connection;
    };

    struct SteamRole {
        HSteamNetPollGroup pollGroup;
        std::set<HSteamNetConnection> connections;
        std::deque<SteamEvent> events;

        SteamRole()
            : pollGroup(k_HSteamNetPollGroup_Invalid)
        {}
    };

    ENetHost* localClientENet;
    ENetHost* localGamehostENet;
    ENetEvent lastClientENetEvent;
    ENetEvent lastGamehostENetEvent;

    SteamRole steamClient;
    SteamRole steamGamehost;
    HSteamListenSocket steamGamehostSocket;
    bool enetInitialized;
    bool steamInitialized;

    CCallbackManual<NetworkLayerSteam, GameRichPresenceJoinRequested_t> joinCallback;

    bool openENetConnection(ENetHost*, const char*, uint16_t);
    bool openSteamConnection(const char*, int virtualPort);
    void listenENet(ENetHost*, ENetEvent&, NetworkEventHandler&);
    void listenSteam(SteamRole&, NetworkEventHandler&);
    void shutdownSteamRole(SteamRole&);

    void onSteamConnectionStatusChanged(SteamNetConnectionStatusChangedCallback_t*);
    void onJoinRequested(GameRichPresenceJoinRequested_t*);
    static void steamConnectionStatusTrampoline(SteamNetConnectionStatusChangedCallback_t*);
};

#endif // NETWORK_LAYER_STEAM_H
