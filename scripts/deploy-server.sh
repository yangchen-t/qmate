#!/bin/sh
# qmate 服务端部署脚本
#
# 两种模式,自动选择:
#   1. 原生模式(推荐):包内带 CI 预编译二进制 bin/qmate-ssh-server 时直接运行,
#      不需要 docker;优先用 systemd 管理(开机自启/崩溃重启),无 systemd 时
#      退化为 nohup 后台进程 + pidfile。
#   2. docker 回退:没有二进制时,用已有镜像/QMATES_IMAGE_TAR 导入的镜像起容器。
#
# 用法:
#   QMATES_HOSTNAME=1.2.3.4 QMATES_PORT_ADVERTISE=2200 ./deploy-server.sh
# QMATES_HOSTNAME 必须是客户端能访问的地址（IP 或可解析域名），
# 不要用 hostname -f 的结果——那通常只是 /etc/hosts 里的 127.0.1.1，别的机器连不上。
set -eu

cd "$(dirname "$0")/.."

BASE=$PWD
# 预编译二进制优先(发行包 bin/),源码构建产物(qmate-ssh-server)同样可直接原生运行
BIN=$BASE/bin/qmate-ssh-server
if [ ! -x "$BIN" ] && [ -x "$BASE/qmate-ssh-server" ]; then
    BIN=$BASE/qmate-ssh-server
fi

# 对外地址:优先取环境变量,否则探测第一个非 docker 网桥的局域网 IPv4
if [ -n "${QMATES_HOSTNAME:-}" ]; then
    HOSTNAME=$QMATES_HOSTNAME
else
    HOSTNAME=$(hostname -I 2>/dev/null | tr ' ' '\n' | grep -E '^192\.168\.|^10\.|^172\.(1[6-9]|2[0-9]|3[01])\.' | grep -v -E '^172\.(1[7-9]|2[0-5])\.0\.1$' | head -1 || true)
    if [ -z "$HOSTNAME" ]; then
        HOSTNAME=$(hostname -f 2>/dev/null || hostname)
        echo "警告: 未能自动检测局域网 IP,暂用 hostname '$HOSTNAME'。" >&2
        echo "      如果客户端连不上,请用 QMATES_HOSTNAME=<服务端IP> 重新运行。" >&2
    fi
fi
# 原生模式没有容器端口映射,监听端口=对外端口:未显式给 LISTEN 时跟随 ADVERTISE
PORT=${QMATES_PORT_LISTEN:-${QMATES_PORT_ADVERTISE:-2200}}
ADVERTISE=${QMATES_PORT_ADVERTISE:-$PORT}
KEYS_DIR=${QMATES_KEYS_DIR:-$BASE/keys}
CONTAINER=${QMATES_CONTAINER:-qmate-server}

die() { echo "deploy-server.sh: $*" >&2; exit 1; }

# 打印客户端配置(优先 seal 加密,地址/端口不落明文;无 python3 时回退明文)
print_client_config() {
    echo ""
    echo "==> 重要: 部署地址为 '$HOSTNAME',必须是客户端能访问的地址(局域网 IP/域名)。"
    echo "    下面的配置已用 qmate seal 加密地址和端口(客户端需有 qmate)。"
    echo ""
    echo "==> 把下面这段复制到发起方的 ~/.qmate.conf:"
    echo ""
    SEALED=""
    if command -v python3 >/dev/null 2>&1 && [ -f ./client/qmate ]; then
        SEALED=$(python3 ./client/qmate seal "$HOSTNAME" "$ADVERTISE" qmate 2>/dev/null | awk '{print $NF}')
    fi
    if [ -n "$SEALED" ]; then
        echo "set -g qmates-server-sealed $SEALED"
    else
        echo "set -g qmates-server-host $HOSTNAME"
        echo "set -g qmates-server-port $ADVERTISE"
        echo "set -g qmates-server-user qmate"
    fi
    echo "set -g qmates-server-rsa-fingerprint $(ssh-keygen -l -E sha256 -f "$KEYS_DIR/ssh_host_rsa_key.pub" | awk '{print $2}')"
    echo "set -g qmates-server-ed25519-fingerprint $(ssh-keygen -l -E sha256 -f "$KEYS_DIR/ssh_host_ed25519_key.pub" | awk '{print $2}')"
    echo ""
    echo "==> 完成。"
}

