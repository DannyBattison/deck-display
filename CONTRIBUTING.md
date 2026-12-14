# Contributing

Thanks for taking a look. This is a small project, so the process is light.

## Before you open a pull request

1. Build and run the tests:
   ```
   build.bat
   scripts\test.ps1
   ```
   Everything must pass. The integration test uses `--dry-run`, so it never changes your displays.
2. Put new decision-making code in `src/logic.c` with a unit test in `tests/test_logic.c`. That file has no Windows calls on purpose, so it can be tested without hardware. Code that talks to Windows (display switching, the installer) goes in the other files.
3. Keep the tray app lightweight: no new background threads that poll, no new dependencies.
4. If you change anything that switches displays or installs the driver, say how you tested it. Those paths need real hardware, so describe your setup in the pull request.

## Reporting a bug

Please include:
- Windows version, GPU, and how many monitors you have
- the Steam client you're streaming to
- the last 30 lines of `%LOCALAPPDATA%\DeckDisplay\log.txt`

## Ideas that would help

- Testing on AMD and Intel GPUs, and on laptops.
- A way to bring the real monitors back a few seconds after the game launches (an optional mode).
- Other streaming clients.
