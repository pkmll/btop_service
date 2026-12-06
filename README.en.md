# btop_service

[简体中文](README.md) | English

`btop_service` is an independent, Linux-only fork of [btop](https://github.com/aristocratos/btop).
It replaces the interactive terminal interface with a read-only HTTP JSON
monitoring service.

> `btop_service` is not affiliated with or endorsed by the btop project or its
> maintainers. The btop name is used only to describe the origin of this work.

## Features

- Read-only HTTP JSON API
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

Options:

```text
--host <address>     Listen address
--port <port>        Listen port, 1-65535
--interval <ms>      Sampling interval, >= 100
--help               Show help
--version            Show version
```

Example:

```bash
./build/btop_service --host 0.0.0.0 --port 8080 --interval 2000
```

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

The response includes `cpu`, `memory`, `disks`, `network`, `processes`, and
`gpus` sections. Values that a platform or device cannot provide are represented
as `null` or an empty array.

## Security

The default bind address is loopback-only. The service has no authentication or
TLS support, and the metrics response includes process command lines, usernames,
network addresses, and other host details.

Do not expose it directly to an untrusted network. If remote access is required,
place it behind a firewall, authenticated reverse proxy, or private overlay
network.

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