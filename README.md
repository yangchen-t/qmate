# qmate — terminal sharing over SSH

qmate is a terminal-sharing service built on the **tmux** core (derived from
[tmate](https://tmate.io)). One machine shares its shell; other machines join the
**same** terminal over SSH.

This directory is a **self-contained build tree**: it contains everything needed
to build `qmate-ssh-server`, and can be copied elsewhere and built independently.

> 中文说明见 [README.zh.md](README.zh.md)。

## Components

| Component | Description |
| --------- | ----------- |
| `qmate-ssh-server` | Server (Docker image or built from source) |
| `client/qmate` | Client (Python: start sharing / join via code / seal config) |
| `scripts/deploy-server.sh` | One-command server deployment |
| `scripts/create_keys.sh` | Generate SSH host keys |
| `docker/Dockerfile` | Build the server image |
| `tests/` | Client, server-log and file-transfer tests (stdlib only) |
| `docs/DEPLOY.md` | Full deployment guide |
| `docs/LOCAL_SERVER_SETUP.md` | Local setup notes |

## Directory layout

```text
qmate/
├── build.sh  autogen.sh  configure.ac  Makefile.am   # build entry (at root)
├── src/              # all C sources (tmux core + qmate-*.c/.h)
├── compat/           # portability layer
├── client/           # qmate client (Python)
├── scripts/          # deploy-server.sh / create_keys.sh
├── docker/           # Dockerfile / Dockerfile.dev / docker-entrypoint.sh
├── docs/             # DEPLOY.md / LOCAL_SERVER_SETUP.md
├── tests/            # client / server-log / file-transfer tests
├── dist/             # qmate-ssh-server.tar (not committed)
├── keys/             # server host keys (generated; never commit)
└── logo/ monitor/ presentations/ tools/   # tmux resources
```

## Build the server

Dependencies: gcc/clang, autoconf (2.65+), automake (1.14+), pkg-config, make,
libevent, ncurses, msgpack-c (1.2.0+), libssh (0.7.0+).

```sh
# Debian/Ubuntu
sudo apt-get install -y build-essential autoconf automake pkg-config \
    libmsgpack-dev libssh-dev libevent-dev libncurses-dev

# Alpine
apk add --no-cache autoconf automake pkgconf msgpack-c-dev libssh-dev \
    libevent-dev ncurses-dev gcc make musl-dev linux-headers
```

```sh
./build.sh                 # release
./build.sh debug           # debug
docker build -f docker/Dockerfile -t qmate-ssh-server .   # Docker
```

The binary is `./qmate-ssh-server`; `qmate-slave` is a symlink to it.

## Client (`qmate`)

Requires **Python 3 standard library only** + OpenSSH client — no pip packages.

```sh
cp client/qmate /usr/local/bin/qmate
```

### Configure `~/.qmate.conf`

Plain:

```text
set -g qmates-server-host 192.0.2.10
set -g qmates-server-port 2200
set -g qmates-server-user qmate
set -g qmates-server-rsa-fingerprint SHA256:...
set -g qmates-server-ed25519-fingerprint SHA256:...
```

Encrypted (address/port not stored in plaintext):

```sh
qmate seal 192.0.2.10 2200 qmate     # prints: set -g qmates-server-sealed <code>
```

### Start sharing

```sh
qmate
```

It prints **encrypted connection codes** like `qmate join <code>` (read-write and
read-only) instead of exposing the server address/port.

### Join from another machine

```sh
qmate join <code>       # read-write
qmate join <ro-code>    # read-only
```

qmate decodes host/port/token and connects with ssh.

### File transfer

Files are transferred through the `qmate-file` SSH subsystem. Operations
require a **live session token** (the code from `qmate join`), so they only work
while sharing is active; read-only tokens may list/download but not upload or
delete. Files live in `~/qmate-files/` on the server (5 GB total quota, no
per-file limit, override with `QMATES_FILE_DIR` / `QMATES_FILE_QUOTA`):

```sh
qmate send ./a.sh -j <code>        # upload
qmate ls -j <code>                 # list (aligned columns, B/KB/MB/GB)
qmate recv a.sh ./a.sh -j <code>   # download
qmate rm a.sh -j <code>            # delete

qmate ls -t <token>                # token instead of a code
```

File names are limited to letters, digits, dot, underscore and dash (path
traversal protection). Every operation is logged with the session tag, so
uploads/deletes appear next to the session's other events.

### Help and shell completion

```sh
qmate help                        # subcommands + options
source <(qmate completion bash)   # bash completion
source <(qmate completion zsh)    # zsh completion (needs compinit)
```

To find which server-log tag a connection code belongs to:

```sh
qmate tag <code|token>    # prints: session tag: 25ee67ca
```

## Features

- **Encrypted connection codes** — no server address/port in the printed string; codes stay random per session.
- **Sealed config** — `~/.qmate.conf` can store the address/port encrypted; deterministic for a given host/port/user.
- **Host-key verification** — silent on success, detailed refusal on mismatch. Port decides *where* to connect, fingerprint decides *who*.
- **Prompt marker** — shared shell prompt shows `[qmate]` (works with starship/p10k).
- **Cursor** — forced visible, blinking red; clamped when terminal sizes differ.
- **Sizing** — shared size follows all viewers (smallest wins, RO included) and
  falls back to the initiator's terminal when no valid viewer size exists, then
  80x24. `QMATES_RESIZE_MODE` can switch to `initiator` or `off` (debug).
- **Keys** — `Ctrl-A`/`Ctrl-E`, `Alt+key`, and arrow keys under the application
  cursor mode (DECCKM, common in zsh/ZLE) are translated correctly.
- **File transfer** — `qmate send/recv/ls/rm` bound to a live session token.
- **History** — no alternate screen; use terminal `Shift+PageUp` / wheel.
- **Paste** — multi-line paste becomes one bracketed paste (not executed line-by-line).
- **Join hint** — brief on-join hint.

## Known limitations

- `TODO/FIXME` markers from the upstream tmux/tmate code remain in a few places
  (4 occurrences under `src/`) — see the source for details.
- Some legacy autotools macro warnings (`AC_HELP_STRING`, `AC_TRY_LINK`) appear
  during `configure`; they do not affect the build.
- C-level unit tests are not implemented yet (client/server-log/file Python tests
  + build smoke only).

## Security

- Transport encryption is provided by SSH; server identity is verified via
  host-key fingerprints in `~/.qmate.conf`.
- Connection codes and sealed config use a **built-in key** — obfuscation to hide
  the address/port, **not end-to-end encryption**. See [SECURITY.md](SECURITY.md).
- Viewer command auditing is **on by default** (logged with the session tag;
  viewers are notified on connect). Set `QMATES_RECORD_VIEWER_COMMANDS=0` to
  disable — see [docs/DEPLOY.md](docs/DEPLOY.md), section 7.3.
- File transfer requires a live session token; the `~/qmate-files` store is
  shared across sessions, so any valid token can reach other sessions' files.
- `keys/` contains private host keys — never commit (ignored by `.gitignore`).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## License

Released under the **ISC** license (the tmux core is ISC). The `qmate-*` protocol
code is derived from tmate — whose upstream README declares the **MIT** license
(the upstream repo has no separate LICENSE file). See [LICENSE](LICENSE) and
[NOTICE](NOTICE).
