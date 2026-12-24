# Flamingo FM

Your own music as a station on GTA VI's radio, with a player over the game that a controller can drive. It works with **YouTube Music**, **Spotify** and **Apple Music**, on **VODKA** and **LARP**.

> **In development.** There is no download yet. The table shows how far each part is.

| | State |
| --- | --- |
| Station, panel, controller | The YouTube Music version this grew out of works in the game. The three-service version passes its tests, but has not been in the game yet |
| YouTube Music | Moved over, tests pass |
| Spotify | Browsing and search work on the real site. Playing with an account is not tested yet |
| Apple Music | Beta. Browsing, search and previews work on the real site. **Needs a tester with a subscription** |

Flamingo FM is an unofficial fan project. It is not affiliated with or approved by Google, YouTube, Spotify, Apple, Rockstar Games or Take-Two. It contains no game files and no music.

## What it does

- **A station of its own** at the end of the radio wheel. The game's stations all stay. It plays in cars and on headphones, pauses in menus and when you tune away, and gets quieter while someone talks.
- **One panel, three looks.** Pick the service at the top of the panel. Each has its own colours and layout, in the style of the game's radio wheel.
- **A whole player:** home, library, queue, search, playlists, albums, artists, shuffle, repeat, likes, volume.
- **Made for a controller,** with an on-screen keyboard for search. Keyboard works too.
- **Light.** The music runs in a separate process at low priority, without the graphics card.

## Do I have to sign in?

No. You can look around without an account, and play as far as each website allows it:

| | Without an account | Signed in |
| --- | --- | --- |
| YouTube Music | Full songs, with ads | Your library, likes and playlists |
| Spotify | Browse and search. Spotify plays nothing without an account | Full songs. A free account is enough, with ads |
| Apple Music | Browse, search and previews of up to 90 seconds | Full songs, with a subscription |

Flamingo FM does not go around ads, subscriptions or copy protection.

## Is signing in safe?

Fair question for a mod. This is what happens:

1. You choose *Sign in* in the panel, or start `mods\FlamingoFM\flamingo-player.exe`. A window opens with **the service's own website** in Microsoft Edge WebView2, the browser part of Windows.
2. The top of that window shows the **real address** the whole time, such as `https://accounts.google.com`. The window only goes to the service's own sites and the sign-ins they offer. Anything else is stopped, and it says so. The same holds for a window that a sign-in opens.
   Google may not accept this window. Spotify also lets you sign in on its own page, with the same email address.
3. You type your password into that website. Flamingo FM does not read it, keep it or send it anywhere. The scripts in [`web/`](web) stop at once on every page except the three music players.
4. The browser part remembers that you are signed in, as a browser does, in `%LOCALAPPDATA%\FlamingoFM`, on your PC only. **Sign out and erase** in the same window removes it, or tells you if that did not work.

There is no server, no tracking and no automatic update. You don't have to take that on trust: the source is all here, and GitHub builds the download from it in the open. To check that a download is that one:

```
gh attestation verify FlamingoFM.zip --repo mayxum/flamingo-fm
```

or compare its SHA-256 with `SHA256SUMS.txt` on the release. Windows may still warn about the player, because it is not signed with a paid certificate.

## Install

You need Windows 10 or 11, game version 1.0.2.1, and VODKA or LARP with **ViceHook** in its `mods` folder.

1. Close the game. If you have the older `YouTubeMusic.asi`, take it out of `mods`.
2. Unzip `FlamingoFM.zip` into `mods`. You then have `FlamingoFM.asi`, `FlamingoFM.ini` and the folder `FlamingoFM`.
   - VODKA: `%LOCALAPPDATA%\VODKA\mods`
   - LARP: the `mods` folder next to LARP. If it does not load, put `LARP_PLUGIN_HOST = "ViceHook.dll"` under `[overrides]` in `lmb.toml`, so that LARP leaves `.asi` files to ViceHook.
3. Start the game and open the panel: R1 + d-pad down (RB on Xbox), or F3.

**Remove:** choose *Sign out and erase*, close the game, then delete those three from `mods` and the folder `%LOCALAPPDATA%\FlamingoFM`.

## Controls

On the radio wheel, with Flamingo FM picked:

| | PlayStation | Xbox |
| --- | --- | --- |
| Previous, next song | Square, Circle | X, B |
| Volume | d-pad up, down | same |
| Open the panel | Triangle | Y |

While the station is on, R1 + d-pad left or right skips without opening anything.

In the panel:

| | Controller | Keyboard |
| --- | --- | --- |
| Move | d-pad | arrows |
| Choose | Cross / A | Enter |
| Back, close | Circle / B | Esc |
| More for this song or playlist | Options / Menu | M |
| Skip, back | d-pad right, left | arrows |
| Play or pause | Triangle / Y | Space |
| Like | Square / X | L |
| Home, Library, Queue, Search | L1, R1 | Tab |
| Change service, or your account | up to the names at the top | same |

The sticks and triggers still drive while the panel is open. The other settings are in `FlamingoFM.ini`.

## If something is wrong

Look in the newest `mods\ViceLogs\ViceHook_*.log` (lines with `FlamingoFM`) and in `mods\FlamingoFM\player.log`, then [open an issue](https://github.com/mayxum/flamingo-fm/issues). The logs hold no song titles, passwords or account names.

A music website can change at any time, and then its part here may stop until it is updated.

## How it works

- `FlamingoFM.asi` (`src/`) draws the panel and joins the radio. In memory, while the game runs, it adds one silent station, answers the game when it asks for that station's name, song and logo, and keeps the panel's button presses from the game. It compares the game's code first, and stays out of the radio if anything differs. It changes no file of the game or the launcher, and no save.
- `flamingo-player.exe` (`src/player.cpp`) runs the official web player, hidden. The scripts in `web/` read what is playing and press the page's own controls. The two halves talk through shared memory, and no network port is opened.

**Build:** `sh tools/build.sh zip` on Linux or WSL with MinGW-w64. **Test:** `npm ci --prefix test`, then `node` with each of `test/*.js` for the page scripts, and `sh test/run.sh`, which runs the plugin against a stand-in game under Wine. GitHub runs all of them before each build, and also starts the real player against the three real sites, signed out.

## Licence and credits

[GPL-3.0-or-later](LICENSE).

- The radio part is adapted from [LARP-SpotifyRadio](https://github.com/alexguale0508/LARP-SpotifyRadio) by Alex Guale Muñoz, SardineCat and contributors (GPL-3.0-or-later).
- The station's own name, songs and logo use the method of [GTA-VI-Spotify-Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) by c4k3ss and contributors ([MIT](licenses/GTA-VI-Spotify-Radio.txt)).
- The controller report layouts follow Linux's `hid-playstation`.
- WebView2Loader is Microsoft's, under [its own licence](licenses/WebView2.txt).

The names of the music services belong to their owners and are used only to say what Flamingo FM works with.
