# qmate 完整部署指南

本文档覆盖从零部署 qmate 终端共享服务的全部流程：服务端、发起方、接入方。

---

## 1. 系统架构

qmate 基于 SSH 协议工作，涉及三种角色：

| 角色 | 运行位置 | 程序 | 做的事 |
| ---- | -------- | ---- | ------ |
| **服务端** | 一台有公网可达地址的机器 | Docker 容器 `qmate-ssh-server` | 接受 SSH 连接，按请求类型分配角色，运行 tmux 核心 |
| **发起方** | 想共享终端的机器 | `qmate` 命令（本仓库） | 连服务端 `subsystem "qmate"`，跑 msgpack 握手，把本地 shell 的 PTY 同步到服务端 |
| **接入方** | 想看/操作共享终端的机器 | 任意 SSH 客户端 | `ssh -p <port> <token>@<host>`，连入共享的 tmux 会话 |

通信流程：

```
发起方 qmate ──SSH(subsystem qmate)──> 服务端 ──下发连接串──> 发起方显示
                                          │
                                          │ tmux 会话（有 window/pane）
                                          │
接入方 ssh <token>@host ──SSH(shell)──────┘  → 进入共享终端
```

关键点：

- **加密由 SSH 协议保证**（DH 密钥交换 + AES/ChaCha20 + HMAC），无需额外配置。
- **服务端 host key 的 fingerprint 用于验证服务器身份**，防中间人攻击；发起方配置里可写。
- **token 就是 SSH 用户名**，相当于共享链接；知道 token 就能接入（除非服务端加 `-A`）。

---

## 2. 部署前准备

### 2.1 机器要求

| 角色 | 要求 |
| ---- | ---- |
| 服务端 | Linux + Docker 19+；能运行容器；有对外可达的 IP/域名；放行一个 TCP 端口（默认 2200） |
| 发起方 | Linux/macOS；Python 3（仅标准库）；OpenSSH 客户端（`ssh`/`ssh-keyscan`/`ssh-keygen`） |
| 接入方 | 任意带 SSH 客户端的机器（Linux/macOS/Windows/PuTTY 均可） |

### 2.2 本仓库提供的文件

| 文件 | 用途 |
| ---- | ---- |
| `dist/qmate-ssh-server.tar` | 服务端 Docker 镜像（离线导入用，66 MB） |
| `docker/Dockerfile` | 从源码构建镜像 |
| `create_keys.sh` | 生成服务端 SSH host keys |
| `deploy-server.sh` | 服务端一键部署脚本 |
| `qmate` | 发起方客户端命令 |
| `LOCAL_SERVER_SETUP.md` | 本地搭建与协议细节记录 |

---

## 3. 服务端部署

以下假设服务端地址为 `192.0.2.10`（局域网）或 `1.2.3.4`（公网），对外端口 `2200`。

**关键：`qmates-server-host` 必须是客户端能访问的地址（IP 或可解析域名），不能填服务端的 hostname。** 像 `wwl` 这种 hostname 通常只在服务端本机的 `/etc/hosts` 里映射成 `127.0.1.1`，别的机器解析不了，`ssh-keyscan` 会直接失败。单机演示时才用 `127.0.0.1`。

### 3.1 方式 A：一键部署（推荐）

```sh
# 在服务端机器上，进入本仓库目录
cd /path/to/qmate

# 用环境变量指定对外地址和端口，然后运行
QMATES_HOSTNAME=1.2.3.4 QMATES_PORT_ADVERTISE=2200 QMATES_PORT_LISTEN=2200 \
  scripts/deploy-server.sh
```

脚本会：加载镜像 → 生成 host keys → 启动容器 → 打印客户端配置（host/port/fingerprints），直接抄到发起方即可。

### 3.2 方式 B：手动部署

#### 3.2.1 获取镜像

```sh
# 方式一：离线导入
docker load -i dist/qmate-ssh-server.tar

# 方式二：从源码构建（需联网拉 alpine:3.16 基础镜像和依赖）
docker build -f docker/Dockerfile -t qmate-ssh-server:latest .
```

#### 3.2.2 生成 host keys

```sh
scripts/create_keys.sh
```

输出类似：

```text
set -g qmates-server-host localhost
set -g qmates-server-port 22
set -g qmates-server-rsa-fingerprint SHA256:7CZSBv/f6wdemm2gNvbahIwOZuvh0okRAwkugj2KCvI
set -g qmates-server-ed25519-fingerprint SHA256:RXf9h4N6MnLn+1+5mQI85rKskuP7xajvwDGL+36Vb7Q
```

