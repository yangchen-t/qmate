#!/usr/bin/env python3
"""Minimal tests for the qmate client (no third-party deps)."""
import importlib.machinery
import importlib.util
import os
import subprocess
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
        # 短端口(如 "22")可能恰好出现在随机 base64 里,子串检查只对 >=4 位端口可靠
        if len(str(port)) >= 4:
            assert str(port) not in code, "plaintext port leaked into code"


def test_seal_deterministic(m):
    # seal 必须确定性:同一 host/port/user 反复生成配置不变(升级/重装不漂移)
    a = m.seal_conn("192.0.2.10", 2200, "qmate")
    b = m.seal_conn("192.0.2.10", 2200, "qmate")
    assert a == b, "seal should be deterministic for the same host/port/user"
    assert m.decrypt_conn(a) == ("192.0.2.10", 2200, "qmate"), "seal roundtrip mismatch"
    assert m.seal_conn("192.0.2.10", 2201, "qmate") != a, "different port should differ"
    assert m.seal_conn("192.0.2.11", 2200, "qmate") != a, "different host should differ"


def test_session_tag(m):
    # 日志 tag:必须与服务端 set_log_identity() 的 FNV-1a 32 位一致
    assert m.session_tag("7K9nhjsDMY5ehf6LN7ShzCrF4") == "25ee67ca"
    code = m.encrypt_conn("192.0.2.10", 5041, "7K9nhjsDMY5ehf6LN7ShzCrF4")
    assert m.tag_from_code(code) == (
        "25ee67ca", ("192.0.2.10", 5041, "7K9nhjsDMY5ehf6LN7ShzCrF4"))


def test_keycode_bytes(m):
    b = m.KEYC_BASE
    c, e = 0x400000000000, 0x200000000000  # KEYC_CTRL / KEYC_ESCAPE

    # 普通字符 / 控制字符直接透传
    assert m.keycode_to_bytes(ord("a")) == b"a"
    assert m.keycode_to_bytes(0x01) == b"\x01"

    # Ctrl-A / Ctrl-E:tmux 编码为 KEYC_CTRL|字母,必须还原成控制字节
    assert m.keycode_to_bytes(c | ord("a")) == b"\x01"
    assert m.keycode_to_bytes(c | ord("e")) == b"\x05"
    assert m.keycode_to_bytes(c | ord("?")) == b"\x7f"
    assert m.keycode_to_bytes(c | ord(" ")) == b"\x00"

    # Alt+键 = ESC 前缀
    assert m.keycode_to_bytes(e | ord("a")) == b"\x1ba"

    # 方向键:KEYC_UP=65 起
    assert m.keycode_to_bytes(b + 65) == b"\x1b[A"
    assert m.keycode_to_bytes(b + 66) == b"\x1b[B"
    assert m.keycode_to_bytes(b + 67) == b"\x1b[D"
    assert m.keycode_to_bytes(b + 68) == b"\x1b[C"
    # 带 ESCAPE 修饰的方向键(Alt+Up)
    assert m.keycode_to_bytes(e | (b + 65)) == b"\x1b\x1b[A"

    # 应用光标模式(zsh/ZLE):方向键回写 ESC O x
    m._app_cursor[0] = True
    try:
        assert m.keycode_to_bytes(b + 65) == b"\x1bOA"
        assert m.keycode_to_bytes(b + 66) == b"\x1bOB"
        assert m.keycode_to_bytes(b + 67) == b"\x1bOD"
        assert m.keycode_to_bytes(b + 68) == b"\x1bOC"
        assert m.keycode_to_bytes(b + 60) == b"\x1bOH"
        assert m.keycode_to_bytes(b + 61) == b"\x1bOF"
    finally:
        m._app_cursor[0] = False

    # Backspace / F1 / Delete
    assert m.keycode_to_bytes(b + 45) == b"\x7f"
    assert m.keycode_to_bytes(b + 46) == b"\x1bOP"
    assert m.keycode_to_bytes(b + 59) == b"\x1b[3~"


def test_human_size(m):
    assert m.human_size(0) == "0 B"
    assert m.human_size(504) == "504 B"
    assert m.human_size(223827) == "218.6 KB"
    assert m.human_size(5 * 1024 ** 3) == "5.0 GB"


def test_cli_help_completion():
    def run(*args):
        return subprocess.run([sys.executable, CLIENT, *args],
                              capture_output=True, text=True)

    r = run("help")
    assert r.returncode == 0 and "qmate join" in r.stdout
    assert "completion" in r.stdout and "send" in r.stdout

    r = run("completion", "bash")
    assert r.returncode == 0
    assert "complete -F _qmate_completion qmate" in r.stdout
    assert "join seal tag send recv ls rm" in r.stdout
    # 生成的 bash 脚本必须语法合法
    subprocess.run(["bash", "-n"], input=r.stdout, text=True, check=True)

    r = run("completion", "zsh")
    assert r.returncode == 0 and r.stdout.startswith("#compdef qmate")

    r = run("completion", "fish")
    assert r.returncode != 0


def main():
    m = load_client()
    test_conn_code_roundtrip(m)
    test_seal_deterministic(m)
    test_session_tag(m)
    test_keycode_bytes(m)
    test_human_size(m)
    test_cli_help_completion()
    print("qmate client tests: OK")


if __name__ == "__main__":
    main()
