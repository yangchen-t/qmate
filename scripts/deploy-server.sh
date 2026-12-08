#!/bin/sh
# qmate 服务端一键部署脚本
# 用法:
#   QMATES_HOSTNAME=1.2.3.4 QMATES_PORT_ADVERTISE=2200 ./deploy-server.sh
# QMATES_HOSTNAME 必须是客户端能访问的地址（IP 或可解析域名），
# 不要用 hostname -f 的结果——那通常只是 /etc/hosts 里的 127.0.1.1，别的机器连不上。
set -eu

cd "$(dirname "$0")/.."

# 默认地址：优先取第一个非 docker 网桥的局域网 IPv4，否则退回 hostname
if [ -n "${QMATES_HOSTNAME:-}" ]; then
    HOSTNAME=$QMATES_HOSTNAME
else
    HOSTNAME=$(hostname -I 2>/dev/null | tr ' ' '\n' | grep -E '^192\.168\.|^10\.|^172\.(1[6-9]|2[0-9]|3[01])\.' | grep -v -E '^172\.(1[7-9]|2[0-5])\.0\.1$' | head -1 || true)
    if [ -z "$HOSTNAME" ]; then
        HOSTNAME=$(hostname -f 2>/dev/null || hostname)
        echo "警告: 未能自动检测局域网 IP，暂用 hostname '$HOSTNAME'。" >&2
        echo "      如果客户端连不上，请用 QMATES_HOSTNAME=<服务端IP> 重新运行。" >&2
    fi
fi
PORT=${QMATES_PORT_LISTEN:-2200}
ADVERTISE=${QMATES_PORT_ADVERTISE:-$PORT}
KEYS_DIR=${QMATES_KEYS_DIR:-"$PWD/keys"}
IMAGE=${QMATES_IMAGE:-qmate-ssh-server:latest}
CONTAINER=${QMATES_CONTAINER:-qmate-server}

die() { echo "deploy-server.sh: $*" >&2; exit 1; }

command -v docker >/dev/null 2>&1 || die "需要 docker，请先安装"

# 1. 镜像：本地没有就从 tar 导入，再从源码构建
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    if [ -f qmate-ssh-server.tar ]; then
        echo "==> 从 qmate-ssh-server.tar 导入镜像"
        docker load -i dist/qmate-ssh-server.tar
    else
        echo "==> 从源码构建镜像"
        docker build -f docker/Dockerfile -t "$IMAGE" .
    fi
fi

# 2. host keys
if [ ! -f "$KEYS_DIR/ssh_host_ed25519_key" ] || [ ! -f "$KEYS_DIR/ssh_host_rsa_key" ]; then
    echo "==> 生成 host keys"
    mkdir -p "$KEYS_DIR"
    if [ "$KEYS_DIR" != "$PWD/keys" ]; then
        echo "注意: create_keys.sh 生成到 $PWD/keys，如需别的目录请手动生成"
    fi
    ./scripts/create_keys.sh
    KEYS_DIR="$PWD/keys"
fi

# 3. 启动容器
echo "==> 启动容器 $CONTAINER (host=$HOSTNAME listen=$PORT advertise=$ADVERTISE)"
docker rm -f "$CONTAINER" >/dev/null 2>&1 || true
docker run -d --name "$CONTAINER" \
    --restart unless-stopped \
    --cap-add SYS_ADMIN \
    -e QMATES_KEYS_PATH=/keys \
    -e QMATES_PORT_LISTEN="$PORT" \
    -e QMATES_PORT_ADVERTISE="$ADVERTISE" \
    -e QMATES_HOSTNAME="$HOSTNAME" \
    -p "$ADVERTISE:$PORT" \
    -v "$KEYS_DIR:/keys:ro" \
    "$IMAGE"

echo "==> 容器状态:"
docker ps --filter "name=$CONTAINER" --format '{{.Names}} {{.Status}} {{.Ports}}'

# 4. 输出客户端配置
echo ""
echo "==> 重要: 部署地址为 '$HOSTNAME'，必须是客户端能访问的地址（局域网 IP/域名）。"
echo "    下面的配置已用 qmate seal 加密地址和端口，配置文件里不会出现明文（客户端需有 qmate）。"
echo ""
echo "==> 把下面这段复制到发起方的 ~/.qmate.conf:"
echo ""
# 优先输出加密配置（地址/端口不落明文）；无 python3/qmate 时回退明文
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
echo "==> 完成。查看日志: docker logs -f $CONTAINER"
