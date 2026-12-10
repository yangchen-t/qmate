# qmate 本地服务搭建记录

记录时间：2026-12-08
工作目录：`~/qmate`

> 本文是本地搭建**过程记录**（当时构建镜像用的还是 alpine 3.16，现已升级为
> alpine 3.20）。早期章节的排查细节属于历史过程，**最新的功能与用法以
> [README.md](../README.md) 和 [DEPLOY.md](DEPLOY.md) 为准**；日常部署直接用
> `scripts/deploy-server.sh`（见 DEPLOY.md 第 3 节）。

## 1. 目标

在本地启动 `qmate-ssh-server`，验证它能够接受 SSH 连接、正确标识自身并处理 `subsystem` 请求；把从编译到验证的全过程记录下来。

## 2. 环境

| 项目 | 值 |
| ---- | -- |
| 宿主机系统 | Ubuntu 24.04 |
| Docker | 29.0.0 |
| 构建基础镜像 | `alpine:3.16`（Dockerfile 多阶段构建） |
| 服务监听端口 | 2200 |
| SSH host keys | RSA 3072 + ED25519，由 `create_keys.sh` 生成 |

## 3. 从零编译镜像

### 3.1 完全无缓存的尝试（未成功）

第一条路是禁用所有缓存、从头拉取基础镜像并重新下载全部依赖：

```sh
docker build --no-cache -f docker/Dockerfile -t qmate-ssh-server:latest .
```

现象：卡在 `apk add`（alpine 3.16 的旧包源）。进程状态为 `S`（sleeping），没有建立任何 socket 连接，40 分钟没有任何进展。改用 `--network=host` 后下载可以开始，但 build 层的 53 个包只装到 21 个就再次停滞约 20 分钟。结论：alpine 3.16 的软件源在当前网络环境下不适合做完整的 `--no-cache` 重建。

### 3.2 最终方案：依赖层复用缓存 + 源码层强制从零重编

用一份临时 Dockerfile（`/tmp/qmate-forcebuild.dockerfile`，内容与项目 `Dockerfile` 相同，仅在 `RUN ./build.sh` 前增加一行 `ARG CACHEBUST=1`），通过 build-arg 让编译层缓存失效，确保源码从零全量编译，同时依赖层继续复用已经下载好的缓存：

```sh
docker build \
  -f /tmp/qmate-forcebuild.dockerfile \
  --build-arg CACHEBUST="$(date +%s%N)" \
  -t qmate-ssh-server:latest .
```

结果：编译层完整执行 `autogen.sh → build.sh release --prefix=/usr → make install`，约 90 个源文件全部重新编译、链接，耗时 10.5 秒；`make install` 安装 `/usr/bin/qmate-ssh-server` 成功。镜像 ID：`dc5d3c405371`。

## 4. 生成 SSH host keys

```sh
cd ~/qmate
scripts/create_keys.sh
```

生成结果：

```text
keys/ssh_host_rsa_key        SHA256:7CZSBv/f6wdemm2gNvbahIwOZuvh0okRAwkugj2KCvI
keys/ssh_host_ed25519_key    SHA256:RXf9h4N6MnLn+1+5mQI85rKskuP7xajvwDGL+36Vb7Q
```

脚本提示改用 qmate 自己的配置项（`.qmates.conf`、`qmates-server-*`），不再出现 tmate 字样。

## 5. 启动服务

```sh
docker run -d --name qmate-local-test \
  --cap-add SYS_ADMIN \
  -e QMATES_KEYS_PATH=/keys \
  -e QMATES_PORT_LISTEN=2200 \
  -p 2200:2200 \
  -v ~/qmate/keys:/keys:ro \
  qmate-ssh-server:latest
```

参数说明：

- `--cap-add SYS_ADMIN`：`get_in_jail()` 使用 `unshare(CLONE_NEWPID|CLONE_NEWIPC|CLONE_NEWNS|CLONE_NEWNET)`，需要该 capability。
- `QMATES_KEYS_PATH`：入口脚本中该变量没有默认值，必须显式指定，否则会传入空 `-k` 参数。
- `-v ...:/keys:ro`：把宿主机生成的 host keys 以只读方式挂载进容器。

## 6. 故障排查：启动即段错误

