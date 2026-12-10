# Security Policy

## Reporting a vulnerability

Please report security issues **privately** (GitHub Security Advisory or email the
maintainer). Do not open a public issue for undisclosed vulnerabilities.

## Design notes and limitations

- **Transport encryption** is provided by SSH (libssh server / OpenSSH client).
- **Server identity** is verified via host-key fingerprints configured in `~/.qmate.conf`.
  Transport encryption alone only secures the channel; the fingerprint pins *who*
  is on the other end (ARP/DNS/route hijack would otherwise be invisible).
  Verification is **silent on success**; on mismatch the client prints a detailed
  diagnosis and refuses to connect. A missing fingerprint prints a MITM warning
  and is not recommended.
- **Addressing vs identity**: the host/port carried by `qmate seal` (or plaintext
  config) only decides *where* to connect; the fingerprint two lines decide
  *which server*. Changing the server port leaves the fingerprints unchanged.
- **Session token** is the SSH username. Default auth is `none`; use the server
  `-A` option to require `authorized_keys`.
- **Connection code (`qmate join`) and sealed config (`qmate seal`)** use a
  *built-in key*: this is **obfuscation** to keep the server address/port out of
  screenshots and plain config, **not end-to-end encryption**. Anyone with the
  source and the code can decode it. Do not treat it as confidentiality.
  `seal` is deterministic (same input, same value — this is a stability feature,
  not a security one); join codes use a fresh random nonce per session.
- **Viewer command audit** is enabled by default: read-write viewers' keystrokes
  are assembled into command lines and written to the server log with the session
  tag; viewers see a notice on connect. Disable with
  `QMATES_RECORD_VIEWER_COMMANDS=0`. Recorded text may contain secrets.
- **File transfer** requires a live session token (connection code); read-only
  tokens may only list/download. Files live in the global `~/qmate-files` store,
  so **any valid session token can list/download/delete files uploaded by other
  sessions**; the log records which session tag performed each operation. Files
  persist after a session ends.
- Keep `~/.qmate.conf`, tokens, and the server `keys/` directory private.
  `keys/` contains SSH host **private keys** and must never be committed.