ensure_keys() {
    if [ ! -f "$KEYS_DIR/ssh_host_rsa_key" ] || [ ! -f "$KEYS_DIR/ssh_host_ed25519_key" ]; then
        echo "==> 生成 host keys ($KEYS_DIR)"
        mkdir -p "$KEYS_DIR"
        [ -f "$KEYS_DIR/ssh_host_rsa_key" ] || ssh-keygen -q -t rsa -b 3072 -N '' -f "$KEYS_DIR/ssh_host_rsa_key"
        [ -f "$KEYS_DIR/ssh_host_ed25519_key" ] || ssh-keygen -q -t ed25519 -N '' -f "$KEYS_DIR/ssh_host_ed25519_key"
    fi
}

# ---- 模式 1:原生运行包内预编译二进制(不需要 docker) ----
if [ -x "$BIN" ]; then
    echo "==> 检测到包内预编译二进制,原生部署"

    # 随包运行时库优先,再校验缺库(缺 glibc 核心库以外的库说明包不完整)
    LD_LIBRARY_PATH="$BASE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export LD_LIBRARY_PATH
    MISSING=$(ldd "$BIN" 2>/dev/null | grep 'not found' || true)
    [ -z "$MISSING" ] || die "预编译二进制缺少运行时库:
$MISSING
请用与目标机架构一致的 deb 包(${PACKAGE_ARCH:-$(uname -m)})"

    ensure_keys
    ARGS="-p $PORT -q $ADVERTISE -k $KEYS_DIR"
    [ -n "$HOSTNAME" ] && ARGS="$ARGS -h $HOSTNAME"

    # 清掉可能存在的旧 docker 容器,避免端口占用
    if command -v docker >/dev/null 2>&1; then
        docker rm -f "$CONTAINER" >/dev/null 2>&1 || true
    fi

    # 进程管理:systemd 优先(开机自启 + 崩溃重启),无 systemd 用 nohup + pidfile
    if [ "${QMATES_SYSTEMD:-auto}" != "no" ] && [ -d /run/systemd/system ] && command -v systemctl >/dev/null 2>&1; then
        UNIT=/etc/systemd/system/qmate-server.service
        echo "==> 写入 systemd 单元 $UNIT"
        RECORD_ENV=""
        if [ -n "${QMATES_RECORD_VIEWER_COMMANDS:-}" ]; then
            RECORD_ENV="Environment=QMATES_RECORD_VIEWER_COMMANDS=${QMATES_RECORD_VIEWER_COMMANDS}"
        fi
        FILE_ENV=""
        if [ -n "${QMATES_FILE_DIR:-}" ]; then
            FILE_ENV="Environment=QMATES_FILE_DIR=${QMATES_FILE_DIR}"
        fi
        RESIZE_ENV=""
        if [ -n "${QMATES_RESIZE_MODE:-}" ]; then
            RESIZE_ENV="Environment=QMATES_RESIZE_MODE=${QMATES_RESIZE_MODE}"
        fi
        QUOTA_ENV=""
        if [ -n "${QMATES_FILE_QUOTA:-}" ]; then
            QUOTA_ENV="Environment=QMATES_FILE_QUOTA=${QMATES_FILE_QUOTA}"
        fi
        cat > "$UNIT" <<EOF
[Unit]
Description=qmate terminal sharing server
After=network.target

