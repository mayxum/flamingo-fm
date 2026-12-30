# Flamingo FM

Flamingo FM adds a custom radio station to GTA VI, bringing YouTube Music, Spotify and Apple Music into the game. Browse your library, search for songs and control playback without leaving the game.

[Download latest release](https://github.com/mayxum/flamingo-fm/releases/latest) · [Report a bug](https://github.com/mayxum/flamingo-fm/issues/new/choose)

> **Apple Music is in beta:** full playback with a subscription has not been tested yet. YouTube Music and Spotify have been tested in-game on LARP.

## See it in action

[![Watch the Flamingo FM demo on YouTube](https://i.ytimg.com/vi/_u2lapzKG8w/hqdefault.jpg)](https://youtu.be/_u2lapzKG8w)

## Features

- A dedicated station on the radio wheel, without replacing the original stations.
- Playback in vehicles and through the character's headphones.
- An in-game player with home, library, search, playlists, queue and playback controls. Available features vary by service.
- Controller and keyboard support, including an on-screen keyboard for searches.
- Automatic pausing when you change stations or open the pause menu, and reduced music volume during dialogue.
- A separate, low-priority playback process designed to minimize the impact on game performance.

## Compatibility and testing

Version 0.2.2 adds PlayStation controller detection on Darner. A simulated host test covers the Darner runtime, and in-game logs confirm the controller is detected there; the actual button combinations still need gameplay testing. Version 0.2.1 fixes repeated controller presses while the game loads files and adds a bounded recovery check when a YouTube Music track stays paused after a skip. I tested both fixes successfully in-game on Tequila. Version 0.2.0 added support for the public ViceHook API (including the version bundled with Kerosene) and duplicate-loading safeguards. A brief interruption when entering a vehicle can still occur; its cause has not been confirmed. Other runtime and controller combinations still need testing.

Flamingo FM targets LARP, VODKA, Tequila and Darner installations with ViceHook. Tequila controller support has passed simulated host tests; the updated mod has also been used in a Tequila gameplay session. LARP 0.8.1 is the primary target, with previous versions tested in-game there. VODKA 0.9.2 is supported too, but only an earlier, YouTube Music-only version has been tested in-game on it.

| Service | Testing status |
| --- | --- |
| YouTube Music | Tested in-game on LARP with a signed-in account. |
| Spotify | Tested in-game on LARP with a free account. Premium has not been tested. |
| Apple Music (beta) | Browsing, search and previews tested outside the game. Full playback with a subscription still needs testing. |

I don't have an Apple Music subscription, so I would especially appreciate help testing full playback. If you use Spotify Premium, VODKA or a different GPU or controller, your feedback is welcome too. Please [open an issue](https://github.com/mayxum/flamingo-fm/issues/new/choose) if you run into a problem.

## Installation

### Requirements

- Windows 10 or 11 with Microsoft Edge WebView2 Runtime.
- GTA VI game version 1.0.2.1.
- LARP, VODKA, Tequila or Darner with ViceHook installed in its `mods` folder.

### Setup

1. Close the game. If you have the older `YouTubeMusic.asi` mod installed, remove it from `mods` to avoid conflicts.
2. Download `FlamingoFM.zip` from [Releases](https://github.com/mayxum/flamingo-fm/releases) and extract its contents into your runtime's `mods` folder. For development builds, see [GitHub Actions](https://github.com/mayxum/flamingo-fm/actions).
   - **LARP:** the `mods` folder next to the launcher.
   - **VODKA:** `%LOCALAPPDATA%\VODKA\mods`.
   - **Tequila:** the `mods` folder next to the launcher. Tequila uses F3 itself, so set another `open_key` in `FlamingoFM.ini`, such as F6.
   - **Darner:** the ViceHook-enabled runtime's `mods` folder. Controller detection is new in 0.2.2; button combinations have not yet been confirmed in-game.
3. Check that your `mods` folder contains the following:

```text
mods/
├── FlamingoFM.asi
├── FlamingoFM.ini
└── FlamingoFM/
    ├── flamingo-player.exe
    ├── WebView2Loader.bin
    └── web/
```

4. Launch the game and press **F3** (or your configured `open_key`) or **R1/RB + D-pad Down** to open the music player. Select your preferred service.

If Flamingo FM does not load on LARP, check that ViceHook is configured as the plugin host. Add the following setting under your existing `[overrides]` section in `lmb.toml` if it is not already present:

```toml
LARP_PLUGIN_HOST = "ViceHook.dll"
```

### Uninstall

If you want to remove your saved sign-in sessions, select **Sign out and erase** for each service first. Close the game, then remove `FlamingoFM.asi`, `FlamingoFM.ini` and the `FlamingoFM` folder from `mods`. You can also delete `%LOCALAPPDATA%\FlamingoFM` to remove all remaining local browser profiles and settings.

## Controls

With Flamingo FM selected on the radio wheel:

| Action | PlayStation | Xbox |
| --- | --- | --- |
| Previous / next track | Square / Circle | X / B |
| Volume up / down | D-pad Up / Down | D-pad Up / Down |
| Open player | Triangle | Y |

While listening to the station, hold **R1/RB** and press **D-pad Left/Right** to skip tracks without opening the player.

Inside the player:

| Action | Controller | Keyboard |
| --- | --- | --- |
| Navigate | D-pad | Arrow keys |
| Select | Cross / A | Enter |
| Back / close | Circle / B | Esc |
| Track or playlist menu | Options / Menu | M |
| Previous / next track* | D-pad Left / Right | Left / Right |
| Play / pause | Triangle / Y | Space |
| Like | Square / X | L |
| Change tab | L1 / R1 or LB / RB | Shift+Tab / Tab |
| Repeat | Playback controls | R |
| Shuffle | Playback controls | U |

\* In the song list, left and right skip one track per press. Holding them still repeats volume or seek adjustments when highlighted. Duplicate or queued skip commands may be ignored while a track change is in progress.

Spotify unlike only acts when its page identifies Liked Songs unambiguously. If the page does not, or requires an unverified confirmation, Flamingo FM leaves the playlist selection alone. This new unlike path has not been tested with a live signed-in Spotify account.

To switch services or manage your account, navigate up to the service names at the top of the player. Steering and triggers remain available while the panel is open. You can customize the open key and other preferences in `FlamingoFM.ini`.

## Accounts and subscriptions

You can browse without signing in, but playback and account features depend on the service:

| Service | Signed out | Signed in |
| --- | --- | --- |
| YouTube Music | Playback where available, with ads | Personal library, likes and playlists |
| Spotify | Browse and search | Playback according to your account and plan, including ads on free accounts |
| Apple Music | Browse, search and available previews | Full playback with a subscription (beta, not tested yet) |

Flamingo FM does not bypass ads, subscriptions or copy protection.

### How sign-in works

Choose **Sign in** in the player or launch `mods\FlamingoFM\flamingo-player.exe` directly. The account window uses Microsoft Edge WebView2 to display the service's own website. Check the address shown at the top of the window before entering any credentials.

- The account window and authentication popups restrict navigation to permitted HTTPS hosts.
- The mod does not implement its own password form. Its page scripts are designed to run on the music player pages, not the sign-in pages.
- Each service has a separate browser profile in `%LOCALAPPDATA%\FlamingoFM` on your PC.
- **Sign out and erase** clears the browser data for the selected service and reports errors if the operation fails.

Some providers may reject embedded-browser authentication. If Google sign-in is unavailable for Spotify, try Spotify's own sign-in option using your account email.

The mod has no custom server, telemetry service or automatic updater. The streaming services themselves still operate under their own privacy policies.

### Verifying a download

Release packages are built by GitHub Actions from the repository's source. To verify the build provenance with the GitHub CLI:

```sh
gh attestation verify FlamingoFM.zip --repo mayxum/flamingo-fm
```

You can also compare the ZIP's SHA-256 checksum with `SHA256SUMS.txt` included in the release. Windows may display an unknown-publisher warning because the player does not have an Authenticode signing certificate.

## Troubleshooting and bug reports

Before opening an issue, try reproducing the problem with other mods disabled. Include your runtime version, music service, steps to reproduce and relevant log entries:

- `mods\ViceLogs\ViceHook_*.log` (the newest file; look for `FlamingoFM`).
- `mods\FlamingoFM\player.log`.

Review the logs before sharing them and remove any personal or sensitive information. Never post passwords, cookies or authentication tokens.

The streaming websites can change at any time. If an individual service stops working, its integration may need an update. [Report the issue here](https://github.com/mayxum/flamingo-fm/issues/new/choose).

## How it works

- `FlamingoFM.asi` handles the in-game panel, radio station and input. It checks the game version and expected instructions before applying radio hooks. The mod operates in memory without editing the game's files, launcher binaries or saves.
- `flamingo-player.exe` hosts the streaming websites in a separate WebView2 process. Browser GPU acceleration is disabled to reduce competition for GPU resources. Actual game performance impact has not yet been independently benchmarked.
- Both components communicate through shared memory and local events, without opening a listening network port.

## Build and test from source

On Linux or WSL, install MinGW-w64, curl, unzip and zip. Node.js and npm are needed for the web tests; Wine and Xvfb are also required for the native integration tests.

```sh
sh tools/build.sh zip
npm ci --prefix test --ignore-scripts --no-audit --no-fund
for t in test/*.js; do node "$t" || exit 1; done
sh test/run.sh
```

The packaged ZIP and checksum are generated in `out/`. The build workflow runs the web tests and native tests against a simulated game host. A separate Windows workflow checks the real service websites while signed out. These tests do not replace full in-game or signed-in playback testing.

## License and credits

Flamingo FM is licensed under the [GPL-3.0-or-later](LICENSE).

- Radio integration adapted from [LARP-SpotifyRadio](https://github.com/alexguale0508/LARP-SpotifyRadio) by Alex Guale Muñoz, SardineCat and contributors (GPL-3.0-or-later).
- Station name, song metadata and logo integration based on [GTA-VI-Spotify-Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) by c4k3ss and contributors ([MIT](licenses/GTA-VI-Spotify-Radio.txt)).
- Controller report layouts follow Linux's `hid-playstation` driver.
- WebView2Loader is distributed under [Microsoft's license](licenses/WebView2.txt).

Flamingo FM is an unofficial fan project. It is not affiliated with Rockstar Games, Take-Two, Google, Spotify or Apple. It contains no game files or music recordings.
