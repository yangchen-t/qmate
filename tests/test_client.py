#!/usr/bin/env python3
"""Minimal tests for the qmate client (no third-party deps)."""
import importlib.machinery
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIENT = os.path.join(ROOT, "client", "qmate")


def load_client():
    loader = importlib.machinery.SourceFileLoader("qmate_client", CLIENT)
    spec = importlib.util.spec_from_loader("qmate_client", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def test_conn_code_roundtrip(m):
    cases = [
        ("192.0.2.10", 2200, "abcdef123"),
        ("example.com", 22, "ro-xyz789"),
    ]
    for host, port, token in cases:
        code = m.encrypt_conn(host, port, token)
        assert m.decrypt_conn(code) == (host, port, token), "roundtrip mismatch"
        assert host not in code, "plaintext host leaked into code"
        assert str(port) not in code, "plaintext port leaked into code"


def main():
    m = load_client()
    test_conn_code_roundtrip(m)
    print("qmate client tests: OK")


if __name__ == "__main__":
    main()
