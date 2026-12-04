#include "NetworkLayerSteam.h"

#include "ProtocolDefinitions.h"
#include "platform_steam/NetPeerSteam.h"
#include "platform_enet/NetPeerENet.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

namespace {
NetworkLayerSteam* g_networkLayer = nullptr;
std::string g_pendingJoinRequest;
std::mutex g_connectionEventMutex;
std::vector<SteamNetConnectionStatusChangedCallback_t> g_pendingConnectionEvents;
}

NetworkLayerSteam::NetworkLayerSteam()
    : NetworkLayer()
    , localClientENet(nullptr)
    , localGamehostENet(nullptr)
    , steamGamehostSocket(k_HSteamListenSocket_Invalid)
    , enetInitialized(false)
    , steamInitialized(false)
{
    g_networkLayer = this;
}

NetworkLayerSteam::~NetworkLayerSteam()
{
    cleanup();
    if (g_networkLayer == this)
        g_networkLayer = nullptr;
}

bool NetworkLayerSteam::init()
{
    if (enet_initialize() != 0) {
        fprintf(stderr, "[error][net] Could not initialize ENet.\n");
        return false;
    }
    enetInitialized = true;

    // Steam is optional in this build. The normal ENet lobby remains usable
    // when the Steam client is not running or API initialization fails.
    if (!SteamAPI_Init()) {
        printf("[steam] Steam is unavailable; using ENet for all connections.\n");
        return true;
    }

    steamInitialized = true;
    SteamNetworkingUtils()->InitRelayNetworkAccess();
    SteamNetworkingUtils()->SetGlobalCallback_SteamNetConnectionStatusChanged(
        &NetworkLayerSteam::steamConnectionStatusTrampoline);
    joinCallback.Register(this, &NetworkLayerSteam::onJoinRequested);

    printf("[steam] Initialized as %s (SteamID64 %llu).\n",
        personaName().c_str(),
        static_cast<unsigned long long>(localSteamID64()));
    return true;
}

void NetworkLayerSteam::cleanup()
{
    client_shutdown();
    gamehost_shutdown();

    if (steamInitialized) {
        joinCallback.Unregister();
        SteamNetworkingUtils()->SetGlobalCallback_SteamNetConnectionStatusChanged(nullptr);
        SteamAPI_Shutdown();
        steamInitialized = false;
    }

    {
        std::lock_guard<std::mutex> lock(g_connectionEventMutex);
        g_pendingConnectionEvents.clear();
    }
    g_pendingJoinRequest.clear();

    if (enetInitialized) {
        enet_deinitialize();
        enetInitialized = false;
    }
}

bool NetworkLayerSteam::client_restart()
{
    client_shutdown();

    // The ENet client always handles lobby-server traffic.
    localClientENet = enet_host_create(nullptr, 2, 2, 0, 0);
    if (!localClientENet) {
        fprintf(stderr, "[error][net] Could not create ENet client host.\n");
        return false;
    }

    if (steamInitialized) {
        steamClient.pollGroup = SteamNetworkingSockets()->CreatePollGroup();
        if (steamClient.pollGroup == k_HSteamNetPollGroup_Invalid)
            fprintf(stderr, "[warning][steam] Could not create Steam client poll group.\n");
    }

    return true;
}

bool NetworkLayerSteam::gamehost_restart()
{
    gamehost_shutdown();

    bool enetReady = false;
    if (enetInitialized) {
        ENetAddress address;
        address.host = ENET_HOST_ANY;
        address.port = NET_GAMEHOST_PORT;
        localGamehostENet = enet_host_create(&address, 6, 2, 0, 0);
        if (localGamehostENet)
            enetReady = true;
        else
            fprintf(stderr, "[warning][net] Could not bind legacy ENet game-host port %u.\n", NET_GAMEHOST_PORT);
    }

    bool steamReady = false;
    if (steamInitialized) {
        steamGamehost.pollGroup = SteamNetworkingSockets()->CreatePollGroup();
        steamGamehostSocket = SteamNetworkingSockets()->CreateListenSocketP2P(
            STEAM_GAMEHOST_VPORT, 0, nullptr);
        steamReady = steamGamehost.pollGroup != k_HSteamNetPollGroup_Invalid
            && steamGamehostSocket != k_HSteamListenSocket_Invalid;

        if (!steamReady) {
            fprintf(stderr, "[warning][steam] Could not create the Steam game-host socket.\n");
            shutdownSteamRole(steamGamehost);
            if (steamGamehostSocket != k_HSteamListenSocket_Invalid)
                SteamNetworkingSockets()->CloseListenSocket(steamGamehostSocket);
            steamGamehostSocket = k_HSteamListenSocket_Invalid;
        }
    }

    return enetReady || steamReady;
}

