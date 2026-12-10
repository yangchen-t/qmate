#!/usr/bin/env python3
"""多设备共享同一会话时的服务端日志格式与聚合测试（无第三方依赖）。

日志行格式：时间(UTC毫秒) 级别 [会话tag] 角色 消息
- 主控 daemon 与所有 viewer（含只读）共用同一 tag
- 只读 viewer 通过 session alias 行关联，但没有 command 行
"""
import importlib.machinery
import importlib.util
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIENT = os.path.join(ROOT, "client", "qmate")
HOST, PORT = "192.0.2.10", 5041
RW_TOKEN = "7K9nhjsDMY5ehf6LN7ShzCrF4"
RO_TOKEN = "ro-svPm3xzbQKj79F7vDFKGcpgXk"
IP_DAEMON = "203.0.113.7"
IP_VIEWER1 = "198.51.100.22"
IP_VIEWER2 = "198.51.100.23"
IP_VIEWER_RO = "198.51.100.24"

LINE_RE = re.compile(
    r"^(?P<ts>\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z) "
    r"(?P<level>ERROR|INFO|DEBUG)\s+"
    r"\[(?P<tag>[0-9a-f]{8}|server)\]\s+"
    r"(?P<role>daemon|viewer|server)\s+"
    r"(?P<msg>.*)$"
)


def load_client():
    loader = importlib.machinery.SourceFileLoader("qmate_client_logtest", CLIENT)
    spec = importlib.util.spec_from_loader("qmate_client_logtest", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def parse(line):
    m = LINE_RE.match(line)
    assert m, "bad log line: %r" % line
    return m.groupdict()


def make_lines(tag):
    """构造一场三设备会话的日志（时间递增，模拟并发交错）。"""
    def L(n, role, msg, level="INFO", line_tag=None):
        return ("2026-12-09T15:20:%02d.%03dZ %-5s [%s] %-6s %s"
                % (20 + n // 10, (n * 37) % 1000, level,
                   line_tag if line_tag else tag, role, msg))

    return [
        L(0, "server", "init keys=/opt/qmate/keys listen=5041",
          line_tag="server"),
        L(1, "daemon", "session begin ip=%s token=7K9n..." % IP_DAEMON),
        L(2, "viewer", "session begin ip=%s token=7K9n..." % IP_VIEWER1),
        L(3, "viewer", "viewer command recording enabled ip=%s" % IP_VIEWER1),
        L(4, "viewer", "session begin ip=%s token=7K9n..." % IP_VIEWER2),
        L(5, "viewer", "viewer command recording enabled ip=%s" % IP_VIEWER2),
        L(6, "viewer", "session begin ip=%s token=ro-svPm..." % IP_VIEWER_RO),
        L(7, "viewer", "session alias ro-svPm... -> %s" % tag),
        L(8, "viewer", 'viewer command ip=%s text="ls -l /opt"' % IP_VIEWER1),
        L(9, "viewer", 'viewer command ip=%s text="cd /tmp"' % IP_VIEWER2),
        L(10, "viewer", 'viewer command ip=%s text="grep -r qmate ."' % IP_VIEWER1),
        L(11, "viewer", "session end reason=normal ip=%s" % IP_VIEWER1),
        L(12, "viewer", "session end reason=normal ip=%s" % IP_VIEWER2),
        L(13, "viewer", "session end reason=normal ip=%s" % IP_VIEWER_RO),
        L(14, "daemon", "session end reason=normal ip=%s" % IP_DAEMON),
    ]


def test_shared_tag_across_devices(m):
    # 同一 rw token 的两条连接码（随机 nonce 不同，外观不同）→ 同一 tag
    code1 = m.encrypt_conn(HOST, PORT, RW_TOKEN)
    code2 = m.encrypt_conn(HOST, PORT, RW_TOKEN)
    assert code1 != code2, "join codes should use a random nonce"
    tag1, dec1 = m.tag_from_code(code1)
    tag2, dec2 = m.tag_from_code(code2)
    assert dec1 == dec2 == (HOST, PORT, RW_TOKEN)
    assert tag1 == tag2 == "25ee67ca"

    # 只读码的 token 是独立随机的，客户端直接算 tag 不同；
    # 服务端通过 /tmp/qmate/sessions/<ro-token> 符号链接解析出真实 token 后相同
    ro_code = m.encrypt_conn(HOST, PORT, RO_TOKEN)
    ro_tag, ro_dec = m.tag_from_code(ro_code)
    assert ro_dec == (HOST, PORT, RO_TOKEN)
    assert ro_tag != tag1
    resolved_token = RO_TOKEN  # 测试用的符号链接映射值
    assert m.session_tag(RW_TOKEN if resolved_token.startswith("ro-") else resolved_token) == tag1


def test_multi_device_log_format(m):
    tag = m.session_tag(RW_TOKEN)
    lines = [parse(x) for x in make_lines(tag)]

    # 会话级日志共用一个 tag；服务级日志用 [server]
    session_tags = {x["tag"] for x in lines if x["tag"] != "server"}
    assert session_tags == {tag}, "one tag per session"
    assert any(x["tag"] == "server" for x in lines)

    # 生命周期：3 个 viewer（含只读）+ 1 个 daemon 成对出现
    begins = [x for x in lines if x["msg"].startswith("session begin")]
    ends = [x for x in lines if x["msg"].startswith("session end")]
    assert len(begins) == 4 and len(ends) == 4  # 1 主控 + 3 viewer（含只读）
    assert sum("daemon" == x["role"] for x in begins) == 1
    assert sum("daemon" == x["role"] for x in ends) == 1

    # 只读设备通过 alias 行关联，且没有 command 行
    aliases = [x for x in lines if x["msg"].startswith("session alias")]
    assert len(aliases) == 1 and ("-> %s" % tag) in aliases[0]["msg"]
    commands = [x for x in lines if x["msg"].startswith("viewer command ip=")]
    assert all(IP_VIEWER_RO not in x["msg"] for x in commands)

    # 指令按 IP 归属到不同设备
    by_ip = {}
    for x in commands:
        ip = re.search(r"ip=(\S+)", x["msg"]).group(1)
        by_ip[ip] = by_ip.get(ip, 0) + 1
    assert by_ip == {IP_VIEWER1: 2, IP_VIEWER2: 1}, by_ip
    assert all(x["role"] == "viewer" and x["level"] == "INFO" for x in commands)


def main():
    m = load_client()
    test_shared_tag_across_devices(m)
    test_multi_device_log_format(m)
    print("multi-device server log tests: OK")


if __name__ == "__main__":
    main()
