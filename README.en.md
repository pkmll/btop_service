# btop_service

[简体中文](README.md) | English

`btop_service` is an independent, Linux-only fork of [btop](https://github.com/aristocratos/btop).
It replaces the interactive terminal interface with a read-only HTTP JSON
monitoring service.

> `btop_service` is not affiliated with or endorsed by the btop project or its
> maintainers. The btop name is used only to describe the origin of this work.

## Features

- Read-only HTTP JSON API sharing its field contract with Windows `btop4win_service`
- Optional API key authentication; loopback is keyless by default, private ranges require an explicit opt-in, wildcard/public addresses always require a key
- Multiple rotating API keys, concurrent connection limits, per-client rate limiting, and authentication lockout
- Configurable CORS: wildcard, disabled, or a comma-separated allowlist
- CPU usage, per-core usage, load average, frequency, temperature, and power
- Memory, swap, and mounted disk usage
- Per-interface network addresses, throughput, and totals
- Process list with PID, user, command, CPU, memory, threads, and state
- Optional NVIDIA, AMD, and Intel GPU collection
- Process field trimming with `--process-fields`, hidden command/user, entry limits, or complete disable
- Background sampling with cached responses; worker threads keep slow clients from blocking others
- `/health` reports sampler state, duration, entry counts, and degraded errors
- Graceful shutdown on `SIGINT` and `SIGTERM`

## Requirements

- Linux
- CMake 3.25 or newer
- A C++23 compiler supported by the project checks
- POSIX threads

GPU support is enabled by default. Vendor libraries such as NVML or ROCm SMI
are loaded dynamically when available, so they are not required at build time.

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

To build without GPU collection:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBTOP_GPU=OFF
cmake --build build -j"$(nproc)"
```

### Prebuilt package compatibility

The amd64 archive attached to the release is built on **Ubuntu 24.04** and its
filename includes `ubuntu24.04`. It requires:

- `GLIBC_2.38` or newer
- `GLIBCXX_3.4.32` or newer

It cannot run directly on Debian 12 (glibc 2.36) or other older systems.

### Other Linux distributions: build from source

Install the build dependencies for your distribution, then build from source.

Debian / Ubuntu:

```bash
sudo apt update
sudo apt install -y build-essential cmake git
```

Fedora / RHEL:

```bash
sudo dnf install -y gcc-c++ make cmake git
```

Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake git
```

Then clone, build, and install:

```bash
git clone https://gitcode.com/pkmll/btop_service.git
cd btop_service

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBTOP_GPU=ON
cmake --build build-release -j"$(nproc)"
ctest --test-dir build-release --output-on-failure

sudo sh ./install.sh
```

A source-built binary depends only on the host distribution's glibc and
libstdc++ ABI, so it can be moved to machines with the same ABI environment.

If the CMake or compiler version checks fail, install CMake 3.25+, a C++23
compiler, and POSIX thread support. The versions shipped by Debian 12 normally
meet the minimum requirements.

## Run

```bash
./build/btop_service
```

Defaults:

- Address: `127.0.0.1`
- Port: `8080`
- Sampling interval: `2000` ms
- API key: loopback is keyless by default; private ranges require a key unless
  `--allow-private-network` is given; `0.0.0.0`, `::`, and public addresses always require one
- CORS: `*` by default; `--cors none` disables it; `--cors a,b` allows multiple exact origins
- Concurrent connections: 16; rate limiting off; authentication lockout after 5 failures for 60 seconds

Options:

```text
--host <address>        Listen address
--port <port>           Listen port, 1-65535
--interval <ms>         Sampling interval, >= 100
--api-key <key[,key]>   Require a key, at least 16 characters; comma-separated keys allow staged migration
--require-api-key       Require a key even on loopback
--allow-private-network Allow keyless access from private ranges
--cors <origins>        CORS: '*', 'none', or a comma-separated allowlist
--max-connections <n>   Concurrent connections; excess gets 503
--rate-limit-per-minute <n>  Requests per client per minute, 0 disables
--auth-failure-threshold <n> Failed authentications before a 60s lockout, 0 disables
--log-requests          Write one access log line per request
--process-fields <level>  minimal | standard | full
--hide-command-line     Omit processes[].command
--hide-process-user     Omit processes[].user
--max-processes <n>     Return at most n processes, 0 for all
--disable-processes     Skip process collection entirely
--help                  Show help
--version               Show version
```

Example. `0.0.0.0` is a wildcard address and therefore requires a key.
The recommended option is to store it in `.env` beside the executable:

```bash
# For a source build, the binary is in build/, so put .env there.
cp .env.example build/.env
chmod 600 build/.env
# Edit build/.env and set BTOP_SERVICE_API_KEY to a random value of 16+ characters.

./build/btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

A release archive contains `btop_service` and `.env.example` in the same
directory. Run these commands in that directory:

```bash
cp .env.example .env
chmod 600 .env
# Edit .env, then start the service.
./btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

The release archive also includes a helper that generates a random key:

```bash
./generate-env.sh
./btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

The script writes a mode-`600` `.env` beside itself. It refuses to overwrite an
existing `.env`; use `./generate-env.sh --force` to replace it. Use
`.env.example` when configuring the key manually.

The key can also be supplied without writing a file:

```bash
export BTOP_SERVICE_API_KEY="$(openssl rand -hex 32)"
./build/btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

Loopback can run without a key. Private ranges require an explicit opt-in:

```bash
./build/btop_service --host 192.168.1.20 --allow-private-network
```

Or require a key explicitly:

```bash
BTOP_SERVICE_API_KEY="your-key-at-least-16-chars" ./build/btop_service --require-api-key
```

### API key and `.env`

Key precedence, highest first:

1. `--api-key <key>`
2. `BTOP_SERVICE_API_KEY` environment variable
3. `.env` beside the executable

The `.env` file is read only from the directory containing the `btop_service`
executable, not from the current working directory. Example:

```dotenv
# Comment
BTOP_SERVICE_API_KEY=your-key-at-least-16-chars
```

`export BTOP_SERVICE_API_KEY=...` and single or double quotes are accepted.
Duplicate `BTOP_SERVICE_API_KEY` entries cause startup to fail. Set
`chmod 600 .env`; the service warns if the file is readable by group or other
users. `.env` is ignored by Git, so never commit a real key.

## Start at boot (systemd)

### Automated installation

The repository includes `install.sh`; release archives place all files inside a
top-level directory. Extract the archive, enter that directory, and run the
installer with `sh` so it also works when the download filesystem is mounted
`noexec`:

```bash
tar -xzf btop_service-1.4.12-ubuntu24.04-amd64.tar.gz
cd btop_service-1.4.12-ubuntu24.04-amd64
sudo sh ./install.sh
```

By default it installs to `/opt/btop_service`, creates a systemd unit, and starts
the service.

The installed `/opt/btop_service/uninstall.sh` can be used for removal. Defaults:

- Listen address: `0.0.0.0:8080`
- Sampling interval: `2000` ms
- Install directory: `/opt/btop_service`
- Configuration: `/opt/btop_service/.env`
- Service: `btop_service.service`

If `.env` does not exist, the installer generates a random API key. An existing
`/opt/btop_service/.env` is preserved. The service unit runs as `root` by default
so it can read complete system metrics. Stop any manually started `btop_service`
that already occupies the same port before installing.

Common options:

```text
--host <address>      Listen address
--port <port>         Listen port
--interval <ms>       Sampling interval
--install-dir <dir>   Install directory
--cors <origins>      CORS: '*' (default), 'none', or a comma-separated allowlist
--allow-private-network Allow keyless access from private ranges
--max-connections <n> Concurrent connection limit
--rate-limit-per-minute <n> Per-client request limit, 0 disables
--auth-failure-threshold <n> Failed-auth lockout threshold, 0 disables
--log-requests        Write one access log line per request
--process-fields <level>  minimal | standard | full
--hide-command-line / --hide-process-user / --max-processes <n> / --disable-processes
                      Process field trimming
--no-key              Do not create .env; use only for loopback or explicitly allowed private hosts
--no-start            Install without starting the service
--dry-run             Print the plan without changing files
```

Example for loopback-only access without a key:

```bash
sudo sh ./install.sh --host 127.0.0.1 --no-key
```

Allow one frontend origin only:

```bash
sudo sh ./install.sh --cors https://frontend.example
```

Disable cross-origin access:

```bash
sudo sh ./install.sh --cors none
```

Show the generated key:

```bash
sudo sed -n 's/^BTOP_SERVICE_API_KEY=//p' /opt/btop_service/.env
```

After editing `.env`, restart the service:

```bash
sudo systemctl restart btop_service.service
```

If systemd is not running, the installer leaves the files installed but does not
start the service. Later run:

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now btop_service.service
```

### Manual configuration (copy and paste)

Without `install.sh`, run these commands from the extracted release directory:

```bash
# 1. Install the program, example configuration, and documentation.
sudo install -d -m 0755 /opt/btop_service
sudo install -m 0755 btop_service generate-env.sh uninstall.sh /opt/btop_service/
sudo install -m 0644 .env.example LICENSE NOTICE README.md README.en.md \
  THIRD_PARTY_NOTICES.md /opt/btop_service/

# 2. Generate a random API key (or edit .env.example manually).
sudo sh -c 'cd /opt/btop_service && ./generate-env.sh'

# 3. Create the systemd unit.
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
ProtectSystem=strict
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectControlGroups=true
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
RestrictSUIDSGID=true
LockPersonality=true
ReadWritePaths=/opt/btop_service

[Install]
WantedBy=multi-user.target
EOF

# 4. Enable and start it now.
sudo systemctl daemon-reload
sudo systemctl enable --now btop_service.service
```

Service management:

```bash
sudo systemctl status btop_service.service --no-pager
sudo journalctl -u btop_service.service -f
sudo systemctl restart btop_service.service
sudo systemctl disable --now btop_service.service
```

### Uninstall and cleanup

The installed `/opt/btop_service/uninstall.sh` (or the copy from the release
archive) stops and removes the systemd service, the program, and known installed
files. `.env` is preserved by default to avoid deleting the API key accidentally:

```bash
sudo /opt/btop_service/uninstall.sh
```

For a complete cleanup, including `.env` and the empty install directory:

```bash
sudo /opt/btop_service/uninstall.sh --purge
```

Preview the plan first:

```bash
./uninstall.sh --dry-run
```

The uninstaller removes only known files and never uses `rm -rf`; unknown files
in the install directory are preserved and reported. If a custom install or
systemd directory was used, pass the same `--install-dir` / `--service-dir`.

Manual cleanup (copy and paste):

```bash
# Stop and disable the service.
sudo systemctl disable --now btop_service.service 2>/dev/null || true
sudo rm -f /etc/systemd/system/btop_service.service
sudo rm -f /etc/systemd/system/multi-user.target.wants/btop_service.service
sudo systemctl daemon-reload 2>/dev/null || true

# Remove the program and documentation.
sudo rm -f /opt/btop_service/btop_service
sudo rm -f /opt/btop_service/generate-env.sh
sudo rm -f /opt/btop_service/.env.example
sudo rm -f /opt/btop_service/LICENSE
sudo rm -f /opt/btop_service/NOTICE
sudo rm -f /opt/btop_service/README.md
sudo rm -f /opt/btop_service/README.en.md
sudo rm -f /opt/btop_service/THIRD_PARTY_NOTICES.md

# Remove the key only when it is no longer needed.
sudo rm -f /opt/btop_service/.env

# Remove the directory only if it is empty.
sudo rmdir /opt/btop_service 2>/dev/null || true
```

## API

The current API version is `1.0.0` and the route major version is `/api/v1`.
See [API.en.md](API.en.md) for the complete JSON root object, field types,
units, `null` semantics, and error responses.

### `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

It reports `status`, sampler state, last sample age and duration, process/GPU
entry counts, and `processes_enabled`. On sampling failure it returns `503` with
`"status":"degraded"` and an `error` field.

### `GET /api/v1/metrics`

The endpoint returns compact JSON. Formatting is intentionally left to clients:

```bash
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

When API key authentication is enabled, every endpoint requires it:

```bash
curl -H "Authorization: Bearer $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .

# X-API-Key is also accepted
curl -H "X-API-Key: $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

The response includes `cpu`, `memory`, `disks`, `network`, `processes`, and
`gpus` sections. Values that a platform or device cannot provide are represented
as `null` or an empty array.

## Security

The default bind address is loopback-only. API key policy:

- `127.0.0.0/8`, `::1`, and `localhost` are keyless by default.
- RFC1918 private networks, IPv6 ULA, and link-local addresses require a key by
  default; `--allow-private-network` is the explicit keyless opt-in.
- `0.0.0.0`, `::`, public addresses, and hostnames resolving to public addresses
  require a key and refuse to start without one.
- Authentication can be enabled explicitly with `--api-key`,
  `BTOP_SERVICE_API_KEY`, or `--require-api-key`.
- Keys must contain at least 16 characters and no whitespace or control characters.
  `--api-key a,b` pre-stages multiple keys for client migration. Removing an old key still requires a service restart; `.env` is not hot-reloaded.
- Prefer a mode-`600` `.env` beside the executable, or the
  `BTOP_SERVICE_API_KEY` environment variable. `--api-key` is visible in
  process arguments.
- Send the key with `Authorization: Bearer <key>` or `X-API-Key: <key>`.
  Do not put it in URL query parameters.

Abuse protection:

| Option | Effect |
| --- | --- |
| `--max-connections` | Concurrent connection limit; excess gets `503` |
| `--rate-limit-per-minute` | Per-client sliding-window rate limit; excess gets `429` + `Retry-After` |
| `--auth-failure-threshold` | Locks a client for 60 seconds after repeated failures |
| `--log-requests` | One access log line per request; keys are never logged |

Request headers are capped at 16 KB, socket reads/writes time out after 5 seconds,
and API keys are compared in constant time.

> Rate limiting and authentication lockout are keyed by the TCP peer address. Behind
> a reverse proxy every client shares the proxy IP's bucket. Apply rate limiting at
> the proxy, or wait for trusted-proxy + `X-Forwarded-For` support. The current
> release does not trust `X-Forwarded-For`.

The service does not provide TLS. Metrics responses include process command
lines, usernames, network addresses, and other host details. Do not expose the
service directly to an untrusted network. For remote access, use a firewall,
a TLS-terminating reverse proxy, or a private overlay network.

CORS allows any Origin (`*`) by default. Without an API key, any web page can
read the responses and the service logs a warning at startup. Use `--cors none`
to disable CORS or `--cors https://frontend.example,http://localhost:3000` to
allow exact origins. Allowlist mode does not send any `Access-Control-Allow-*`
headers to unknown origins.

## Project status

This repository intentionally contains only the Linux service implementation.
The upstream btop TUI, non-Linux collectors, themes, desktop assets, and related
documentation are not part of this fork.

## License

This project is licensed under the Apache License, Version 2.0. See
[`LICENSE`](LICENSE).

Upstream attribution and modification information are in [`NOTICE`](NOTICE).
Third-party component notices are in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

The Apache-2.0 license does not grant trademark rights. See the upstream
attribution and disclaimer above before using any project names or branding.