记下这两个 fingerprint，后面发起方要用。

#### 3.2.3 启动容器

```sh
docker run -d --name qmate-server \
  --restart unless-stopped \
  --cap-add SYS_ADMIN \
  -e QMATES_KEYS_PATH=/keys \
  -e QMATES_PORT_LISTEN=2200 \
  -e QMATES_PORT_ADVERTISE=2200 \
  -e QMATES_HOSTNAME=1.2.3.4 \
  -p 2200:2200 \
  -v "$PWD/keys:/keys:ro" \
  qmate-ssh-server:latest
```

参数说明：

| 参数 | 说明 |
| ---- | ---- |
| `--cap-add SYS_ADMIN` | 必须。服务端用 `unshare()` 做 namespace 隔离和 chroot jail |
| `QMATES_KEYS_PATH=/keys` | 容器内 host keys 路径；入口脚本无默认值，必须显式设置 |
| `QMATES_PORT_LISTEN` | 容器内监听端口 |
| `QMATES_PORT_ADVERTISE` | 对外端口，用于生成连接串；有 NAT 映射时填对外端口 |
| `QMATES_HOSTNAME` | 对外地址，用于生成连接串；必须是发起方/接入方能访问到的 IP 或域名 |
| `-p 2200:2200` | 端口映射；有 NAT 时写 `对外端口:容器内端口` |
| `-v keys:/keys:ro` | 挂载 host keys，只读 |

#### 3.2.4 放行防火墙 / 安全组

放行 TCP 端口（这里是 2200）：

```sh
# ufw
sudo ufw allow 2200/tcp

# firewalld
sudo firewall-cmd --add-port=2200/tcp --permanent
sudo firewall-cmd --reload
```

云服务器还要在控制台安全组放行该端口。

#### 3.2.5 验证服务端

```sh
docker logs qmate-server
```

应看到：

```text
Loading key /keys/ssh_host_rsa_key
Loading key /keys/ssh_host_ed25519_key
Accepting connections on :2200
```

从任意机器测试握手：

```sh
ssh -vvv -p 2200 -o ConnectTimeout=5 1.2.3.4 2>&1 | grep 'remote software'
# 应输出: remote software version qmate
```

---

## 4. 发起方部署

在想共享终端的机器上操作。

### 4.1 安装依赖

```sh
# Debian/Ubuntu
sudo apt-get install -y python3 openssh-client

# macOS
brew install python3   # 通常已自带
```

`qmate` 内置了协议所需的 msgpack 编解码（只实现 qmate 用到的 array/int/str/bin/bool 类型），已与 Python msgpack 库做字节级对比验证，无需 `pip install` 任何包。

### 4.2 安装 qmate 命令

把本仓库的 `qmate` 文件复制到 PATH：

```sh
sudo cp client/qmate /usr/local/bin/qmate
sudo chmod +x /usr/local/bin/qmate
qmate --help    # 验证
```

### 4.3 配置 `~/.qmate.conf`

```text
# ~/.qmate.conf
set -g qmates-server-host 1.2.3.4
set -g qmates-server-port 2200
set -g qmates-server-user qmate
set -g qmates-server-rsa-fingerprint SHA256:7CZSBv/f6wdemm2gNvbahIwOZuvh0okRAwkugj2KCvI
set -g qmates-server-ed25519-fingerprint SHA256:RXf9h4N6MnLn+1+5mQI85rKskuP7xajvwDGL+36Vb7Q
```

说明：

- 前三项：服务端地址、端口、SSH 用户名（`qmate` 是任意合法字符串，与共享 token 无关）。
- 后两项：服务端 host key 指纹，来自 `create_keys.sh` 的输出（或 `deploy-server.sh` 的结尾输出）。
- 如果只配了其中一种 fingerprint，`qmate` 只校验那一种；两种都配则都校验。
- 不配 fingerprint 也能连，但会打印 MITM 警告（不推荐）。

**加密配置（地址/端口不落明文）**：用 `qmate seal` 生成一段加密值：

```sh
$ qmate seal 1.2.3.4 2200 qmate
set -g qmates-server-sealed vsQ4xjRjbH5S9x-Shx3wOe07OsYR0WIHOD54yg_73Vd9Vw
```

把它写进 `~/.qmate.conf`（替代 `qmates-server-host/port/user` 三行），配置文件里就不再出现明文地址和端口：

```text
set -g qmates-server-sealed vsQ4xjRjbH5S9x-...
set -g qmates-server-rsa-fingerprint SHA256:...
set -g qmates-server-ed25519-fingerprint SHA256:...
```

