# qmate 完整部署指南

本文档覆盖从零部署 qmate 终端共享服务的全部流程：服务端、发起方、接入方。

---

## 1. 系统架构

qmate 基于 SSH 协议工作，涉及三种角色：

| 角色 | 运行位置 | 程序 | 做的事 |
| ---- | -------- | ---- | ------ |
| **服务端** | 一台有公网可达地址的机器 | `qmate-ssh-server`（Docker 容器或原生二进制） | 接受 SSH 连接，按请求类型分配角色（daemon / viewer / file），运行 tmux 核心 |
| **发起方** | 想共享终端的机器 | `qmate` 命令（本仓库） | 连服务端 `subsystem "qmate"`，跑 msgpack 握手，把本地 shell 的 PTY 同步到服务端 |
| **接入方** | 想看/操作共享终端的机器 | 任意 SSH 客户端 | `ssh -p <port> <token>@<host>`，连入共享的 tmux 会话 |

通信流程：

```
发起方 qmate ──SSH(subsystem qmate)──> 服务端 ──下发连接串──> 发起方显示
                                          │
                                          │ tmux 会话（有 window/pane）
                                          │
接入方 ssh <token>@host ──SSH(shell)──────┘  → 进入共享终端
接入方 qmate send/recv ──SSH(subsystem qmate-file)──> 服务端  → 文件上传/下载/查看/删除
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
| `scripts/create_keys.sh` | 生成服务端 SSH host keys |
| `scripts/deploy-server.sh` | 服务端一键部署脚本 |
| `client/qmate` | 客户端命令（发起 / 接入 / 文件传输 / 补全） |
| `tests/` | 客户端、服务端日志、文件传输测试 |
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

若部署目录里存在可执行的 `qmate-ssh-server`（源码构建产物 `./qmate-ssh-server` 或发行包的 `bin/qmate-ssh-server`），脚本会**优先原生运行**，不需要 Docker：优先用 systemd 管理（开机自启 + 崩溃重启），无 systemd 时退化为 nohup 后台进程 + pidfile；没有二进制时才回退到 Docker。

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

**终端大小**：共享区域**以接入方为准**（接入方是实际要解决问题的一方）：
- 有接入方时，取**所有接入方（含只读）终端的最小值**，保证每个接入方都能看全；
- 没有接入方时，回退到发起方自己的终端尺寸，本地 shell 正常工作；
- 接入方连入/调整窗口/退出都会触发共享区域重新收敛，发起方本地 PTY 与 tmux pane 同步调整；
- **兜底**：接入方尺寸拿不到或异常（0、超大等）时自动改用发起方尺寸，再兜底 80x24，不会出现 0 尺寸黑屏；
- 发起方只承担“提供 shell”，它的终端尺寸和显示效果不参与决策（仅作为兜底值）；
- 可用 `QMATES_RESIZE_MODE` 调整策略：`viewer`（默认）、`initiator`（固定发起方）、`off`（完全不调整 pane/PTY，旧行为，用于排查渲染问题）。

**按键**：Backspace、方向键、F1-F12、Home/End、PgUp/PgDn 等已映射到终端转义序列；`Ctrl-A`/`Ctrl-E` 等控制键、`Alt+键`、`Alt+方向键` 也已还原为正确字节。方向键会跟随本地 shell 的**应用光标模式**（zsh/ZLE 常见）在 `ESC [ x` 与 `ESC O x` 之间切换。客户端使用 protocol 6（避免 protocol 5 对 keycode 的 `-9` 兼容偏移导致按键错位），并缓存接入方触发进入时的第一个按键，避免首键丢失。

**共享中提示**：

- **接入方**：连入时短暂显示一条操作提示（只读/读写内容不同，走 tmux 的临时消息通道），随后常驻标识靠提示符前缀和终端标题。
- **发起方**：进入共享终端时打印醒目横幅，并设置终端标题为「qmate 共享中」，同时在 shell 环境里注入 `QMATES_SHARING=1`（可在 PS1 中使用，如 `PS1='${QMATES_SHARING:+[qmate] }'"$PS1"`）。
- 不启用 tmux 的 status bar（QMATES 架构下会破坏 pane 尺寸/光标/历史），因此没有底部绿色状态栏。

**提示位置（永久可见）**：共享中标识通过在**提示符里注入 `[qmate]` 前缀**实现，每个提示符都会显示，发起方和接入方都常驻可见、不占额外行、不影响光标和历史。

实现：`qmate` 启动本地 shell 时注入提示符前缀——bash 用 `PROMPT_COMMAND`，zsh 用 `precmd_functions` 追加（并移除 p10k 末尾覆盖 PS1 的钩子），兼容 starship/p10k 的动态提示符。此外终端标题也会设为 `qmate 共享中`。

**界面与光标**：滚动区域为**全屏 region**（滚出屏幕顶部的行进终端 scrollback）。共享终端的光标被强制保持可见、**红色并闪烁**（OSC 12 + `?12h`）。当共享区域与某端终端尺寸不一致时，光标会 clamp 到可见区，**不会回到左上角**。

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

### 5.4 文件传输（subsystem `qmate-file`）

文件操作**必须持有有效会话 token，且会话存活期间才能使用**（token 就是连接码里的随机串，也是接入方的 SSH 用户名）。文件存放在**服务端主目录** `~/qmate-files/`（原生模式以运行服务的用户为准；docker 模式挂载宿主机 `~/qmate-files`）。总占用上限 **5 GB**，单个文件不限大小；可用 `QMATES_FILE_DIR` 改目录、`QMATES_FILE_QUOTA` 改配额（字节）。

```sh
# 用连接码（推荐，会话存活期间从主控打印的连接串里取）
qmate send ./a.sh -j <连接码>          # 上传到 ~/qmate-files/a.sh
qmate ls -j <连接码>                   # 查看：文件名 + 人类可读大小（满 KB/MB/GB 自动换单位）
qmate recv a.sh ./a.sh -j <连接码>     # 下载（第二参数为本地保存名，默认同名）
qmate rm a.sh -j <连接码>              # 删除

# 也可以直接给 token（-t <token>，或环境变量 QMATES_TOKEN）
qmate ls -t <token>
```

权限规则：

- **会话存活**：服务端校验 token 对应会话的 socket 仍可连接；主控退出/Ctrl-C 后 token 立即失效，文件操作被拒
- **只读 token**（`ro-` 开头）只能 `ls` / `recv`，上传和删除返回 `ERR readonly`
- 文件本身在会话结束后仍保留，只是需要新的会话 token 才能再次访问
- `~/qmate-files` 是**跨会话共享目录**：任意有效会话 token 都能列出/下载/删除其他会话上传的文件；日志会记录是哪个会话 tag 做的

传输走独立的 SSH subsystem `qmate-file`，因此和共享会话一样受 SSH 加密与 host key 指纹校验保护；文件名仅限字母/数字/点/下划线/连字符（防目录穿越）。所有操作写入服务端日志，**tag 与发起会话一致**：

```text
INFO  [a1b2c3d4] file  file upload name=a.sh size=1234 ip=198.51.100.22
INFO  [a1b2c3d4] file  file list ip=198.51.100.22
INFO  [a1b2c3d4] file  file delete name=a.sh ip=198.51.100.22
```

配额按目录内普通文件大小累加；上传前检查，超额返回 `ERR quota`；传输中断的文件会被删除，不留半截文件。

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
2026-12-09T15:20:31.117Z INFO  [a1b2c3d4] daemon  session begin ip=203.0.113.7 token=6f2a...
2026-12-09T15:20:31.121Z INFO  [a1b2c3d4] daemon  Spawning daemon ip=203.0.113.7
2026-12-09T15:20:44.506Z INFO  [a1b2c3d4] viewer  session begin ip=198.51.100.22 token=6f2a...
2026-12-09T15:20:44.531Z INFO  [a1b2c3d4] daemon  Client joined (cid=1)
```

### 6.1 服务端日志格式（按会话对齐）

每行格式：`时间(UTC,毫秒) 级别 [会话ID] 角色 消息`

- **`[server] server`** —— 服务级事件（启动、监听、认证失败），不归属任何会话，不再有裸行。
- **`[xxxxxxxx] daemon/viewer/file`** —— 会话级事件。会话 ID 是 token 的 FNV-1a 32 位哈希（8 位十六进制）。主控（daemon）、所有接入（viewer）和文件操作（file）共用同一个 tag：只读接入虽然使用独立的 `ro-<随机>` token，但服务端会通过 `/tmp/qmate/sessions/<ro-token>` 符号链接解析出真实会话 token 来派生 tag，并打一条 `session alias ro-... -> <tag>` 映射日志。一场会话的全部日志用一个 tag 即可捞全。

快速算出某条连接码对应的日志 tag（无需手算哈希）：

```sh
qmate tag <连接码|token>
# host=192.0.2.10 port=2200 token=7K9nhjsDMY5ehf6LN7ShzCrF4
# session tag: 25ee67ca
```

- **生命周期边界**：`session begin` / `session end`（带 `reason=`，异常退出为 `fatal`）。
- websocket 改名不会导致同一进程 tag 漂移，只多一条 `session rename` 映射日志。
- tmux 核心的日志（`new client %p` 等）在会话进程内自动继承该会话 tag。

按会话查全部日志：

```bash
docker logs qmate-server 2>&1 | grep '\[a1b2c3d4\]'
# 原生模式： journalctl -u qmate-server | grep '\[a1b2c3d4\]'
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

### 7.3 接入方指令审计（默认开启，可关闭）

接入方指令审计**默认开启**——读写接入方连入时终端会看到提示 `[qmate] 本会话接入方指令将被记录用于审计`；只读接入方不能输入，不记录也不提示。需要关闭时，在服务端设置 `QMATES_RECORD_VIEWER_COMMANDS=0` 再部署：

```sh
# docker 模式：加环境变量
docker run -d --name qmate-server ... -e QMATES_RECORD_VIEWER_COMMANDS=0 qmate-ssh-server:latest

# 或重跑部署脚本
QMATES_HOSTNAME=1.2.3.4 QMATES_PORT_ADVERTISE=2200 \
  QMATES_RECORD_VIEWER_COMMANDS=0 scripts/deploy-server.sh
```

记录走服务端日志，自动带会话 tag / 角色 / 时间，按会话查取：

```text
2026-12-09T15:20:45.102Z INFO  [25ee67ca] viewer  viewer command ip=198.51.100.22 text="ls -l /opt"
2026-12-09T15:20:48.337Z INFO  [25ee67ca] viewer  viewer command ip=198.51.100.22 text="cd /tmp"
```

- 实现：hook 在备控按键进入服务端的第一站（`src/qmate-ssh-client-pty.c` 的 `on_ssh_channel_read()`），用行缓冲组装：可打印字符追加、Backspace 删除、回车成一条记录；方向键/Tab 补全等转义序列跳过（**近似处理**）。
- **边界**：不做密码/token 识别，这类输入会原样记录；多行粘贴按行拆开；设为 `=0` 即停止记录。**这是终端内容监控——默认开启意味着所有接入方默认被明示告知（提示已内置），请确保在知情授权的环境使用**。

### 7.4 其他建议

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

### 9.1 服务端环境变量（容器内 / 原生进程）

| 变量 | 默认值 | 说明 |
| ---- | ------ | ---- |
| `QMATES_KEYS_PATH` | 无（必须设） | host keys 目录 |
| `QMATES_PORT_LISTEN` | 2200 | 监听端口 |
| `QMATES_PORT_ADVERTISE` | 同 LISTEN | 对外端口，用于生成连接串 |
| `QMATES_HOSTNAME` | 容器 hostname | 对外地址，用于生成连接串 |
| `QMATES_WEBSOCKET` | 0 | 是否启用 websocket（named sessions 需要） |
| `QMATES_WEBSOCKET_HOSTNAME` | 无 | websocket 地址 |
| `QMATES_PROXY_PROTOCOL` | 0 | 是否解析 PROXY protocol |
| `QMATES_FILE_DIR` | `$HOME/qmate-files` | 文件传输目录 |
| `QMATES_FILE_QUOTA` | 5368709120（5 GB） | 文件总配额（字节） |
| `QMATES_RECORD_VIEWER_COMMANDS` | 1 | 接入方指令审计，默认开启；`0` 关闭 |
| `QMATES_RESIZE_MODE` | viewer | 尺寸策略：`viewer`/`initiator`/`off` |

### 9.2 部署脚本与服务端运行变量（`scripts/deploy-server.sh` 透传）

| 变量 | 默认值 | 说明 |
| ---- | ------ | ---- |
| `QMATES_HOSTNAME` | 自动探测局域网 IP | 对外地址，必须是发起方/接入方能访问的 IP 或域名 |
| `QMATES_PORT_LISTEN` | 原生模式跟随 `QMATES_PORT_ADVERTISE`（docker 模式 2200） | 监听端口（原生模式=服务端监听端口；docker 模式=容器内端口） |
| `QMATES_PORT_ADVERTISE` | 同 LISTEN | 对外端口，用于生成连接串 |
| `QMATES_KEYS_DIR` | `$BASE/keys`（脚本目录上一级） | host keys 目录 |
| `QMATES_RESIZE_MODE` | `viewer` | 尺寸策略：`viewer` 接入方优先（默认）、`initiator` 固定发起方、`off` 不调整 pane/PTY（排查渲染问题用） |
| `QMATES_FILE_DIR` | `$HOME/qmate-files` | 文件传输目录 |
| `QMATES_FILE_QUOTA` | `5368709120`（5 GB） | 文件总配额（字节） |
| `QMATES_RECORD_VIEWER_COMMANDS` | `1` | 接入方指令审计，默认开启；设 `0` 关闭 |
| `QMATES_SYSTEMD` | `auto` | 原生模式的进程管理：`auto`/`yes` 写 systemd 单元（开机自启+崩溃重启），`no` 强制 nohup 后台进程 + pidfile |
| `QMATES_IMAGE` | `qmate-ssh-server:latest` | docker 回退模式的镜像名 |
| `QMATES_CONTAINER` | `qmate-server` | docker 回退模式的容器名 |
| `QMATES_IMAGE_TAR` | 自动发现部署目录/`dist/` 下的 `qmate-ssh-server.tar` | docker 回退模式的镜像 tar 路径，优先导入而非现场构建 |
| `QMATES_ALPINE_MIRROR` | 官方源 | docker 回退模式现场构建时，alpine 换源（如清华源） |

### 9.3 客户端配置项（`~/.qmate.conf`）

| 配置项 | 说明 |
| ------ | ---- |
| `qmates-server-sealed` | 加密后的 host/port/user（`qmate seal` 生成，配置不落明文） |
| `qmates-server-host` | 服务端地址（明文，和 sealed 二选一） |
| `qmates-server-port` | 服务端端口（明文，和 sealed 二选一） |
| `qmates-server-user` | SSH 用户名（任意合法字符串） |
| `qmates-server-rsa-fingerprint` | RSA host key 指纹（SHA256） |
| `qmates-server-ed25519-fingerprint` | ED25519 host key 指纹（SHA256） |
| `qmates-server-version` | 客户端版本字符串（可选，默认 `qmate-1.0`） |

### 9.4 命令速查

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
qmate help                                           # 子命令与选项
qmate completion bash|zsh                            # 输出 shell 补全脚本
qmate tag <码|token>                                 # 连接码对应的服务端日志 tag

# 文件传输（需存活会话 token）
qmate send ./a.sh -j <码>                            # 上传
qmate ls -j <码>                                     # 查看
qmate recv a.sh ./a.sh -j <码>                       # 下载
qmate rm a.sh -j <码>                                # 删除

# 接入方
qmate join <码>                                       # 用连接码接入（推荐，读写）
qmate join <ro-码>                                    # 只读
ssh -p 2200 <token>@<host>                           # 标准 ssh（需明文地址端口）
ssh -p 2200 ro-<token>@<host>                        # 标准 ssh 只读
```
