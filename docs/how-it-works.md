# How DeckDisplay works

This is the longer story behind the README, including the dead ends. It is written from what was measured on one machine, so treat the numbers as examples.

## What Steam does by itself

For a game stream, Steam captures the **game's own frames** directly, not the screen. So the stream is exactly as big as the game's output. If the game runs full-screen on a 3440×1440 ultrawide, the stream is 3440×1440, and Steam scales that down to fit the Deck's 1280×800. A 21:9 picture inside a 16:10 screen means black bars: 1280×536.

Steam's host options include "Primary display while streaming" and "Streaming display resolution". They work, but only for games that open on whichever display Windows calls the main one. In testing:

- SUPERVIVE opened on the main display, so Steam's setting worked.
- Slay the Spire 2 opened on the real ultrawide regardless, because it remembers its own screen.

Steam switched the main display about 0.27 seconds after the stream began, long before either game drew a window. The games simply ignored it.

## The signal

Steam opens UDP port **27031** on the PC for the whole length of a stream, and closes it when the stream ends. It never opened in tests that launched a game at the desk. DeckDisplay polls the Windows UDP table four times a second.

The port opens about 5 ms *before* the game's process starts, so there is no advance warning. The game's window, though, takes 1.5 seconds or more to appear. That gap is what makes this approach work.

The Deck's resolution comes from a line Steam writes to `logs\streaming_log.txt` at the start of the stream:

```
[2026-12-14 15:04:25][4115.3] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS
```

That line appears about a second after the signal, which is too late to wait for, so DeckDisplay starts immediately with the last resolution it saw (1280×800 the first time), then corrects the mode if the line says otherwise.

## The switch

Things that did **not** work:

- Making the virtual display the main display with the real monitors still on: Slay the Spire 2 ignored it.
- Detaching displays without saving the change: Windows rejects it (`DISP_CHANGE_BADFLAGS`).
- Asking Windows' modern display API for a one-path topology: it failed with error 31.
- Building the real monitors' modes by hand to bring them back: rejected (`BADMODE`).

What does work, in order:

1. **Snapshot** the current layout with `QueryDisplayConfig` and save it to disk.
2. **One call to the display settings API** that stages the virtual display as primary at 0,0 in the wanted mode, stages every real monitor as detached, then applies everything at once (about 0.5 seconds).
3. When the signal has been gone for 1.5 seconds, **restore the snapshot** with `SetDisplayConfig` (about 1.7 seconds including verification), then release any cursor confinement a game left behind.

## Why "monitors off" and not something gentler

With real monitors on, a game that remembers its screen goes back to it. With them off there is nowhere else to go. The cost is that your monitors are off for the whole session, which is also why using the keyboard and mouse at the PC during a stream makes little sense: it is the same session the Deck is playing.

## Safety

- The snapshot is written to disk before anything changes, along with a "streaming" marker. If the app is killed or the PC crashes, the next start sees the marker and restores first.
- If switching fails part-way, it restores immediately.
- If the snapshot restore doesn't bring every monitor back, it retries, then falls back to Windows' own "Extend".
- The change is applied for the session. A reboot starts from your normal layout.
- A stream that was already running when you turn automatic switching on is left alone, and so is one whose switch failed: no retry storms.

## The virtual display

DeckDisplay installs the open-source [Virtual Display Driver](https://github.com/VirtualDrivers/Virtual-Display-Driver), pinned to one release by SHA-256 (see `src/vdd_manifest.h`). The installer:

1. downloads the driver zip from GitHub (or uses `--vdd-package`),
2. checks the SHA-256 against the pinned value and the file's Authenticode signature,
3. writes the driver's settings: your main GPU, resolutions from 1280×720 to 3840×2160, and 60/90/120 Hz,
4. installs the driver and creates the device (the same steps as Microsoft's `devcon` tool),
5. gives the display the name **DeckDisplay** through a custom EDID (the monitor shows up as "Generic Monitor (DeckDisplay)" in Windows and in Steam's display list), and falls back to the driver's default name if the display doesn't appear with it. Device Manager still lists the *adapter* as "Virtual Display Driver"; that name comes from the driver itself,
6. restores your previous desktop layout so the extra screen doesn't sit on your desktop between streams.

The virtual display stays installed but *inactive* between streams, so your mouse can't wander onto it.

## Measured results (author's setup)

| | Before | After |
|---|---|---|
| Stream picture | 1280×536 with black bars | 1280×800, fills the Deck |
| Video bitrate (average) | 7.7 Mbps | 97 Mbps (bandwidth limit set to Unlimited) |
| Switch time after stream start | n/a | about 0.5 s |
| Restore time after stream end | n/a | about 1.7 s |
| Encode / network / decode | | about 2.3 / 4.9 / 0.8 ms |
| Memory use of the tray app | | about 4 MB |