`qmate` 启动时解密 `qmates-server-sealed` 得到 host/port/user。与连接码一样是**混淆级**（内置密钥），防截图/防直读；fingerprint 是公钥指纹，非敏感，保持明文。

### 4.4 发起共享

```sh
qmate
```

`qmate` 采用**两阶段**流程：

**阶段 1 — 等待接入**：指纹校验后干净地打印连接串，然后停在这里等待，**不接管你的终端、也不会自己退出**：

```text
[qmate] ssh-rsa 指纹校验通过: SHA256:7CZSBv/...
[qmate] ssh-ed25519 指纹校验通过: SHA256:RXf9h4N...
[qmate] 连接串如下，发给接入方；等待接入方连入…
Note: clear your terminal before sharing readonly access
ssh session read only: qmate join UdbZ5thNMmSu24fh199m47G4DwhPoIQEQ0gj_V-7ClNK_YuLaiZ99x47
ssh session: qmate join qoUi74wgFTVwZzN5dGzLyAIEE_btWdy5_HyddbvcCk7liLPV5xxxx
```

连接串已改为**加密连接码**，**不显示服务器地址和端口**。把 `ssh session:` 那条 `qmate join <码>` 发给接入方，接入方运行 `qmate join <码>` 即可连接（qmate 解码出 host/port/token 后再 ssh）。

> 这是防截图/防直读的混淆级加密码（内置密钥）；它要求接入方也有 qmate。若接入方只能用纯 `ssh`，需要另经其他渠道告知明文地址端口。

**阶段 2 — 进入共享终端**：接入方用连接串 SSH 连入并开始操作时，发起方会自动检测到并打印 `检测到接入方，进入共享终端…`，随后本地终端变成共享 shell，双方操作同一个会话。如果接入方只是连入没操作，你也可以在阶段 1 直接**按回车**主动进入。

> 说明：本地部署没有 websocket，服务端不会主动给发起方发"有人加入"的通知，所以自动检测依赖接入方的第一次按键；按回车是始终可用的兜底方式。

**终端大小 1:1**：`qmate` 会读取发起方终端的实际大小（非写死的 80x24）同步给服务端，并保持 1:1。窗口大小变化时（SIGWINCH）会自动重新同步，本地 shell 的 PTY 大小也跟着变。想全屏共享就把发起方终端最大化后再运行 `qmate`。

**按键**：Backspace、方向键、F1-F12、Home/End、PgUp/PgDn 等已映射到终端转义序列，接入方输入会转发到本地 shell。客户端使用 protocol 6（避免 protocol 5 对 keycode 的 `-9` 兼容偏移导致按键错位），并缓存接入方触发进入时的第一个按键，避免首键丢失。

**共享中提示**：

- **接入方**：顶部有一行深蓝底白字的「 qmate 共享中 」状态栏（放在顶部，不遮挡底部输入）。它由客户端发送 `QMATES_OUT_STATUS` 消息设置（QMATES 模式下状态栏内容来自 `qmate_left_status`，不读 `status-left` 选项）。
- **发起方**：进入共享终端时打印醒目横幅，并设置终端标题为「qmate 共享中」，同时在 shell 环境里注入 `QMATES_SHARING=1`（可在 PS1 中使用，如 `PS1='${QMATES_SHARING:+[qmate] }'"$PS1"`）。
- 底部不再有 tmux 的绿色状态栏，不影响输入。

**提示位置（永久可见）**：不启用 tmux status bar（QMATES 架构下会破坏 pane 尺寸/光标/历史）。共享中标识通过在**提示符里注入 `[qmate]` 前缀**实现，每个提示符都会显示，发起方和接入方都常驻可见、不占额外行、不影响光标和历史。

实现：`qmate` 启动本地 shell 时注入提示符前缀——bash 用 `PROMPT_COMMAND`，zsh 用 `precmd_functions` 追加（并移除 p10k 末尾覆盖 PS1 的钩子），兼容 starship/p10k 的动态提示符。此外终端标题也会设为 `qmate 共享中`。

**界面与光标**：滚动区域为**全屏 region**（滚出屏幕顶部的行进终端 scrollback）。共享终端的光标被强制保持可见、**红色并闪烁**（OSC 12 + `?12h`）。当发起方终端比接入方大（pane 比屏幕高）时，光标会 clamp 到可见区，**不会回到左上角**。

