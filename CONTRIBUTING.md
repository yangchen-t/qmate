# Contributing to qmate

Thanks for your interest in qmate!

## Reporting bugs

- Use GitHub issues. Include OS/distro, qmate version, steps to reproduce, and
  relevant logs: native mode `journalctl -u qmate-server`, Docker fallback
  `docker logs qmate-server`, plus client stderr.
- For **security** issues do NOT open a public issue — see [SECURITY.md](SECURITY.md).

## Development

- Build server: `./build.sh` (or `docker build -f docker/Dockerfile .`).
- Client: `client/qmate` — Python 3 **standard library only** + OpenSSH; keep it dependency-free.
- Tests (run before sending a PR):
  ```sh
  python3 tests/test_client.py       # codec/seal/tag/keys/help/completion
  python3 tests/test_server_log.py   # multi-device log format
  python3 tests/test_file_client.py  # send/recv/ls/rm end-to-end
  ```
  The same commands run in CI.
- Layout: C sources under `src/`, client under `client/`, scripts under `scripts/`, docs under `docs/`.

## Pull requests

- Keep changes focused; describe the problem and the fix.
- Build and verify the server actually starts: `scripts/deploy-server.sh`, then
  `systemctl status qmate-server` / `journalctl -u qmate-server` (native mode)
  or `docker logs` (Docker fallback). Check the advertised address/port in the
  printed client config matches what the service actually listens on.
- Preserve existing copyright headers (tmux: ISC, tmate: MIT). See [NOTICE](NOTICE).
- Update documentation when behavior changes.

## Coding style

- C: follow the existing tmux style (tabs, K&R braces).
- Python: standard library only; readable and dependency-free.
