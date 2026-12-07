# btop_service

[简体中文](README.md) | [English](README.en.md)

`btop_service` 是 [btop](https://github.com/aristocratos/btop) 的独立 Linux 分支。
它将交互式终端界面替换为只读 HTTP JSON 监控服务。

> `btop_service` 与 btop 项目及其维护者没有隶属关系，也未获得其官方认可。
> 使用 btop 名称仅用于说明本项目来源。

## 功能

- 只读 HTTP JSON API
- 可选 API Key 验证；通配或公网监听地址强制启用
- CORS 跨域访问；默认允许任意 Origin，可用 `--cors <origin>` 收紧或 `--cors none` 关闭
- CPU 使用率、每核心使用率、平均负载、频率、温度和功耗
- 内存、交换分区和挂载磁盘使用情况
- 各网络接口的地址、吞吐量和累计流量
- 进程列表，包含 PID、用户、命令行、CPU、内存、线程数和状态
- 可选的 NVIDIA、AMD 和 Intel GPU 采集
- 后台定时采样并缓存响应
- 收到 `SIGINT` 或 `SIGTERM` 时优雅退出

## 环境要求

- Linux
- CMake 3.25 或更高版本
- 通过项目检查的 C++23 编译器
- POSIX 线程

GPU 支持默认启用。NVML、ROCm SMI 等厂商库会在可用时动态加载，
因此构建时不需要安装这些库。

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

构建不包含 GPU 采集的版本：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBTOP_GPU=OFF
cmake --build build -j"$(nproc)"
```

### 预编译包适用范围

Release 中的 amd64 预编译包在 **Ubuntu 24.04** 上构建，文件名带有
`ubuntu24.04`，依赖：

- `GLIBC_2.38` 或更高版本
- `GLIBCXX_3.4.32` 或更高版本

它不能直接在 Debian 12（glibc 2.36）等较旧系统上运行。

### 其他 Linux 发行版：源码编译

其他发行版请先安装构建依赖，再从源码构建。

Debian / Ubuntu：

```bash
sudo apt update
sudo apt install -y build-essential cmake git
```

Fedora / RHEL：

```bash
sudo dnf install -y gcc-c++ make cmake git
```

Arch Linux：

```bash
sudo pacman -S --needed base-devel cmake git
```

然后拉取源码、编译并安装：

```bash
git clone https://gitcode.com/pkmll/btop_service.git
cd btop_service

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBTOP_GPU=ON
cmake --build build-release -j"$(nproc)"
ctest --test-dir build-release --output-on-failure

sudo sh ./install.sh
```

源码构建后的二进制只依赖当前发行版的 glibc/libstdc++，可以迁移到同一
发行版和 ABI 环境的其他机器。

如果 CMake 或编译器版本检查失败，请安装满足项目要求的 CMake 3.25+、C++23
编译器和 POSIX 线程支持。Debian 12 自带的 `cmake`/`g++` 通常可以满足最低
版本要求。

## 运行

```bash
./build/btop_service
```

默认值：

- 监听地址：`127.0.0.1`
- 端口：`8080`
- 采样间隔：`2000` 毫秒
- API Key：回环和私网地址默认不要求；`0.0.0.0`、`::` 和公网地址强制要求
- CORS：默认 `*`；`--cors none` 关闭，`--cors <origin>` 只允许一个精确来源

参数：

```text
--host <address>     监听地址
--port <port>        监听端口，1-65535
--interval <ms>      采样间隔，>= 100
--api-key <key>      设置访问 Key，至少 16 个字符
--require-api-key    即使监听本机/局域网也要求 Key
--cors <origin>      CORS：'*'（默认）、'none' 或单个允许来源
--help               显示帮助
--version            显示版本
```

示例。`0.0.0.0` 属于通配地址，必须配置 Key。推荐将 Key 保存到
可执行文件同目录的 `.env`：

```bash
# 源码构建的二进制位于 build/，因此 .env 也放在 build/
cp .env.example build/.env
chmod 600 build/.env
# 编辑 build/.env，设置 BTOP_SERVICE_API_KEY=至少 16 个字符的随机值

./build/btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

发布包中的 `btop_service` 和 `.env.example` 位于同一目录，直接在二进制
目录执行：

```bash
cp .env.example .env
chmod 600 .env
# 编辑 .env 后启动
./btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

也可以使用发布包中的脚本自动生成随机 Key，无需手工编辑：

```bash
./generate-env.sh
./btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

脚本会在自身所在目录创建权限为 `600` 的 `.env`。已有 `.env` 时默认
拒绝覆盖，需要替换时使用 `./generate-env.sh --force`。如果选择手动配置，
继续使用 `.env.example`。

也可以不落盘，使用环境变量：

```bash
export BTOP_SERVICE_API_KEY="$(openssl rand -hex 32)"
./build/btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

本机或私网地址可以不带 Key；也可以主动启用：

```bash
BTOP_SERVICE_API_KEY="your-key-at-least-16-chars" ./build/btop_service --require-api-key
```

### API Key 与 `.env`

Key 来源优先级从高到低：

1. `--api-key <key>`
2. `BTOP_SERVICE_API_KEY` 环境变量
3. 可执行文件同目录的 `.env`

`.env` 只从 `btop_service` 可执行文件所在目录读取，不读取启动时的当前
工作目录。文件格式：

```dotenv
# 注释
BTOP_SERVICE_API_KEY=your-key-at-least-16-chars
```

也支持 `export BTOP_SERVICE_API_KEY=...` 和单双引号。重复定义
`BTOP_SERVICE_API_KEY` 会导致启动失败。建议执行 `chmod 600 .env`；
如果文件对组或其他用户可读，服务会输出警告。`.env` 已被加入
`.gitignore`，不要提交真实 Key。

## 开机自启（systemd）

### 自动安装

仓库中提供 `install.sh`；发布包会把所有文件放在单独目录中。解压后进入该目录，
用 `sh` 运行安装脚本，这样即使下载目录挂载为 `noexec` 也不会出现
`Permission denied`：

```bash
tar -xzf btop_service-1.4.7-ubuntu24.04-amd64.tar.gz
cd btop_service-1.4.7-ubuntu24.04-amd64
sudo sh ./install.sh
```

脚本默认安装到 `/opt/btop_service`，生成 systemd 服务并立即启用。

安装后可以直接使用 `/opt/btop_service/uninstall.sh` 卸载。默认配置：

- 监听：`0.0.0.0:8080`
- 采样间隔：`2000` 毫秒
- 安装目录：`/opt/btop_service`
- 配置文件：`/opt/btop_service/.env`
- 服务名：`btop_service.service`

安装脚本会在 `.env` 不存在时自动生成随机 API Key；已有的
`/opt/btop_service/.env` 不会被覆盖。服务单元默认以 `root` 运行，以便读取
完整系统指标；如果已有手动启动的 `btop_service` 占用同一端口，请先停止它。

常用参数：

```text
--host <address>      监听地址
--port <port>         监听端口
--interval <ms>       采样间隔
--install-dir <dir>   安装目录
--cors <origin>       CORS：'*'（默认）、'none' 或单个允许来源
--no-key              不创建 .env，仅适用于本机/私网地址
--no-start            只安装服务，不立即启动
--dry-run             只显示计划，不修改系统
```

例如只允许本机访问且不要求 Key：

```bash
sudo sh ./install.sh --host 127.0.0.1 --no-key
```

只允许一个前端来源：

```bash
sudo sh ./install.sh --cors https://frontend.example
```

关闭跨域访问：

```bash
sudo sh ./install.sh --cors none
```

查看生成的 Key：

```bash
sudo sed -n 's/^BTOP_SERVICE_API_KEY=//p' /opt/btop_service/.env
```

修改 `.env` 后重启服务：

```bash
sudo systemctl restart btop_service.service
```

如果系统没有运行 systemd，安装脚本会保留文件但不启动服务，稍后可执行：

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now btop_service.service
```

### 手动配置（复制粘贴）

不使用 `install.sh` 时，进入解压后的发布包目录执行：

```bash
# 1. 安装程序、配置示例和文档
sudo install -d -m 0755 /opt/btop_service
sudo install -m 0755 btop_service generate-env.sh uninstall.sh /opt/btop_service/
sudo install -m 0644 .env.example LICENSE NOTICE README.md README.en.md \
  THIRD_PARTY_NOTICES.md /opt/btop_service/

# 2. 生成随机 API Key（或改用 .env.example 手动编辑）
sudo sh -c 'cd /opt/btop_service && ./generate-env.sh'

# 3. 创建 systemd 服务
sudo tee /etc/systemd/system/btop_service.service >/dev/null <<'EOF'
[Unit]
Description=btop_service HTTP resource monitor
Documentation=https://gitcode.com/pkmll/btop_service
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=root
Group=root
WorkingDirectory=/opt/btop_service
ExecStart=/opt/btop_service/btop_service --host 0.0.0.0 --port 8080 --interval 2000
Restart=on-failure
RestartSec=3
TimeoutStopSec=10
UMask=0077
NoNewPrivileges=true
PrivateTmp=true

[Install]
WantedBy=multi-user.target
EOF

# 4. 启用并立即启动
sudo systemctl daemon-reload
sudo systemctl enable --now btop_service.service
```

服务管理：

```bash
sudo systemctl status btop_service.service --no-pager
sudo journalctl -u btop_service.service -f
sudo systemctl restart btop_service.service
sudo systemctl disable --now btop_service.service
```

### 卸载与清理

使用安装目录中的 `uninstall.sh`（也可使用发布包中的同名脚本）停止并删除
systemd 服务、程序和已知安装文件。默认保留 `.env`，避免误删 API Key：

```bash
sudo /opt/btop_service/uninstall.sh
```

完全清理，包括 `.env` 和已空的安装目录：

```bash
sudo /opt/btop_service/uninstall.sh --purge
```

可先查看计划：

```bash
./uninstall.sh --dry-run
```

卸载脚本只删除已知文件，不使用 `rm -rf`；安装目录中如果有其他文件会保留
并给出提示。使用自定义安装目录或 systemd 目录时，传入相同的
`--install-dir` / `--service-dir`。

手动清理（复制粘贴）：

```bash
# 停止并禁用服务
sudo systemctl disable --now btop_service.service 2>/dev/null || true
sudo rm -f /etc/systemd/system/btop_service.service
sudo rm -f /etc/systemd/system/multi-user.target.wants/btop_service.service
sudo systemctl daemon-reload 2>/dev/null || true

# 删除程序和文档
sudo rm -f /opt/btop_service/btop_service
sudo rm -f /opt/btop_service/generate-env.sh
sudo rm -f /opt/btop_service/.env.example
sudo rm -f /opt/btop_service/LICENSE
sudo rm -f /opt/btop_service/NOTICE
sudo rm -f /opt/btop_service/README.md
sudo rm -f /opt/btop_service/README.en.md
sudo rm -f /opt/btop_service/THIRD_PARTY_NOTICES.md

# 仅在确认不再需要 Key 时删除配置
sudo rm -f /opt/btop_service/.env

# 删除空目录（有未知文件时 rmdir 会自动保留）
sudo rmdir /opt/btop_service 2>/dev/null || true
```

## API

完整的 JSON 根对象、各字段类型、单位、`null` 语义和错误响应见
[API.md](API.md)。

### `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

### `GET /api/v1/metrics`

接口返回紧凑 JSON，格式化应由客户端完成：

```bash
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

启用 API Key 后，所有端点都要求验证：

```bash
curl -H "Authorization: Bearer $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .

# 也支持 X-API-Key
curl -H "X-API-Key: $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

响应包含 `cpu`、`memory`、`disks`、`network`、`processes` 和 `gpus`
等部分。平台或设备无法提供的值会表示为 `null` 或空数组。

## 安全

默认只监听回环地址。API Key 策略如下：

- `127.0.0.0/8`、`::1`、RFC1918 私网、IPv6 ULA 和 link-local 地址默认不要求 Key。
- `0.0.0.0`、`::`、公网地址或解析到公网的主机名必须配置 Key，否则拒绝启动。
- 在允许免 Key 的地址上，也可以通过 `--api-key`、`BTOP_SERVICE_API_KEY`
  或 `--require-api-key` 主动启用验证。
- Key 至少 16 个字符，不能包含空白或控制字符。
- 推荐使用可执行文件同目录、权限为 `600` 的 `.env`；也可以使用
  `BTOP_SERVICE_API_KEY`。`--api-key` 会出现在进程参数中。
- 请求使用 `Authorization: Bearer <key>` 或 `X-API-Key: <key>`，
  不要把 Key 放进 URL 查询参数。

服务不提供 TLS。监控响应中会包含进程命令行、用户名、网络地址以及其他
主机信息，不要将服务直接暴露在不可信网络中。远程访问时请配合防火墙、
TLS 终止反向代理或私有覆盖网络。

默认 CORS 允许任意 Origin（`*`）。在本机/局域网免 Key 模式下，任意网页
都可以读取该服务的响应；启动时服务会输出警告。可通过 `--cors none` 关闭，
或用 `--cors https://frontend.example` 只允许一个精确来源。白名单模式不会
向陌生 Origin 发送任何 `Access-Control-Allow-*` 头。

## 项目状态

本仓库只包含 Linux 服务实现。上游 btop 的 TUI、非 Linux 采集器、
主题、桌面资源和相关文档不属于本分支。

## 许可证

本项目使用 Apache License 2.0 授权，详见 [`LICENSE`](LICENSE)。

上游署名和修改说明见 [`NOTICE`](NOTICE)，第三方组件声明见
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。

Apache-2.0 不授予商标权。使用本项目的名称或品牌前，请阅读上述
来源说明和免责声明。