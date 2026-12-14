[![Build](https://img.shields.io/github/actions/workflow/status/DannyBattison/deck-display/ci.yml?branch=main&label=build)](https://github.com/DannyBattison/deck-display/actions/workflows/ci.yml) [![Coverage](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FDannyBattison%2Fdeck-display%2Fbadges%2Fcoverage.json)](https://github.com/DannyBattison/deck-display/actions/workflows/ci.yml) [![Release](https://img.shields.io/github/v/release/DannyBattison/deck-display)](https://github.com/DannyBattison/deck-display/releases/latest) [![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D4?logo=windows&logoColor=white)](#requirements) [![License: MIT](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE) [![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-capnhammered-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/capnhammered)

# DeckDisplay

**Stream games from your Windows PC to a Steam Deck with the picture fitted to the Deck's screen, and your real monitors switched off while you play.**

A tiny tray app (about 200 KB, a few MB of memory) for Steam Remote Play on Windows.

## The problem

If you stream games from a PC with an ultrawide or multi-monitor setup to a Steam Deck, you will probably have seen some of this:

- The game opens on the wrong monitor, or on a different one each time.
- The picture is a thin strip with big black bars, because a 21:9 screen is being squeezed onto the Deck's 16:10 one.
- Everything on your desktop is visible in the stream, including other windows.
- Video quality drops until you fiddle with the quality setting.

Steam can't fix the first one: many games ignore Windows' "main display" and open on whichever screen they remember.

## What DeckDisplay does

When a stream starts, DeckDisplay turns your real monitors off and switches on a **virtual display** set to the resolution your Deck (or other client) asked for. The game has nowhere else to open, so it opens there and fills the Deck's screen. When the stream ends, your monitors come back exactly as they were.

- **Fast.** The switch happens about half a second after the stream starts, before almost any game has opened its window.
- **Follows the client.** Handheld at 1280×800, docked to a TV at 1080p or 4K: it reads the resolution Steam negotiated and matches it.
- **Reversible.** It saves your exact monitor layout first and restores it afterwards. There are several safety nets (see [If something goes wrong](#if-something-goes-wrong)).
- **Small and quiet.** One tray icon, no windows, no background services.

## Requirements

- Windows 10 or 11 (64-bit)
- Steam, with Remote Play set up to a client such as a Steam Deck
- Administrator permission once, to install the virtual display driver

Tested on Windows 11, an NVIDIA RTX 4070 Ti, an ultrawide plus a portrait monitor, and a Steam Deck over a gigabit LAN. Other setups should work but haven't been tried; please open an issue if yours doesn't.

## Quick start

1. Download `DeckDisplay.exe` from the [latest release](https://github.com/DannyBattison/deck-display/releases/latest) and run it.
2. The first run asks to set things up. Say yes. It will:
   - download the [Virtual Display Driver](https://github.com/VirtualDrivers/Virtual-Display-Driver) (0.2 MB, signed by SignPath Foundation), check its checksum and signature, and install it as a display called **DeckDisplay**. Windows asks for permission, and may ask you to trust the publisher: choose **Install**.
   - offer to copy itself to `%LOCALAPPDATA%\DeckDisplay` and start when you sign in.
3. In Steam, check the [recommended settings](#recommended-steam-settings) below. The important one: **Primary display while streaming = Default**.
4. Stream a game from your Deck. Your monitors go dark when it launches and return when you close it.

## Recommended Steam settings

These are the values that worked well in testing. Steam moves menus around between versions, so names may differ slightly.

### On the PC (the host)

*Steam → Settings → Remote Play → Advanced Host Options*

| Setting | Recommended | Why |
|---|---|---|
| Enable Advanced Host Options | **On** | Shows the options below. |
| Play audio on host | Off (your preference) | Off keeps the PC silent while you play on the Deck. |
| **Primary display while streaming** | **Default** | DeckDisplay switches displays itself. If Steam is told to use the virtual display too, the two fight each other. |
| Streaming display resolution | Default | DeckDisplay sets the virtual display's resolution from what the client asks for. |
| Streaming display refresh rate | Default | The virtual display offers 60, 90 and 120 Hz. |
| Streaming display HDR | Default (off) | The virtual display is SDR. |
| Use NVFBC capture on NVIDIA GPU | On (NVIDIA cards) | Used for desktop capture. Games are captured directly. |
| Enable hardware encoding | **On** | Encoding took about 2 ms in testing. |
| Number of software encoding threads | Automatic | Only used if there is no hardware encoder. |
| Prioritize network traffic | On, if your router supports it | Marks the stream as high priority. |

Also worth doing: use wired Ethernet for the PC, and set the Windows power plan to **High performance**.

### On the Steam Deck (the client)

*Steam → Settings → Remote Play → Advanced Client Options* (on the Deck this may sit under Settings in Gaming Mode, or Steam → Settings in Desktop Mode)

| Setting | Recommended | Why |
|---|---|---|
| **Limit bandwidth** | **Unlimited** (or 100 Mbps and up) | On "Automatic" Steam settled on a 10 to 15 Mbps video stream here. Unlimited averaged about 97 Mbps with no added lag. |
| Limit resolution | No limit | DeckDisplay reads what the client asks for (1280×800 on a Deck). |
| Hardware decoding | On | Decoding took under 1 ms in testing. |
| Streaming quality | Balanced, or Beautiful if you have bandwidth to spare | Higher presets use more of the bandwidth above. |

Network tips: use 5 GHz or 6 GHz Wi-Fi close to the router (or a wired dock), and turn off Wi-Fi power saving on the Deck if you see latency spikes.

## Using it

Right-click the tray icon:

| Item | What it does |
|---|---|
| Status | Shows *Idle*, or *Streaming (1280x800)* while a stream is running. |
| **Automatic switching** | Untick to stop DeckDisplay acting on streams (for example to stream the plain desktop). |
| **Start with Windows** | Adds or removes the sign-in entry. |
| **Restore displays now** | Emergency button: puts your monitors back immediately. |
| Run setup... | Shown only if the virtual display driver is missing. |
| Open log | Opens the log file. |
| Exit | Quits (and restores your monitors first if a stream is running). |

Your monitors stay off for the **whole** play session, because the game is running on the virtual display. Using your keyboard and mouse at the PC during a stream would drive the same game as the Deck's controls anyway.

### Command line

```
DeckDisplay.exe                    run normally
DeckDisplay.exe --dry-run          watch and log what it would do, change nothing
DeckDisplay.exe --restore          put the displays back from the saved snapshot, then exit
DeckDisplay.exe --setup            run the first-run setup again
DeckDisplay.exe --install-vdd      (administrator) install the virtual display driver, then exit
DeckDisplay.exe --uninstall-vdd    (administrator) remove the virtual display driver, then exit
```

Advanced: `--vdd-package PATH` (use a local copy of the driver zip), `--port N`, `--data-dir PATH`, `--steam-log PATH`, `--instance NAME`.

## If something goes wrong

Nothing here touches your files. The worst case is a dark screen, and there are several ways out:

1. **Tray menu → Restore displays now.**
2. Run `DeckDisplay.exe --restore`, even blind: press **Win+R**, type the path, press Enter.
3. Press **Win+P**, then **Down** and **Enter** to choose "Extend".
4. Start DeckDisplay again: it notices a leftover "stream running" marker and restores your layout first.
5. Restart the PC. The layout change is applied for the session, and a reboot starts from your normal setup.

More in [docs/troubleshooting.md](docs/troubleshooting.md).

## How it works

Steam keeps a UDP port (27031) open on the PC for exactly as long as a Remote Play stream is running. DeckDisplay watches for it, snapshots your monitor layout, makes the virtual display the only active display in one step, and restores the snapshot when the port closes. The full story, including what was tried first, is in [docs/how-it-works.md](docs/how-it-works.md).

## Limitations

- **The stream signal is observed, not documented.** Valve doesn't publish the port behaviour, so a future Steam update could change it.
- **One machine tested** (see [Requirements](#requirements)). On that machine the installer has been run end to end (uninstall, fresh install from the real GitHub download, offline install, then a full switch and restore), but it hasn't met other PCs, GPUs or antivirus setups yet.
- **Windows only**, and it needs a virtual display driver, so it installs a driver on your PC. The driver is the open-source Virtual Display Driver; DeckDisplay installs one pinned, checksummed release.
- **Monitors are off for the whole session**, by design.
- Windows squash your open windows onto the virtual display while the real monitors are off. DeckDisplay remembers where every window was just before the switch and puts them back (size, position, maximized or minimized) once your monitors return. It can't move a window that belongs to an elevated (administrator) app unless DeckDisplay is elevated too, which only matters if UAC is on.

## Building from source

You need Visual Studio 2022 (or the Build Tools) with the **Desktop development with C++** workload.

```
build.bat              build build\DeckDisplay.exe
build.bat test         build and run the unit tests
scripts\test.ps1       unit tests plus the dry-run integration test
scripts\coverage.ps1   test coverage report (needs OpenCppCoverage)
```

### Layout

```
src/logic.c        the decisions: Steam log parsing, mode choice, stream tracking, settings and EDID building (no Windows calls, fully unit tested)
src/display.c      display switching and layout snapshots
src/setup.c        first-run setup: download, verify and install the driver; start with Windows
src/hash.c         SHA-256 (Windows' built-in crypto)
src/deckdisplay.c  the tray app
tests/             unit tests and the dry-run integration test
docs/              how it works, troubleshooting
```

### Tests and coverage

- **Unit tests** cover everything in `src/logic.c` and `src/hash.c`: 67 tests that need no hardware.
- **The integration test** runs the real exe in `--dry-run` mode against a simulated Steam stream (a UDP socket and a fake Steam log) and checks it notices the stream starting and ending, reads the resolution, never touches a display, and exits cleanly.
- **Coverage** is measured on the logic layer (`src/logic.c`, `src/hash.c`) with [OpenCppCoverage](https://github.com/OpenCppCoverage/OpenCppCoverage) in CI, and the badge above shows it. The code that actually changes displays and installs the driver can't be unit tested without hardware, so it is checked by the integration test and by hand on real machines instead.

CI builds, tests and publishes a release for every commit that reaches `main`.

## Contributing

Issues and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

## Support

If DeckDisplay saved you some fiddling, you can [buy me a coffee](https://buymeacoffee.com/capnhammered).

## License

[MIT](LICENSE). The Virtual Display Driver it installs is a separate project with its own licence: [VirtualDrivers/Virtual-Display-Driver](https://github.com/VirtualDrivers/Virtual-Display-Driver).
