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
- `qmate seal` is deterministic: same host/port/user always yields the same
  sealed value (config does not drift across reinstalls/upgrades); join codes
  stay random per session.
- `qmate tag <code|token>` computes the server-log session tag from a connection
  code (FNV-1a of the token), avoiding manual hash calculation.
- `qmate ls` aligns name/size columns and prints human-readable sizes
  (B/KB/MB/GB, 1024-based) instead of raw byte counts.
- `qmate help` shows all subcommands/options; `qmate completion bash|zsh` prints
  a shell completion script (subcommands, options, file paths).
- Viewer command audit: viewer keystrokes are assembled into readable command
  lines and logged with the session tag; viewers are notified on connect.
  Enabled by default; `QMATES_RECORD_VIEWER_COMMANDS=0` disables it.
- File transfer via the `qmate-file` SSH subsystem: `qmate send/recv/ls/rm`
  bound to a **live session token** (`-j <code>` or `-t <token>`; read-only
  tokens may only list/download), server-side store in `~/qmate-files` (5 GB
  total quota, no per-file limit, configurable via
  `QMATES_FILE_DIR`/`QMATES_FILE_QUOTA`), path-safe names, audit logs sharing
  the session tag, and `tests/test_file_client.py` end-to-end coverage.
- `tests/test_server_log.py`: multi-device log tests (tag sharing across daemon
  and viewers, read-only alias, per-IP command attribution); wired into CI.
- Server deploys natively when a built/ shipped `qmate-ssh-server` binary is
  present: systemd unit (boot enable + restart on failure) or nohup fallback,
  with Docker only as fallback.

### Changed
- `QMATES_RESIZE_MODE=viewer|initiator|off` selects the sizing strategy
  (`viewer` default; `off` restores the old no-resize behaviour for debugging).
- Server logs are self-contained (`timestamp level [session-id] role message`):
  one stable FNV-1a-derived tag per session shared by daemon and all viewers,
  including read-only viewers (their `ro-<token>` is resolved through the
  session symlink to derive the real session tag, with a `session alias` log
  line), explicit `session begin`/`end` markers, `[server]` tag for global
  events, no tag drift on websocket rename.
- Fingerprint verification is silent on success; detailed diagnosis only on mismatch.

### Fixed
- QMATES sizing now resizes the pane as well as the window; previously
  `layout_resize` was skipped and `window_resize` only changed the window, so
  window/pane size mismatch produced garbled output (dots) for viewers.
- Terminal sizing is viewer-driven: shared size = smallest of **all** viewers
  (read-write and read-only), applied to the tmux pane and the initiator's PTY;
  with no viewers it falls back to the initiator's size. Unavailable or insane
  sizes (0/1, oversized) are ignored and fall back to the initiator's size, then
  80x24, so a bad viewer tty size can never blank the screen.
- Key translation dropped modified ASCII keys (`KEYC_CTRL`/`KEYC_ESCAPE` + letter):
  Ctrl-A, Ctrl-E and Alt/arrow combinations now produce the right control bytes,
  restored from the modifier bits instead of being looked up as special keys.
  Arrow keys follow the local shell's application-cursor mode (DECCKM, zsh/ZLE).
- Client test race: short port substrings no longer cause false "plaintext leaked"
  assertions on random base64 codes.

### Security
- Removed all `tmate` compatibility aliases (subsystem, options, env vars, StatsD prefix).
