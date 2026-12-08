# qmate（终端共享服务）

qmate 是一个基于 tmux 核心的终端共享服务：把一台机器上的 shell 共享给其他机器，双方通过 SSH 操作同一个终端。

本目录是**自包含的构建树**：包含编译 `qmate-ssh-server` 所需的全部源码和构建脚本，可整体拷贝到别处独立构建。

## 组件

| 组件 | 说明 |
| ---- | ---- |
| `qmate-ssh-server` | 服务端（Docker 镜像或源码构建） |
| `client/qmate` | 客户端命令（Python 脚本：发起共享 / 连接码接入 / 生成加密配置） |
| `scripts/deploy-server.sh` | 服务端一键部署脚本 |
| `scripts/create_keys.sh` | 生成服务端 SSH host keys |
| `docker/Dockerfile` | 构建服务端镜像 |
| `docs/DEPLOY.md` | 完整部署指南 |
| `docs/LOCAL_SERVER_SETUP.md` | 本地搭建过程记录 |

## 目录结构

```text
qmate/
├── README.md
├── build.sh  autogen.sh  configure.ac  Makefile.am   # 构建入口（在根）
├── src/              # 全部 C 源码（tmux 核心 + qmate-*.c/.h）
├── compat/           # 平台兼容层
├── client/           # qmate 客户端（Python，发起/join/seal）
├── scripts/          # deploy-server.sh / create_keys.sh
├── docker/           # Dockerfile / Dockerfile.dev / docker-entrypoint.sh
├── docs/             # DEPLOY.md / LOCAL_SERVER_SETUP.md
├── dist/             # qmate-ssh-server.tar
├── keys/             # 服务端 host keys（运行 create_keys.sh 生成）
└── logo/ monitor/ presentations/ tools/   # tmux 附带资源
```

## 构建服务端

依赖：gcc/clang、autoconf(2.65+)、automake(1.14+)、pkg-config、make、libevent、ncurses、msgpack-c(1.2.0+)、libssh(0.7.0+)。

```sh
# Ubuntu / Debian
sudo apt-get install -y build-essential autoconf automake pkg-config \
    libmsgpack-dev libssh-dev libevent-dev libncurses-dev

# Alpine
apk add --no-cache autoconf automake pkgconf msgpack-c-dev libssh-dev \
    libevent-dev ncurses-dev gcc make musl-dev linux-headers
```

一键构建：

```sh
./build.sh                    # release
./build.sh debug              # debug
./build.sh release --prefix=/usr --jobs=4
```

手动构建：

```sh
./autogen.sh
./configure --prefix=/usr CFLAGS="-D_GNU_SOURCE" --disable-debug
make -j"$(nproc)"
make install
```

Docker 构建（本目录即构建上下文）：

```sh
docker build -f docker/Dockerfile -t qmate-ssh-server .
```

产物为 `./qmate-ssh-server`，`qmate-slave` 是它的符号链接（构建后可用）。

## 客户端 qmate

依赖：python3 标准库 + OpenSSH 客户端（`ssh`/`ssh-keyscan`/`ssh-keygen`），无需 pip 安装任何包。

```sh
cp client/qmate /usr/local/bin/qmate   # 安装到 PATH
```

### 配置 `~/.qmate.conf`

明文配置：

```text
set -g qmates-server-host 1.2.3.4
set -g qmates-server-port 2200
set -g qmates-server-user qmate
set -g qmates-server-rsa-fingerprint SHA256:...
set -g qmates-server-ed25519-fingerprint SHA256:...
```

加密配置（地址/端口不落明文，推荐）：

```sh
qmate seal 1.2.3.4 2200 qmate
# 输出: set -g qmates-server-sealed <码>
```

把输出那行写进 `~/.qmate.conf` 替代 host/port/user 三行，qmate 启动时解密。

### 发起共享

```sh
qmate
```

会打印形如 `qmate join <码>` 的**加密连接码**（读写、只读各一条），不显示服务器地址和端口。

### 接入（另一台机器）

```sh
qmate join <码>        # 读写
qmate join <ro-码>     # 只读
```

qmate 解码出 host/port/token 后用 ssh 连入共享终端。

## 功能特性

- **加密连接码**：打印的连接串不暴露服务器地址/端口，接入方用 `qmate join` 解码。
- **加密配置**：`~/.qmate.conf` 里地址/端口可用 `qmate seal` 加密存储。
- **共享标识**：共享 shell 的提示符带 `[qmate]` 前缀（兼容 starship/p10k），双方常驻可见。
- **光标**：共享终端强制保持光标可见、红色闪烁；发起方/接入方尺寸不同时也不会跑到左上角。
- **历史**：不进入 alternate screen，用终端自带的 `Shift+PageUp`/滚轮翻历史。
- **粘贴**：多行代码粘贴作为整体（bracketed paste），不逐行执行、缩进/Tab 完整保留。
- **接入提示**：接入时短暂显示操作提示。

## 详细部署

完整的服务端/发起方/接入方部署、安全加固、故障排查见 [docs/DEPLOY.md](docs/DEPLOY.md)。

## 安全说明

- 传输加密由 SSH 提供；服务器身份通过 `~/.qmate.conf` 里的 host key 指纹校验。
- 连接码（`qmate join`）/ 加密配置（`qmate seal`）使用**内置密钥的混淆**，用于隐藏地址端口，**不是端到端加密**。详见 [SECURITY.md](SECURITY.md)。
- `keys/` 含服务端私钥，切勿提交（已在 `.gitignore` 中排除）。

## 参与贡献

见 [CONTRIBUTING.md](CONTRIBUTING.md) 与 [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)。

## 许可证

以 **ISC** 许可发布（tmux 核心同为 ISC）；`qmate-*` 协议代码源自 tmate（MIT）。
详见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)。
