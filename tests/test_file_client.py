#!/usr/bin/env python3
"""qmate send/recv/ls/rm 的端到端测试：用 fake ssh + 内存文件服务模拟
subsystem 'qmate-file'，验证客户端协议（无需真实服务端/网络）。"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIENT = os.path.join(ROOT, "client", "qmate")

FAKE_SSH = r'''#!/usr/bin/env python3
import os, re, sys, pathlib
store = pathlib.Path(os.environ["QMATE_TEST_STORE"])
store.mkdir(parents=True, exist_ok=True)

user = sys.argv[-2].split("@")[0] if len(sys.argv) >= 2 else ""
read_only = user.startswith("ro-")

def line(s):
    sys.stdout.write(s + "\n"); sys.stdout.flush()

def readline():
    return sys.stdin.readline().rstrip("\r\n")

line("READY")
while True:
    cmd = readline()
    if not cmd:
        break
    if cmd.startswith("PUT "):
        if read_only:
            line("ERR readonly"); continue
        parts = cmd.split()
        name, size = parts[1], int(parts[2])
        if not re.fullmatch(r"[A-Za-z0-9._-]+", name):
            line("ERR invalid-name"); continue
        if size > 5 * 1024**3:
            line("ERR quota"); continue
        line("OK")
        left = size
        with open(store / name, "wb") as f:
            while left:
                chunk = sys.stdin.buffer.read(min(left, 65536))
                if not chunk:
                    break
                f.write(chunk); left -= len(chunk)
        line("DONE" if left == 0 else "ERR incomplete")
    elif cmd.startswith("GET "):
        name = cmd.split()[1]
        p = store / name
        if not p.is_file():
            line("ERR not-found"); continue
        data = p.read_bytes()
        line("SIZE %d" % len(data))
        sys.stdout.buffer.write(data); sys.stdout.buffer.flush()
    elif cmd == "LIST":
        for p in sorted(store.iterdir()):
            if p.is_file():
                line("%s\t%d" % (p.name, p.stat().st_size))
        line("END")
    elif cmd.startswith("DEL "):
        if read_only:
            line("ERR readonly"); continue
        name = cmd.split()[1]
        p = store / name
        if not p.is_file():
            line("ERR not-found"); continue
        p.unlink(); line("OK")
    elif cmd == "QUIT":
        break
    else:
        line("ERR unknown-command")
'''


def run(tmp, *args):
    env = os.environ.copy()
    env["PATH"] = tmp + os.pathsep + env["PATH"]
    env["QMATE_TEST_STORE"] = os.path.join(tmp, "store")
    return subprocess.run([sys.executable, CLIENT, "-c",
                           os.path.join(tmp, "qmate.conf"), *args],
                          env=env, capture_output=True, text=True, timeout=20)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        fake = os.path.join(tmp, "ssh")
        with open(fake, "w") as f:
            f.write(FAKE_SSH)
        os.chmod(fake, 0o755)
        # 无指纹配置 -> verify_host_key 静默降级，不调用 ssh-keyscan
        with open(os.path.join(tmp, "qmate.conf"), "w") as f:
            f.write("set -g qmates-server-host 127.0.0.1\n")
            f.write("set -g qmates-server-port 5041\n")

        src = os.path.join(tmp, "hello.sh")
        with open(src, "wb") as f:
            f.write(b"#!/bin/sh\necho hello\n" * 1000)
        token = "TestToken123"

        # 未提供 token/连接码 -> 必须拒绝
        r = run(tmp, "ls")
        assert r.returncode != 0 and "token" in r.stderr, (r.stdout, r.stderr)

        r = run(tmp, "send", src, "-t", token)
        assert r.returncode == 0, (r.stdout, r.stderr)
        assert "已上传 hello.sh" in r.stdout, r.stdout

        r = run(tmp, "ls", "-t", token)
        assert r.returncode == 0, (r.stdout, r.stderr)
        assert "hello.sh" in r.stdout and "KB" in r.stdout, r.stdout

        dst = os.path.join(tmp, "downloaded.sh")
        r = run(tmp, "recv", "hello.sh", dst, "-t", token)
        assert r.returncode == 0, (r.stdout, r.stderr)
        assert open(dst, "rb").read() == open(src, "rb").read()

        # 连接码等价于 host/port/token 三件套
        import importlib.machinery
        cl = importlib.machinery.SourceFileLoader(
            "qm_file_test", CLIENT).load_module()
        code = cl.encrypt_conn("127.0.0.1", 5041, token)
        r = run(tmp, "ls", "-j", code)
        assert r.returncode == 0 and "hello.sh" in r.stdout, (r.stdout, r.stderr)

        # 只读 token 只能查看/下载，不能上传或删除
        r = run(tmp, "send", src, "-t", "ro-" + token)
        assert r.returncode != 0 and "readonly" in r.stderr, (r.stdout, r.stderr)

        r = run(tmp, "rm", "hello.sh", "-t", token)
        assert r.returncode == 0, (r.stdout, r.stderr)
        assert "已删除 hello.sh" in r.stdout, r.stdout

        r = run(tmp, "ls", "-t", token)
        assert r.returncode == 0 and "hello.sh" not in r.stdout, r.stdout

        # 非法文件名应本地拒绝
        r = run(tmp, "recv", "../bad", "-t", token)
        assert r.returncode != 0

    print("file client tests: OK")


if __name__ == "__main__":
    main()
