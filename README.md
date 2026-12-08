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
├── tests/            # client tests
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

## Features

- **Encrypted connection codes** — no server address/port in the printed string.
- **Sealed config** — `~/.qmate.conf` can store the address/port encrypted.
- **Prompt marker** — shared shell prompt shows `[qmate]` (works with starship/p10k).
- **Cursor** — forced visible, blinking red; clamped when terminal sizes differ.
- **History** — no alternate screen; use terminal `Shift+PageUp` / wheel.
- **Paste** — multi-line paste becomes one bracketed paste (not executed line-by-line).
- **Join hint** — brief on-join hint.

## Known limitations

- `TODO/FIXME` markers from the upstream tmux/tmate code remain in a few places
  (4 occurrences under `src/`) — see the source for details.
- Some legacy autotools macro warnings (`AC_HELP_STRING`, `AC_TRY_LINK`) appear
  during `configure`; they do not affect the build.
- C-level unit tests are not implemented yet (only client tests + build smoke).

## Security

- Transport encryption is provided by SSH; server identity is verified via
  host-key fingerprints in `~/.qmate.conf`.
- Connection codes and sealed config use a **built-in key** — obfuscation to hide
  the address/port, **not end-to-end encryption**. See [SECURITY.md](SECURITY.md).
- `keys/` contains private host keys — never commit (ignored by `.gitignore`).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## License

Released under the **ISC** license (the tmux core is ISC). The `qmate-*` protocol
code is derived from tmate — whose upstream README declares the **MIT** license
(the upstream repo has no separate LICENSE file). See [LICENSE](LICENSE) and
[NOTICE](NOTICE).
