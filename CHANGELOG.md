# Changelog

Releases are published automatically for every commit that reaches `main`; the version is `VERSION` plus the build number (for example `v1.0.7`). The notes for each release are on the [releases page](https://github.com/DannyBattison/deck-display/releases).

## Unreleased

- Windows are no longer left tiny after a stream. DeckDisplay remembers every window's position, size and maximized/minimized state before switching to the virtual display and restores them after your monitors come back (two passes, to catch apps that move themselves during the change).

## 1.0

First public version.

- Switches to a virtual display (and turns the real monitors off) while a Steam Remote Play stream runs, and restores your layout afterwards.
- Follows the client's resolution, read from Steam's log.
- First-run setup installs the Virtual Display Driver (pinned release, checksum and signature checked), names it **DeckDisplay**, and offers to start with Windows.
- Tray icon with automatic switching toggle, start with Windows, restore now, open log.
- Command line: `--dry-run`, `--restore`, `--setup`, `--install-vdd`, `--uninstall-vdd`.
- Unit tests, a dry-run integration test, and CI that builds, tests, measures coverage and publishes a release.
