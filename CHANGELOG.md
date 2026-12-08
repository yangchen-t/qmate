# Changelog

All notable changes to qmate are documented here.
Format based on [Keep a Changelog](https://keepachangelog.com/); versioning: [SemVer](https://semver.org/).

## [0.1.0] - 2026-12-08

### Added
- Self-contained build tree (`src/`, `client/`, `scripts/`, `docker/`, `docs/`, `dist/`).
- `qmate` client: encrypted connection codes (`qmate join`), sealed config
  (`qmate seal`), built-in msgpack codec (no pip deps).
- Shared-session prompt marker `[qmate]` (bash/zsh, works with starship/p10k).
- Visible blinking red cursor; cursor clamp for mismatched terminal sizes.
- History scrolling via terminal scrollback (no alternate screen).
- Multi-line paste as a single bracketed-paste (no line-by-line execution).
- Short on-join hint; host-key fingerprint verification (MITM protection).
- `scripts/deploy-server.sh` outputs sealed (encrypted) client config.

### Security
- Removed all `tmate` compatibility aliases (subsystem, options, env vars, StatsD prefix).