void NetworkLayerSteam::client_shutdown()
{
    shutdownSteamRole(steamClient);
    if (localClientENet) {
        enet_host_destroy(localClientENet);
        localClientENet = nullptr;
    }
}

void NetworkLayerSteam::gamehost_shutdown()
{
    shutdownSteamRole(steamGamehost);

    if (steamInitialized && steamGamehostSocket != k_HSteamListenSocket_Invalid)
        SteamNetworkingSockets()->CloseListenSocket(steamGamehostSocket);
    steamGamehostSocket = k_HSteamListenSocket_Invalid;

    if (localGamehostENet) {
        enet_host_destroy(localGamehostENet);
        localGamehostENet = nullptr;
    }
}

void NetworkLayerSteam::shutdownSteamRole(SteamRole& role)
{
    if (steamInitialized) {
        ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
        for (HSteamNetConnection connection : role.connections)
            sockets->CloseConnection(connection, 0, "session ended", false);

        if (role.pollGroup != k_HSteamNetPollGroup_Invalid)
            sockets->DestroyPollGroup(role.pollGroup);
    }

    role.connections.clear();
    role.events.clear();
    role.pollGroup = k_HSteamNetPollGroup_Invalid;
}

bool NetworkLayerSteam::openENetConnection(ENetHost* host, const char* hostname, uint16_t port)
{
    if (!host || !hostname || !*hostname)
        return false;

    ENetAddress address;
    if (enet_address_set_host(&address, hostname) != 0) {
        printf("[net] Could not resolve ENet address: %s\n", hostname);
        return false;
    }
    address.port = port;

    ENetPeer* peer = enet_host_connect(host, &address, 2, 0);
    if (!peer) {
        printf("[net] Could not initiate ENet connection to %s:%u.\n", hostname, port);
        return false;
    }
    return true;
}

bool NetworkLayerSteam::openSteamConnection(const char* hostname, int virtualPort)
{
    if (!steamInitialized || steamClient.pollGroup == k_HSteamNetPollGroup_Invalid
        || !hostname)
        return false;

    std::string idText(hostname);
    const std::string prefix("steam:");
    if (idText.compare(0, prefix.size(), prefix) != 0)
        return false;
    idText.erase(0, prefix.size());
    if (idText.empty())
        return false;

    char* end = nullptr;
    const unsigned long long idValue = std::strtoull(idText.c_str(), &end, 10);
    if (!end || *end != '\0' || idValue == 0)
        return false;

    const CSteamID remoteID(static_cast<uint64>(idValue));
    if (!remoteID.IsValid() || remoteID.GetEAccountType() != k_EAccountTypeIndividual)
        return false;

    SteamNetworkingIdentity identity;
    identity.SetSteamID(remoteID);

    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    const HSteamNetConnection connection = sockets->ConnectP2P(identity, virtualPort, 0, nullptr);
    if (connection == k_HSteamNetConnection_Invalid) {
        printf("[steam] Could not initiate P2P connection to %s.\n", hostname);
        return false;
    }

    if (!sockets->SetConnectionPollGroup(connection, steamClient.pollGroup)) {
        sockets->CloseConnection(connection, 0, "could not assign poll group", false);
        return false;
    }

    steamClient.connections.insert(connection);
    return true;
}

bool NetworkLayerSteam::connectToLobbyServer(const char* hostname, const uint16_t port)
{
    // Lobby discovery, room management, chat and readiness continue to use
    // the existing ENet lobby-server protocol.
    return openENetConnection(localClientENet, hostname, port);
}

bool NetworkLayerSteam::connectToForeignGameHost(const char* hostname, const uint16_t port)
{
    if (hostname && std::strncmp(hostname, "steam:", 6) == 0)
        return openSteamConnection(hostname, STEAM_GAMEHOST_VPORT);

    // Interoperability with existing rooms whose participants did not report
    // a Steam identity. They remain on the original ENet peer transport.
    return openENetConnection(localClientENet, hostname, port);
}