第一次启动容器后立即退出，`docker inspect` 显示 `ExitCode=139`（SIGSEGV），且没有任何日志输出。用 gdb 抓取堆栈：

```sh
docker run --rm --cap-add SYS_ADMIN --cap-add SYS_PTRACE \
  --security-opt seccomp=unconfined \
  -v ~/qmate/keys:/keys:ro \
  --entrypoint gdb qmate-ssh-server:latest \
  -q -batch -ex 'set pagination off' -ex 'run' -ex 'bt' \
  --args /usr/bin/qmate-ssh-server -p 2200 -q 2200 -k /keys
```

堆栈：

```text
Program received signal SIGSEGV, Segmentation fault.
0x... in getframeaddr () from /usr/lib/libexecinfo.so.1
#0  getframeaddr () from /usr/lib/libexecinfo.so.1
#1  backtrace () from /usr/lib/libexecinfo.so.1
#2  qmate_preload_trace_lib ()
#3  main ()
```

原因：`qmate_preload_trace_lib()` 在启动时调用 `backtrace()` 预加载 trace 库，而 alpine 的 musl libc 搭配 libexecinfo 时该调用会直接崩溃（glibc 上无此问题）。

修复（`qmate-debug.c`）：仅在 glibc 上执行该预加载，musl 上跳过。

```c
void qmate_preload_trace_lib(void)
{
#ifdef __GLIBC__
       void *array[1];
       backtrace(array, 1);
#endif
       /* musl's libexecinfo backtrace() faults at startup; skip preloading */
}
```

修复后按第 3.2 节的方式重新构建镜像（新 ID `dc5d3c405371`），并重新导出 tar 文件。

## 7. 服务启动验证

容器与端口状态：

```text
Up ... 0.0.0.0:2200->2200/tcp, [::]:2200->2200/tcp

LISTEN 0  4096  0.0.0.0:2200  0.0.0.0:*
LISTEN 0  4096  [::]:2200     [::]:*
```

容器内进程：

```text
PID 1 root  qmate-ssh-server -p 2200 -q 2200 -k /keys
```

服务日志：

```text
Loading key /keys/ssh_host_rsa_key
Loading key /keys/ssh_host_ed25519_key
Accepting connections on :2200
```

## 8. SSH 连通性测试

### 8.1 握手与 banner

```sh
ssh -vvv -p 2200 \
  -o StrictHostKeyChecking=no \
  -o UserKnownHostsFile=/dev/null \
  -o ConnectTimeout=5 \
  -o PreferredAuthentications=none \
  localhost true
```

关键输出：

```text
debug1: Connection established.
debug1: Local version string SSH-2.0-OpenSSH_9.6p1 Ubuntu-3ubuntu13.20
debug1: Remote protocol version 2.0, remote software version qmate
debug1: Authenticating to localhost:2200 as 'wwl'
```

远端软件版本为 `qmate`，说明 SSH banner 的修改生效。

### 8.2 subsystem 请求

```sh
ssh -s -p 2200 \
  -o StrictHostKeyChecking=no \
  -o UserKnownHostsFile=/dev/null \
  -o ConnectTimeout=5 \
  localhost qmate
```

服务日志新增：

```text
[pdFs...] Spawning daemon ip=172.17.0.1
[pdFs...] Session terminated
```

说明服务端接受了 `subsystem "qmate"` 请求，进入了 daemon 角色，会话正常建立并结束。此前已删除 `tmate` 兼容别名，所以旧客户端发送 `subsystem "tmate"` 会被拒绝。

## 9. 交付物

| 项目 | 值 |
| ---- | -- |
| Docker 镜像 | `qmate-ssh-server:latest` |
| 镜像 ID | `dc5d3c405371` |
| 镜像大小 | 66.6 MB |
| 镜像文件 | `~/qmate/dist/qmate-ssh-server.tar`（66 MB） |
| 测试容器 | `qmate-local-test`（已停止，可用 `docker start qmate-local-test` 重启） |
| 客户端命令 | `qmate`（可执行，读 `~/.qmate.conf` 发起共享） |

导入镜像：

```sh
docker load -i dist/qmate-ssh-server.tar
```

## 10. 复现命令速查