**向上翻阅历史**：服务端在 QMATES 模式下**不进入 alternate screen**、且**关闭了 tmux 的 mouse 捕获**，因此接入方的 SSH 终端会把共享画面记入自己的 scrollback，直接用终端自带的滚动（`Shift+PageUp`、鼠标滚轮、右侧滚动条）即可向上查看历史。

> 关于 Ctrl+滚轮：多数终端（gnome-terminal / konsole / iTerm / Windows Terminal）把 **Ctrl+滚轮**用作字体缩放，不会发给远端，因此无法用于翻历史。请用**普通滚轮**或 **Shift+PageUp**。若你的终端可自定义按键，把 Ctrl+滚轮映射为滚动即可。

> 副作用：断开共享后，接入方终端会保留最后一屏内容（不自动还原），按 `clear` 即可清理。

**粘贴多行文本/脚本**：tmux 2.3 不识别 bracketed paste 的包裹序列，若向接入方终端启用会导致粘贴内容里混入 `200~`/`201~` 残渣。qmate 的处理是：接入方终端不启用 bracketed paste（避免残渣），同时 **qmate 客户端把接入方的连续按键聚合，若发起方 shell 启用了 bracketed paste，则把整段粘贴包裹成一次 bracketed paste 写入 shell**——这样多行代码作为整体粘贴进命令行（不会逐行执行、缩进/Tab/换行完整保留），按回车才执行。

共享期间保持发起方窗口开着，Ctrl-C 结束共享（token 随之失效）。

---

## 5. 接入方使用

推荐用 **`qmate join`**（加密连接码，不暴露地址/端口），接入方需要 qmate（Python + ssh）。

### 5.1 用连接码接入（推荐）

发起方会打印形如 `qmate join <码>` 的连接串（一条读写、一条只读 `ro-`）。接入方运行：

```sh
qmate join <码>        # 读写
qmate join <ro-码>     # 只读
```

qmate 解码出 host/port/token 后用 ssh 连进共享终端。

### 5.2 用标准 ssh 接入（需要明文地址端口）

接入方没有 qmate 时，必须知道明文地址/端口/token：

```sh
ssh -p 2200 <token>@1.2.3.4        # 读写
ssh -p 2200 ro-<token>@1.2.3.4     # 只读
```

> 标准 ssh 必须拿到明文地址端口，无法直接从加密连接码连接。

### 5.3 配置 SSH 别名（可选，仅标准 ssh）

在接入方 `~/.ssh/config` 加：

```sshconfig
Host qmate-share
    HostName 1.2.3.4
    Port 2200
    User <token>
    StrictHostKeyChecking no
    UserKnownHostsFile /dev/null
    ServerAliveInterval 30
```

之后直接 `ssh qmate-share` 接入。

---

## 6. 端到端验证清单

按顺序验证每一步：

```sh
# 1) 服务端容器在运行
docker ps --filter name=qmate-server

# 2) 服务端日志无报错
docker logs qmate-server | tail -10

# 3) 端口可达
nc -z -v 1.2.3.4 2200

# 4) SSH banner 正确
ssh -p 2200 -o ConnectTimeout=5 1.2.3.4 2>&1 | grep -i 'qmate\|version'

# 5) 发起方发起共享
qmate   # 应看到 READY 和 qmate join 连接码

# 6) 接入方连入（用连接码）
qmate join <码>   # 应看到共享终端
```

服务端日志在步骤 5/6 应分别出现：

```text
[xxxx...] Spawning daemon ip=...
[xxxx...] qmate version=qmate-1.0, protocol=6
[xxxx...] Spawning pty client ip=...
[xxxx...] Client joined (cid=1)
```

---

## 7. 安全加固

### 7.1 服务器身份验证（已内置）

`qmate` 命令强制校验 host key fingerprint（见 4.3）。配了 fingerprint 就 MITM 安全；不配则降级并警告。

### 7.2 限制接入方必须持公钥

默认 `none` 认证——知道 token 即可接入。要强制公钥认证，服务端容器启动时加 `-A`：

```sh
docker run -d --name qmate-server \
  --cap-add SYS_ADMIN \
  -e QMATES_KEYS_PATH=/keys \
  -e QMATES_PORT_LISTEN=2200 \
  -e QMATES_PORT_ADVERTISE=2200 \
  -e QMATES_HOSTNAME=1.2.3.4 \
  -p 2200:2200 \
  -v "$PWD/keys:/keys:ro" \
  qmate-ssh-server:latest -A
```

此时接入方需要用匹配的私钥：

```sh
ssh -i ~/.ssh/your_key -p 2200 <token>@1.2.3.4
```