bool NetworkLayerSteam::natPunch(uint32_t host, uint16_t port)
{
    // Steam clients initiate ConnectP2P themselves. This path remains only for
    // legacy ENet clients that still advertise an IP address and UDP port.
    if (!localGamehostENet)
        return false;

    ENetAddress address;
    address.host = host;
    address.port = port;
    return enet_host_connect(localGamehostENet, &address, 2, 0) != nullptr;
}

void NetworkLayerSteam::listenENet(ENetHost* host, ENetEvent& lastEvent, NetworkEventHandler& listener)
{
    if (!host)
        return;

    while (enet_host_service(host, &lastEvent, 0) > 0) {
        switch (lastEvent.type) {
        case ENET_EVENT_TYPE_CONNECT: {
            NetPeerENet* peer = new NetPeerENet(lastEvent.peer);
            listener.onConnect(peer);
            break;
        }
        case ENET_EVENT_TYPE_RECEIVE: {
            NetPeerENet peer(lastEvent.peer);
            listener.onReceive(peer, lastEvent.packet->data, lastEvent.packet->dataLength);
            enet_packet_destroy(lastEvent.packet);
            break;
        }
        case ENET_EVENT_TYPE_DISCONNECT: {
            NetPeerENet peer(lastEvent.peer);
            listener.onDisconnect(peer);
            break;
        }
        default:
            break;
        }
    }
}

void NetworkLayerSteam::listenSteam(SteamRole& role, NetworkEventHandler& listener)
{
    if (!steamInitialized || role.pollGroup == k_HSteamNetPollGroup_Invalid)
        return;

    // Dispatch connection events first, so the protocol's onConnect state is
    // established before any queued payloads are passed to onReceive.
    while (!role.events.empty()) {
        const SteamEvent event = role.events.front();
        role.events.pop_front();

        if (event.type == SteamEvent::Connected)
            listener.onConnect(new NetPeerSteam(event.connection));
        else {
            NetPeerSteam peer(event.connection);
            listener.onDisconnect(peer);
        }
    }

    SteamNetworkingMessage_t* messages[32];
    int messageCount = 0;
    do {
        messageCount = SteamNetworkingSockets()->ReceiveMessagesOnPollGroup(
            role.pollGroup, messages, static_cast<int>(sizeof(messages) / sizeof(messages[0])));

        for (int i = 0; i < messageCount; ++i) {
            NetPeerSteam peer(messages[i]->m_conn);
            if (messages[i]->m_pData && messages[i]->m_cbSize > 0) {
                listener.onReceive(peer,
                    static_cast<const uint8_t*>(messages[i]->m_pData),
                    static_cast<size_t>(messages[i]->m_cbSize));
            }
            messages[i]->Release();
        }
    } while (messageCount > 0);
}

void NetworkLayerSteam::client_listen(NetworkEventHandler& client)
{
    runCallbacks();
    listenSteam(steamClient, client);
    listenENet(localClientENet, lastClientENetEvent, client);
}

void NetworkLayerSteam::gamehost_listen(NetworkEventHandler& gamehost)
{
    listenSteam(steamGamehost, gamehost);
    listenENet(localGamehostENet, lastGamehostENetEvent, gamehost);
}

void NetworkLayerSteam::steamConnectionStatusTrampoline(SteamNetConnectionStatusChangedCallback_t* callback)
{
    if (!callback)
        return;

    // The global networking callback can be raised by Steam's networking thread.
    // Copy the status event and process it from runCallbacks() on the game thread.
    std::lock_guard<std::mutex> lock(g_connectionEventMutex);
    g_pendingConnectionEvents.push_back(*callback);
}

