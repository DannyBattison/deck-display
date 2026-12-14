[![Build](https://img.shields.io/github/actions/workflow/status/DannyBattison/deck-display/ci.yml?branch=main&label=build)](https://github.com/DannyBattison/deck-display/actions/workflows/ci.yml) [![Coverage](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FDannyBattison%2Fdeck-display%2Fbadges%2Fcoverage.json)](https://github.com/DannyBattison/deck-display/actions/workflows/ci.yml) [![Release](https://img.shields.io/github/v/release/DannyBattison/deck-display)](https://github.com/DannyBattison/deck-display/releases/latest) [![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D4?logo=windows&logoColor=white)](#install) [![License: MIT](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE) [![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-capnhammered-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/capnhammered)

# DeckDisplay

## The problem

Streaming games from a PC with an ultrawide or multi-monitor setup to a Steam Deck goes wrong in predictable ways: games open on the wrong monitor, the picture is squeezed into a thin strip with black bars, and your whole desktop is visible in the stream. Steam can't fix it, because many games ignore Windows' main display and open wherever they last were.

## What DeckDisplay is

A small Windows tray app that makes Steam Remote Play fit your Steam Deck's screen.

## How it solves it

While you stream, it turns your real monitors off and switches on a virtual display called **DeckDisplay**, set to your Deck's resolution. The game has nowhere else to open, so it fills the Deck's screen. When the stream ends, your monitors and windows go back exactly as they were.

## How it works

Steam keeps a UDP port (27031) open while a stream is running. DeckDisplay watches for it, saves your monitor layout and window positions, switches to the virtual display (about half a second in), and restores everything when the port closes.

## Install

1. Download `DeckDisplay.exe` from the [latest release](https://github.com/DannyBattison/deck-display/releases/latest) and run it.
2. Say yes to the first-run setup. It installs the open-source [Virtual Display Driver](https://github.com/VirtualDrivers/Virtual-Display-Driver) (checksum and signature checked) and can start DeckDisplay with Windows.
3. Check the Steam settings below, then stream a game from your Deck.

Needs Windows 10 or 11 (64-bit), Steam, and administrator permission once for the driver.

## Recommended Steam settings

**On the PC:** Steam → Settings → Remote Play → Advanced Host Options

- **Primary display while streaming: Default.** DeckDisplay switches displays itself, and the two would fight otherwise.
- Streaming display resolution and refresh rate: Default.
- Enable hardware encoding: On.

**On the Deck:** Steam → Settings → Remote Play → Advanced Client Options

- **Limit bandwidth: Unlimited.** On Automatic, Steam picked about 10 to 15 Mbps here. Unlimited averaged about 97 Mbps.
- Limit resolution: No limit.
- Hardware decoding: On.

## If your screen stays dark

Right-click the tray icon → **Restore displays now**. Or press **Win+P** and choose **Extend**. More in [docs/troubleshooting.md](docs/troubleshooting.md).

## More

[How it works in detail](docs/how-it-works.md) · [Contributing and building](CONTRIBUTING.md) · [Buy me a coffee](https://buymeacoffee.com/capnhammered)

## License

[MIT](LICENSE). The Virtual Display Driver is a separate project with its own licence.