公钥通过发起方在 tmux 里用 `set -g qmates-authorized-keys ...` 或 `set -g qmates-set authorized_keys=...` 注入（见 `qmate-auth-keys.c`）。

### 7.3 其他建议

- 用防火墙把 2200 端口限制在需要的来源 IP。
- 定期轮换 host keys（删掉 `keys/` 重新 `create_keys.sh`，并更新所有发起方的 fingerprint）。
- 共享结束及时 Ctrl-C 关闭发起方，token 随之失效。

---

## 8. 故障排查

| 现象 | 原因 | 处理 |
| ---- | ---- | ---- |
| 容器 `ExitCode=139` 立即退出 | musl + libexecinfo 的 backtrace 崩溃（已在本仓库修复） | 用本仓库的镜像（ID `dc5d3c405371` 或重新构建），不要用旧镜像 |
| 容器起不来，日志空 | 没挂载 keys 或 `QMATES_KEYS_PATH` 没设 | 显式设 `QMATES_KEYS_PATH=/keys` 并挂载 keys 目录 |
| `qmate` 报 `ssh-keyscan 失败`，host 是主机名 | 配置里填了服务端 hostname（如 `wwl`），客户端解析不了 | 改成服务端 IP（如 `192.0.2.10`） |
| `qmate` 报 `no acceptable compression` | SSH 客户端不支持压缩 | 用 OpenSSH 的 `ssh`（`qmate` 已带 `-C`），不要用 paramiko |
| `qmate` 报指纹不匹配 | 服务端 keys 换了，或连错服务器 | 重新取 `create_keys.sh` 的 fingerprint 更新配置 |
| viewer 显示 `no current session` | 发起方没发 SYNC_LAYOUT | 用本仓库的 `qmate` 命令（它会发 SYNC_LAYOUT） |
| viewer 连上卡在认证 | daemon 没完成 READY 握手 | 确认发起方打印了 `READY` 后再接入 |
| 连接串里的 host 是容器 ID | 服务端没设 `QMATES_HOSTNAME` | 重启容器并设置 `QMATES_HOSTNAME=对外IP` |

---

## 9. 配置参考

### 9.1 服务端环境变量

| 变量 | 默认值 | 说明 |
| ---- | ------ | ---- |
| `QMATES_KEYS_PATH` | 无（必须设） | host keys 目录 |
| `QMATES_PORT_LISTEN` | 2200 | 容器内监听端口 |
| `QMATES_PORT_ADVERTISE` | 同 LISTEN | 对外端口，用于生成连接串 |
| `QMATES_HOSTNAME` | 容器 hostname | 对外地址，用于生成连接串 |
| `QMATES_WEBSOCKET` | 0 | 是否启用 websocket（named sessions 需要） |
| `QMATES_WEBSOCKET_HOSTNAME` | 无 | websocket 地址 |
| `QMATES_PROXY_PROTOCOL` | 0 | 是否解析 PROXY protocol |

### 9.2 客户端配置项（`~/.qmate.conf`）

| 配置项 | 说明 |
| ------ | ---- |
| `qmates-server-sealed` | 加密后的 host/port/user（`qmate seal` 生成，配置不落明文） |
| `qmates-server-host` | 服务端地址（明文，和 sealed 二选一） |
| `qmates-server-port` | 服务端端口（明文，和 sealed 二选一） |
| `qmates-server-user` | SSH 用户名（任意合法字符串） |
| `qmates-server-rsa-fingerprint` | RSA host key 指纹（SHA256） |
| `qmates-server-ed25519-fingerprint` | ED25519 host key 指纹（SHA256） |
| `qmates-server-version` | 客户端版本字符串（可选，默认 `qmate-1.0`） |

### 9.3 命令速查

```sh
# 服务端
scripts/deploy-server.sh                                   # 一键部署
docker logs -f qmate-server                          # 看日志
docker restart qmate-server                         # 重启
docker stop qmate-server                             # 停止

# 发起方
qmate                                                # 发起（读 ~/.qmate.conf）
qmate 1.2.3.4 2200                                   # 参数覆盖
qmate -c /path/to/other.conf                         # 指定配置
qmate seal 1.2.3.4 2200 qmate                        # 生成加密的配置行（地址/端口不落明文）

# 接入方
qmate join <码>                                       # 用连接码接入（推荐，读写）
qmate join <ro-码>                                    # 只读
ssh -p 2200 <token>@<host>                           # 标准 ssh（需明文地址端口）
ssh -p 2200 ro-<token>@<host>                        # 标准 ssh 只读
```