void NetworkLayerSteam::onSteamConnectionStatusChanged(SteamNetConnectionStatusChangedCallback_t* callback)
{
    if (!callback || !steamInitialized)
        return;

    ISteamNetworkingSockets* sockets = SteamNetworkingSockets();
    const HSteamNetConnection connection = callback->m_hConn;
    const ESteamNetworkingConnectionState state = callback->m_info.m_eState;

    SteamRole* role = nullptr;
    if (steamGamehost.connections.count(connection))
        role = &steamGamehost;
    else if (steamClient.connections.count(connection))
        role = &steamClient;
    else if (callback->m_info.m_hListenSocket == steamGamehostSocket
        && steamGamehostSocket != k_HSteamListenSocket_Invalid)
        role = &steamGamehost;

    if (state == k_ESteamNetworkingConnectionState_Connecting) {
        // Outgoing connections also enter Connecting, but have no listen socket.
        // They are already tracked in steamClient and need no accept call.
        if (callback->m_info.m_hListenSocket == k_HSteamListenSocket_Invalid)
            return;

        // Incoming P2P connection. It is not accepted unless it arrived on our
        // current game-host socket; lobby-server traffic is deliberately ENet.
        if (callback->m_info.m_hListenSocket != steamGamehostSocket
            || steamGamehostSocket == k_HSteamListenSocket_Invalid
            || steamGamehost.pollGroup == k_HSteamNetPollGroup_Invalid
            || sockets->AcceptConnection(connection) != k_EResultOK
            || !sockets->SetConnectionPollGroup(connection, steamGamehost.pollGroup)) {
            sockets->CloseConnection(connection, 0, "not accepting this Steam connection", false);
            return;
        }

        steamGamehost.connections.insert(connection);
        return;
    }

    if (!role)
        return;

    if (state == k_ESteamNetworkingConnectionState_Connected) {
        role->events.push_back({ SteamEvent::Connected, connection });
    }
    else if (state == k_ESteamNetworkingConnectionState_ClosedByPeer
        || state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
        if (role->connections.erase(connection))
            role->events.push_back({ SteamEvent::Disconnected, connection });
        sockets->CloseConnection(connection, 0, nullptr, false);
    }
}

void NetworkLayerSteam::onJoinRequested(GameRichPresenceJoinRequested_t* callback)
{
    if (callback && callback->m_rgchConnect[0])
        g_pendingJoinRequest = callback->m_rgchConnect;
}

bool NetworkLayerSteam::isActive()
{
    return g_networkLayer && g_networkLayer->steamInitialized;
}

bool NetworkLayerSteam::canHostSteamPeers()
{
    return isActive()
        && g_networkLayer->steamGamehostSocket != k_HSteamListenSocket_Invalid
        && g_networkLayer->steamGamehost.pollGroup != k_HSteamNetPollGroup_Invalid;
}

uint64_t NetworkLayerSteam::localSteamID64()
{
    if (!isActive() || !SteamUser())
        return 0;
    return SteamUser()->GetSteamID().ConvertToUint64();
}

std::string NetworkLayerSteam::personaName()
{
    if (!isActive() || !SteamFriends())
        return std::string();
    const char* name = SteamFriends()->GetPersonaName();
    return name ? std::string(name) : std::string();
}

void NetworkLayerSteam::runCallbacks()
{
    if (!isActive())
        return;

    SteamAPI_RunCallbacks();

    std::vector<SteamNetConnectionStatusChangedCallback_t> events;
    {
        std::lock_guard<std::mutex> lock(g_connectionEventMutex);
        events.swap(g_pendingConnectionEvents);
    }

    if (g_networkLayer) {
        for (SteamNetConnectionStatusChangedCallback_t& event : events)
            g_networkLayer->onSteamConnectionStatusChanged(&event);
    }
}

void NetworkLayerSteam::setJoinableRoom(bool joinable,
    const std::string& lobbyEndpoint,
    uint32_t roomID,
    const std::string& roomName)
{
    if (!isActive() || !SteamFriends())
        return;

    if (!joinable || lobbyEndpoint.empty() || roomID == 0) {
        SteamFriends()->ClearRichPresence();
        return;
    }

    const std::string connectString = "smw://" + lobbyEndpoint + "/" + std::to_string(roomID);
    SteamFriends()->SetRichPresence("connect", connectString.c_str());
    SteamFriends()->SetRichPresence("steam_display", "#StatusWithoutScore");
    SteamFriends()->SetRichPresence("status",
        roomName.empty() ? "Hosting a Super Mario War room" : ("SMW: " + roomName).c_str());
}

bool NetworkLayerSteam::takePendingJoin(std::string& connectString)
{
    if (g_pendingJoinRequest.empty())
        return false;

    connectString.swap(g_pendingJoinRequest);
    g_pendingJoinRequest.clear();
    return true;
}
