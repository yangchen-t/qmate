# Contributing to qmate

Thanks for your interest in qmate!

## Reporting bugs

- Use GitHub issues. Include OS/distro, qmate version, steps to reproduce, and
  relevant logs (`docker logs qmate-server`, server stderr).
- For **security** issues do NOT open a public issue — see [SECURITY.md](SECURITY.md).

## Development

- Build server: `./build.sh` (or `docker build -f docker/Dockerfile .`).
- Client: `client/qmate` — Python 3 **standard library only** + OpenSSH; keep it dependency-free.
- Layout: C sources under `src/`, client under `client/`, scripts under `scripts/`, docs under `docs/`.

## Pull requests

- Keep changes focused; describe the problem and the fix.
- Build and verify the server actually starts (`scripts/deploy-server.sh`, then check `docker logs`).
- Preserve existing copyright headers (tmux: ISC, tmate: MIT). See [NOTICE](NOTICE).
- Update documentation when behavior changes.

## Coding style

- C: follow the existing tmux style (tabs, K&R braces).
- Python: standard library only; readable and dependency-free.