```sh
# 1. 生成 host keys
cd ~/qmate && scripts/create_keys.sh

# 2. 构建镜像（源码层从零重编）
docker build -f /tmp/qmate-forcebuild.dockerfile \
  --build-arg CACHEBUST="$(date +%s%N)" \
  -t qmate-ssh-server:latest .

# 3. 启动服务
docker run -d --name qmate-local-test \
  --cap-add SYS_ADMIN \
  -e QMATES_KEYS_PATH=/keys -e QMATES_PORT_LISTEN=2200 \
  -p 2200:2200 \
  -v "$PWD/keys:/keys:ro" \
  qmate-ssh-server:latest

# 4. 查看日志
docker logs -f qmate-local-test

# 5. 测试连接
ssh -s -p 2200 -o StrictHostKeyChecking=no \
  -o UserKnownHostsFile=/dev/null localhost qmate

# 6. 停止服务
docker stop qmate-local-test
```

## 11. 已知事项

- `qmate-debug.c` 的 musl 兼容修改是为了让本地 alpine 镜像能正常启动；崩溃堆栈打印在 musl 上仍可能不可用，但不影响服务本身。
- 完全无缓存的镜像重建受 alpine 3.16 软件源下载速度限制；如需严格的全层重建，建议先把 Dockerfile 的基础镜像换成仍在维护的 alpine 版本，或改用 glibc 基础镜像。
  （**已落实**：Dockerfile 现基于 alpine 3.20，且支持 `ALPINE_MIRROR` build-arg 换源。）

## 12. 发起方（daemon）配置

本仓库同时提供服务端与客户端 CLI。客户端 `client/qmate` 是完整实现：完成 SSH + msgpack 握手，把本地 shell 的 PTY 同步到服务端。

### 12.1 握手协议

1. 建立 SSH 连接并请求 `subsystem "qmate"`。**必须开启 SSH 压缩**（服务端 `ssh_options_set(SSH_OPTIONS_COMPRESSION, "yes")` 强制要求），因此用 OpenSSH 的 `ssh -C`。
2. 通过 channel 发送 msgpack `HEADER` 消息：

   ```text
   [QMATES_OUT_HEADER(0), proto_version(int), version(string)]
   ```

   当前客户端用 `proto_version = 6`，需在 HEADER 之后再发一条 `QMATES_OUT_READY` 消息，服务端才进入接受连接状态（`proto < 6` 时服务端在 HEADER 后会自动 ready）。

3. 发送 `SYNC_LAYOUT` 消息，让服务端创建可接入的 window/pane：

   ```text
   [QMATES_OUT_SYNC_LAYOUT(1), sx, sy,
    [[win_idx, name, [[pane_id, sx, sy, xoff, yoff], ...], active_pane_id], ...],
    active_win_idx]
   ```

4. 保持 channel 打开。服务端会下发 `NOTIFY`（含连接串）、`SET_ENV`、`READY` 消息；channel 关闭则共享会话终止。

### 12.2 使用 qmate 命令发起（与 tmate 相同的方式）

本仓库提供了客户端命令 `qmate`，启动方式与原来的 tmate 完全一致：写 `~/.qmate.conf`，运行 `qmate`。

`~/.qmate.conf` 示例：

```text
# qmate 客户端配置
set -g qmates-server-host 1.2.3.4
set -g qmates-server-port 2200
set -g qmates-server-user qmate
```

这也正是 `create_keys.sh` 结尾打印的那几行 `set -g qmates-server-*` 的用途——它们是给**客户端**写的，服务端不读它们。

写好配置后：

```sh
qmate                    # 读 ~/.qmate.conf，发起共享
```

`qmate` 在后台 fork 本地 shell，把它的输入输出通过 msgpack 通道与服务端同步，因此接入的 viewer 能看到真实终端并操作。协议编解码已内置在 `qmate` 里（Python 标准库实现），无需 pip 安装任何包。

安装到 PATH（在发起共享的机器上）：

```sh
cp client/qmate /usr/local/bin/qmate
```

也可用参数覆盖配置：`qmate <host> <port> [user]`，或用 `-c` 指定其他配置文件。

依赖：Python 3 标准库、OpenSSH 客户端（无需 pip 包）。

