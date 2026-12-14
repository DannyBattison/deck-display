# Troubleshooting

The log is at `%LOCALAPPDATA%\DeckDisplay\log.txt` (tray menu → **Open log**). Every decision the app makes is written there with a timestamp.

## My monitors stayed off

Try these in order:

1. Tray icon → **Restore displays now**.
2. Press **Win+R**, run `"%LOCALAPPDATA%\DeckDisplay\DeckDisplay.exe" --restore`.
3. Press **Win+P**, then choose **Extend** (Down, Enter).
4. Start DeckDisplay again. If it finds a leftover "stream running" marker it restores your layout before doing anything else.
5. Restart the PC.

Then please look at the log and open an issue with the last 30 lines.

## The game still opens on my real monitor

- Check the tray icon exists and **Automatic switching** is ticked.
- Look in the log for `stream signal: UDP 27031 opened`. If it never appears, Steam isn't opening that port on your version. Please open an issue.
- Look for `switch to virtual display only: ok`. If it says `FAILED` or `virtual display driver not found`, the virtual display isn't working (see below).

## "Setup needed" or the virtual display driver is missing

- Tray icon → **Run setup...**, or run `DeckDisplay.exe --setup`.
- If Windows showed a "trust this publisher" prompt and you dismissed it, the install times out. Run setup again and choose **Install**.
- If your network blocks github.com, download `VirtualDisplayDriver-x64.Driver.Only.zip` from the [release the app is pinned to](https://github.com/VirtualDrivers/Virtual-Display-Driver/releases/tag/26.12.3) yourself and run `DeckDisplay.exe --install-vdd --vdd-package C:\path\to\that.zip` from an administrator prompt. The checksum is still verified.
- To remove the driver again: `DeckDisplay.exe --uninstall-vdd` from an administrator prompt.

## The picture still has black bars

- A thin letterbox is normal: the Deck's screen is 16:10 and most games draw 16:9. Many games offer a 1280×800 resolution now; pick it.
- Big bars at the very start of a stream are usually a game launcher window, which is a different size from the game itself.

## The picture is blocky or soft

Set **Limit bandwidth** on the Deck to **Unlimited** (see the README). "Automatic" can settle on a very low bitrate and stay there.

## My mouse is stuck in a small box after a game

Some games confine the cursor and don't release it when Steam closes them. DeckDisplay releases it when a stream ends. If it still happens, restoring displays from the tray menu releases it too.

## Antivirus warnings

DeckDisplay is an unsigned program that switches displays and installs a driver, which is the kind of thing antivirus tools look at. It's open source: build it yourself with `build.bat` if you'd rather not trust the release binary. The release also ships a `.sha256` file so you can check your download.

## Stop it completely

Tray icon → **Exit** (it restores your monitors first if a stream is running). To remove it: untick **Start with Windows**, delete `%LOCALAPPDATA%\DeckDisplay`, and optionally run `DeckDisplay.exe --uninstall-vdd` first.
