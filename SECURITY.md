# Security Policy

## Reporting a vulnerability

Please report security issues **privately** (GitHub Security Advisory or email the
maintainer). Do not open a public issue for undisclosed vulnerabilities.

## Design notes and limitations

- **Transport encryption** is provided by SSH (libssh server / OpenSSH client).
- **Server identity** is verified via host-key fingerprints configured in `~/.qmate.conf`.
- **Session token** is the SSH username. Default auth is `none`; use the server
  `-A` option to require `authorized_keys`.
- **Connection code (`qmate join`) and sealed config (`qmate seal`)** use a
  *built-in key*: this is **obfuscation** to keep the server address/port out of
  screenshots and plain config, **not end-to-end encryption**. Anyone with the
  source and the code can decode it. Do not treat it as confidentiality.
- Keep `~/.qmate.conf`, tokens, and the server `keys/` directory private.
  `keys/` contains SSH host **private keys** and must never be committed.