[Service]
Environment=LD_LIBRARY_PATH=$BASE/lib
${RECORD_ENV}
${FILE_ENV}
${QUOTA_ENV}
${RESIZE_ENV}
ExecStart=$BIN $ARGS
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
EOF
        systemctl daemon-reload
        systemctl enable qmate-server.service
        # 用 restart 而非 enable --now:重跑部署(改端口/地址)时必须重启才生效
        systemctl restart qmate-server.service
        echo "==> systemd 服务已启动(开机自启)。查看: systemctl status qmate-server / journalctl -u qmate-server"
    else
        PIDFILE=$BASE/qmate-server.pid
        if [ -f "$PIDFILE" ] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
            echo "==> 停止旧进程 (pid $(cat "$PIDFILE"))"
            kill "$(cat "$PIDFILE")" 2>/dev/null || true
            sleep 1
        fi
        echo "==> 后台启动: $BIN $ARGS"
        nohup "$BIN" $ARGS >> "$BASE/qmate-server.log" 2>&1 &
        echo $! > "$PIDFILE"
        sleep 1
        kill -0 "$(cat "$PIDFILE")" 2>/dev/null || die "启动失败,查看日志: $BASE/qmate-server.log"
        echo "==> 已启动 (pid $(cat "$PIDFILE"))。日志: $BASE/qmate-server.log;停止: kill \$(cat $PIDFILE)"
    fi
    print_client_config
    exit 0
fi

# ---- 模式 2:docker 回退(无预编译二进制时) ----
command -v docker >/dev/null 2>&1 || die "包内无预编译二进制,且本机没有 docker,无法部署"

IMAGE=${QMATES_IMAGE:-qmate-ssh-server:latest}
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    IMAGE_TAR="${QMATES_IMAGE_TAR:-}"
    if [ -z "$IMAGE_TAR" ]; then
        for p in qmate-ssh-server.tar dist/qmate-ssh-server.tar; do
            [ -f "$p" ] && IMAGE_TAR="$p" && break
        done
    fi
    if [ -n "$IMAGE_TAR" ]; then
        echo "==> 从 $IMAGE_TAR 导入镜像"
        docker load -i "$IMAGE_TAR"
    elif [ -f docker/Dockerfile ]; then
        echo "==> 本地无镜像且未提供 tar,从源码构建镜像"
        docker build -f docker/Dockerfile -t "$IMAGE" \
            ${QMATES_ALPINE_MIRROR:+--build-arg ALPINE_MIRROR="$QMATES_ALPINE_MIRROR"} .
    else
        die "无预编译二进制、无镜像 tar、无 Dockerfile,无法部署。
请在联网机器导出镜像: docker save qmate-ssh-server:latest -o qmate-ssh-server.tar,
然后用 QMATES_IMAGE_TAR=<tar路径> 重新部署。"
    fi
fi

ensure_keys
# 文件传输目录(docker 回退模式):宿主机 ~/qmate-files 挂到容器 /root/qmate-files
FILE_DIR=${QMATES_FILE_DIR:-"$HOME/qmate-files"}
mkdir -p "$FILE_DIR" 2>/dev/null || true

echo "==> 启动容器 $CONTAINER (host=$HOSTNAME listen=$PORT advertise=$ADVERTISE)"
docker rm -f "$CONTAINER" >/dev/null 2>&1 || true
docker run -d --name "$CONTAINER" \
    --restart unless-stopped \
    --cap-add SYS_ADMIN \
    -e QMATES_KEYS_PATH=/keys \
    -e QMATES_PORT_LISTEN="$PORT" \
    -e QMATES_PORT_ADVERTISE="$ADVERTISE" \
    -e QMATES_HOSTNAME="$HOSTNAME" \
    -e QMATES_FILE_DIR=/root/qmate-files \
    -p "$ADVERTISE:$PORT" \
    -v "$KEYS_DIR:/keys:ro" \
    -v "$FILE_DIR:/root/qmate-files" \
    "$IMAGE"

echo "==> 容器状态:"
docker ps --filter "name=$CONTAINER" --format '{{.Names}} {{.Status}} {{.Ports}}'
echo "==> 查看日志: docker logs -f $CONTAINER"
print_client_config