**加密配置（地址/端口不落明文）**：用 `qmate seal <host> <port> [user]` 生成 `set -g qmates-server-sealed <码>`，写入 `~/.qmate.conf` 替代明文 host/port/user，qmate 启动时解密。seal 是确定性加密：同一 host/port/user 每次得到同一个值，配置不漂移；`qmate join` 连接码仍每次随机。

**连接码接入**：`qmate` 发起后会打印 `qmate join <码>`（不显示服务器地址/端口）。接入方运行 `qmate join <码>`，qmate 解码出 host/port/token 后再 ssh 连入。接入方需要 qmate；若只能用标准 ssh，则必须知道明文地址端口。

**共享标识**：共享 shell 的提示符带 `[qmate]` 前缀（兼容 starship/p10k），双方常驻可见；光标红色闪烁；历史用 `Shift+PageUp`/滚轮；多行粘贴作为整体（bracketed paste）。

输出示例：

```text
[initiator] HEADER sent: 13 bytes 930005a9716d6174652d312e30
[initiator] SYNC_LAYOUT sent
Note: clear your terminal before sharing readonly access
ssh session read only: ssh -p2200 ro-xxxx@host
ssh session: ssh -p2200 xxxx@host
[env] qmates_ssh=ssh -p2200 xxxx@host
[initiator] READY - 共享会话已就绪
```

其中 `ssh session:` 后面的就是给接入方用的连接串。只读连接串用 `ro-` 前缀的 token。

### 12.3 端到端验证结果

- 发起方脚本发送 HEADER + SYNC_LAYOUT 后，服务端日志：`Spawning daemon` → `qmate version=..., protocol=6`。
- 另一台机器用下发的 token 执行 `ssh -p2200 <token>@<host>`，服务端日志：`Spawning pty client` → `Client joined (cid=1)`，viewer 成功进入共享终端。
- 发起方 Ctrl-C 退出后，会话终止。

### 12.4 加密与服务器身份验证

**加密是 SSH 协议层的事，不需要在配置里写任何东西。** 客户端（OpenSSH）和服务端（libssh）自动做 DH 密钥交换 + AES/ChaCha20 对称加密 + HMAC 完整性校验。所有 msgpack 消息、PTY 数据、按键都跑在这条加密通道里。

配置里的 fingerprint（来自 `create_keys.sh` 的输出）不参与加密，它的作用是**验证服务器身份、防中间人攻击（MITM）**。`qmate` 命令会：

1. 用 `ssh-keyscan` 取服务器的 RSA/ED25519 公钥；
2. 用 `ssh-keygen -lf -E sha256` 算出指纹，与配置里的 `qmates-server-*-fingerprint` 比对；
3. 全部匹配才把公钥写入临时 `known_hosts` 并以 `StrictHostKeyChecking=yes` 连接；任何一个不匹配就拒绝连接。

三种情况（均已实测）：

| 配置 | 行为 |
| ---- | ---- |
| fingerprint 正确 | 静默通过，正常发起共享（校验失败才有详细报错） |
| fingerprint 错误 | 打印「已拒绝连接」，退出，不发起共享 |
| 未配置 fingerprint | 打印 MITM 警告，退回 `StrictHostKeyChecking=no` 继续（不推荐） |

所以完整配置是五项：

```text
set -g qmates-server-host 1.2.3.4
set -g qmates-server-port 2200
set -g qmates-server-user qmate
set -g qmates-server-rsa-fingerprint SHA256:...        # create_keys.sh 打印的
set -g qmates-server-ed25519-fingerprint SHA256:...    # create_keys.sh 打印的
```

**接入方认证**：token 就是 SSH 用户名，相当于共享链接。默认 `none` 认证，知道 token 就能连。若要更严格，服务端启动加 `-A` 强制 `authorized_keys`，此时接入方必须带匹配公钥。

### 12.5 部署注意

- 连接串里的 host 取自服务端的 `-h` 参数（环境变量 `QMATES_HOSTNAME`）。部署时必须设为对外可达的 IP/域名，否则下发的连接串里会是容器 hostname。
- 对外端口与容器内端口不同时，用 `QMATES_PORT_ADVERTISE` 指定对外端口（见第 8 节）。
