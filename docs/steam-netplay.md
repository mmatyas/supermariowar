# Steam P2P netplay (Windows)

This optional build adds Steam Networking Sockets for game-player connections while keeping the existing ENet lobby server. It does **not** replace the lobby server with a Steam lobby: room discovery, room membership, chat, map/settings synchronization, and readiness still use the project's current ENet protocol.

## Architecture

- The game connects to the configured lobby server over ENet, exactly as before.
- When a client joins the lobby, it reports its SteamID64 (or `0` when Steam is unavailable).
- The lobby server includes those IDs in the game-host and expected-player messages.
- Steam-enabled peers connect to the host with Steam Networking Sockets P2P on virtual port `1`; legacy peers continue to use ENet on the existing game-host port.
- The host validates incoming Steam connections against the IDs received from the lobby server. Steam's connection identity, rather than a user-supplied address string, is used for this check.
- The host publishes a rich-presence connect string containing the lobby endpoint and room ID. A friend joining from Steam is sent to that lobby room first; the lobby then coordinates the game-host P2P connection. Password-protected rooms are not advertised as joinable because the friend-join callback does not include a password prompt.
- When Steam is available, the server list shows a virtual **Steam Friends (invite)** entry. Selecting it waits for an incoming Steam friend invitation. A `steam:<steamid64>` value is a game-peer address, not a lobby-server address, so it is deliberately not treated as a standalone lobby server in the existing server list; room membership still requires the configured ENet lobby.

The existing protocol version `0.5` and `ClientConnection` package layout are preserved. After `CONNECT_OK`, a Steam-enabled client sends an optional `NET_NOTICE_STEAM_ID` packet. Updated lobby servers store this identity and append Steam IDs to the existing game-host/expected-player packages. Older lobby servers ignore the unknown optional packet and continue to support ordinary ENet sessions; Steam P2P matchmaking requires the updated lobby server so it can forward the Steam IDs.

## Build locally (Windows x64)

1. Download the Steamworks SDK through Valve's authorized distribution and extract it. Do not commit the SDK or its redistributable DLL to this repository.
2. Open a Visual Studio Developer PowerShell for x64.
3. Configure and build (adjust the SDK path):

```powershell
cmake -S . -B build -A x64 `
  -DSMW_INSTALL_PORTABLE=ON `
  -DUSE_STEAM=ON `
  -DSTEAM_APP_ID=480 `
  -DSTEAMWORKS_SDK_DIR="C:/SDK/steamworks_sdk" `
  -DCMAKE_PREFIX_PATH=libs `
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded

cmake --build build --config Release --parallel
cmake --install build --prefix supermariowar --strip --config Release
```

The Steam-enabled build is deliberately Windows x64 only at this stage. With `USE_STEAM=OFF` (the default), the ordinary ENet build is unchanged.

## GitHub Actions build

The Steamworks SDK is distributed under Valve's terms and is not fetched from an unaffiliated public mirror. Configure two repository Actions secrets: `STEAMWORKS_SDK_URL`, a version-pinned download URL that your repository is authorized to access, and `STEAMWORKS_SDK_SHA256`, the archive's SHA-256 checksum. The archive must contain `public/steam/steam_api.h`, the x64 import library, and `redistributable_bin/win64/steam_api64.dll`. The workflow refuses to extract the SDK unless the checksum matches.

The workflow listens for pushes to `steam-netplay` and also supports `workflow_dispatch`. The first run can therefore be started by pushing the branch. GitHub only accepts manual dispatch for a workflow that exists on the default branch; once it has run at least once, `gh` can dispatch it against another branch. Then run:

```powershell
gh workflow run build_windows_steam.yml --ref steam-netplay
gh run watch
```

The workflow creates the `supermariowar_windows_steam` artifact, including `smw.exe`, `smw-server.exe`, SDL runtime DLLs, `steam_api64.dll`, and `steam_appid.txt`. It verifies those required files before upload. If the secret is not configured, the job stops with an explicit error instead of silently building without Steam.

## App ID 480

`480` is Valve's SpaceWar development App ID. It is included for development/testing only. It is shared by many developers and is not a production App ID. Replace it with the actual application's App ID before distributing a release build.

The package places `steam_appid.txt` and `steam_api64.dll` beside `smw.exe`. For a Steam-enabled run, start the Steam client first. If Steam API initialization is unavailable, the client logs a warning and continues to use ENet for all connections.

## Manual test plan

1. Rebuild and deploy the updated lobby server from this source revision (the protocol remains `0.5`; Steam identity is an optional extension).
2. Start Steam, launch the Steam-enabled build, and confirm the log reports Steam initialization and a SteamID64.
3. Connect to the updated lobby server and create a room. Confirm the player's Steam status exposes a join action while the room is joinable.
4. From a second Steam account/client using the same development App ID, use the Steam friends-list join action. The joining game should connect to the advertised ENet lobby endpoint, enter the advertised room ID, and then connect to the host over Steam P2P.
5. Start a game and confirm all participants pass the existing sync handshake and exchange game inputs.
6. Repeat with Steam unavailable or with a participant that reports SteamID `0` to verify the legacy ENet fallback.

Two clients using the same Steam account may be subject to Steam's local/session limitations; prefer two separate Steam accounts for the friends-list test.
