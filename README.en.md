# btop_service

[简体中文](README.md) | English

`btop_service` is an independent, Linux-only fork of [btop](https://github.com/aristocratos/btop).
It replaces the interactive terminal interface with a read-only HTTP JSON
monitoring service.

> `btop_service` is not affiliated with or endorsed by the btop project or its
> maintainers. The btop name is used only to describe the origin of this work.

## Features

- Read-only HTTP JSON API
- Optional API key authentication, enforced for wildcard or public listen addresses
- CPU usage, per-core usage, load average, frequency, temperature, and power
- Memory, swap, and mounted disk usage
- Per-interface network addresses, throughput, and totals
- Process list with PID, user, command, CPU, memory, threads, and state
- Optional NVIDIA, AMD, and Intel GPU collection
- Background sampling with cached responses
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

## Run

```bash
./build/btop_service
```

Defaults:

- Address: `127.0.0.1`
- Port: `8080`
- Sampling interval: `2000` ms
- API key: optional for loopback/private addresses; required for `0.0.0.0`, `::`, and public addresses

Options:

```text
--host <address>     Listen address
--port <port>        Listen port, 1-65535
--interval <ms>      Sampling interval, >= 100
--api-key <key>      Require this API key, at least 16 characters
--require-api-key    Require an API key even on loopback/private hosts
--help               Show help
--version            Show version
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

Loopback and private addresses can run without a key, or enable one explicitly:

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

## API

### `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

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

- `127.0.0.0/8`, `::1`, RFC1918 private networks, IPv6 ULA, and link-local
  addresses do not require a key by default.
- `0.0.0.0`, `::`, public addresses, and hostnames resolving to public addresses
  require a key and refuse to start without one.
- On addresses that are exempt by default, authentication can be enabled with
  `--api-key`, `BTOP_SERVICE_API_KEY`, or `--require-api-key`.
- Keys must contain at least 16 characters and no whitespace or control characters.
- Prefer a mode-`600` `.env` beside the executable, or the
  `BTOP_SERVICE_API_KEY` environment variable. `--api-key` is visible in
  process arguments.
- Send the key with `Authorization: Bearer <key>` or `X-API-Key: <key>`.
  Do not put it in URL query parameters.

The service does not provide TLS. Metrics responses include process command
lines, usernames, network addresses, and other host details. Do not expose the
service directly to an untrusted network. For remote access, use a firewall,
a TLS-terminating reverse proxy, or a private overlay network.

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