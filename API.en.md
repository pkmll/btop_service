# btop_service JSON API

[简体中文](API.md) | [English](API.en.md)

Linux `btop_service` and Windows `btop4win_service` share this JSON API contract.
The current API version is `1.0.0` and the route major version is `/api/v1`.
Responses are compact UTF-8 JSON; formatting and filtering are left to the client,
for example with `jq`.

A background thread refreshes the snapshot and the endpoint returns the most recent
sample. Linux uses `--interval`. Windows uses `--interval` and falls back to
`update_ms` in `btop.conf` when the flag is omitted.

Examples use `curl`; on Windows PowerShell use `curl.exe`.

## Authentication

When API key validation is enabled every endpoint requires one of:

```http
Authorization: Bearer <key>
```

or

```http
X-API-Key: <key>
```

Key sources and activation rules are described in [README.en.md](README.en.md).

## CORS

`--cors` accepts `*` (default), `none`, or a comma-separated list of exact origins.
Wildcard mode returns `Access-Control-Allow-Origin: *`. Allowlist mode echoes only
a matching `Origin` and adds `Vary: Origin`. Preflight requests do not need an API
key, but they are still subject to connection and rate limits:

```http
OPTIONS /api/v1/metrics HTTP/1.1
Origin: https://dash.example
Access-Control-Request-Method: GET
Access-Control-Request-Headers: x-api-key
```

```http
HTTP/1.1 204 No Content
Access-Control-Allow-Origin: *
Access-Control-Allow-Methods: GET, OPTIONS
Access-Control-Allow-Headers: Authorization, X-API-Key, Content-Type
Access-Control-Max-Age: 600
```

## `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

```json
{
  "api_version": "1.0.0",
  "status": "ok",
  "sampler": "running",
  "last_sample_age_ms": 431,
  "last_sample_duration_ms": 15,
  "processes": 312,
  "gpus": 1,
  "processes_enabled": true
}
```

| Field | Description |
| --- | --- |
| `api_version` | JSON API contract version, currently `1.0.0` |
| `status` | `ok`, or `degraded` when sampling fails |
| `sampler` | `running` or `stopped` |
| `last_sample_age_ms` | Milliseconds since the last sample; `null` before the first one |
| `last_sample_duration_ms` | Duration of the last collection cycle |
| `processes` / `gpus` | Entry counts from the latest snapshot |
| `processes_enabled` | Whether process collection is enabled |
| `error` | Generic message when `status` is `degraded`; details are logged only |

A failed sampler returns HTTP `503` with `"status":"degraded"` and a generic `error`
field. Internal exception details are not returned to clients.

## Error responses

| Status | Condition | Headers |
| --- | --- | --- |
| `400` | Malformed HTTP request | |
| `401` | Missing or invalid API key | `WWW-Authenticate: Bearer` |
| `404` | Unknown path | |
| `405` | Method is not `GET` | `Allow: GET, OPTIONS` |
| `408` | Request headers did not arrive before the timeout | |
| `429` | Rate limit or authentication lockout | `Retry-After` |
| `431` | Request headers exceed 16 KB | |
| `500` | Internal request handler error | |
| `503` | Sampling failure, or concurrent connection limit | `Retry-After` for the connection limit |

Every error body is a JSON object with an `error` string. Parsed requests receive
the applicable CORS headers. Connection-limit, rate-limit and authentication-lockout
rejections happen before the request headers are read, so they can carry
`Access-Control-Allow-Origin: *` only in wildcard mode.

## `GET /api/v1/metrics`

```bash
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

With an API key:

```bash
curl -s -H "Authorization: Bearer $env:BTOP_SERVICE_API_KEY" `
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

The endpoint returns one complete snapshot, with no pagination, field selection or
server side formatting.

### Response example

```json
{
  "api_version": "1.0.0",
  "timestamp_ms": 1796605924185,
  "uptime_seconds": 7198.359,
  "cpu": {
    "name": "12th Gen i5-1240P",
    "usage_percent": 42,
    "cores": [31, 12, 0, 55],
    "load_average": [0.087, 0.275, 0.270],
    "frequency": "1.7 GHz",
    "temperature_celsius": null,
    "power_watts": null
  },
  "memory": {
    "total_bytes": 68204359680,
    "used_bytes": 19779264307,
    "available_bytes": 48000409600,
    "cached_bytes": 16752041984,
    "free_bytes": 48425095373,
    "usage_percent": 29,
    "swap_total_bytes": 57235095552,
    "swap_used_bytes": 4294967296,
    "swap_free_bytes": 52940128256
  },
  "disks": [
    {
      "mountpoint": "C:\\",
      "device": "",
      "filesystem": "NTFS",
      "total_bytes": 511000000000,
      "used_bytes": 388000000000,
      "free_bytes": 123000000000,
      "usage_percent": 76
    }
  ],
  "network": [
    {
      "interface": "Ethernet",
      "ipv4": "10.222.222.1",
      "ipv6": "fe80::77b6:ba5a:fa72:a531",
      "connected": true,
      "download_bytes_per_second": 1024,
      "upload_bytes_per_second": 512,
      "download_total_bytes": 104857600,
      "upload_total_bytes": 52428800
    }
  ],
  "processes": [
    {
      "pid": 20360,
      "parent_pid": 1,
      "name": "explorer",
      "command": "C:\\Windows\\explorer.exe",
      "user": "someone",
      "state": null,
      "cpu_percent": 0.100,
      "cpu_cumulative_percent": 0.014,
      "memory_bytes": 5976064,
      "threads": 42
    }
  ],
  "gpus": [
    {
      "index": 0,
      "name": "Intel(R) Iris(R) Xe Graphics",
      "vendor": "Intel",
      "vendor_id": 32902,
      "device_id": 18086,
      "utilization_percent": 7.394,
      "memory_total_bytes": 134217728,
      "shared_memory_bytes": 34102179840,
      "memory_used_bytes": 0,
      "memory_utilization_percent": 0.0,
      "temperature_celsius": null,
      "power_watts": null,
      "clock_mhz": null,
      "memory_clock_mhz": null
    }
  ]
}
```

### Fields

| Field | Description |
| --- | --- |
| `api_version` | JSON API contract version, currently `1.0.0` |
| `timestamp_ms` | Sample time in Unix milliseconds |
| `uptime_seconds` | System uptime |
| `cpu.cores[]` | Utilisation percentage per logical core |
| `cpu.frequency` | Current clock as a string, for example `1.7 GHz` |
| `cpu.temperature_celsius` | Linux hardware sensors or Windows Libre Hardware Monitor; `null` when unavailable |
| `cpu.power_watts` | Available on supported Linux paths; always `null` on Windows |
| `memory.free_bytes` | `total_bytes - used_bytes` |
| `memory.swap_*` | Linux swap or Windows page file |
| `disks[].mountpoint` | Mount point or drive letter, for example `/` or `C:\\` |
| `disks[].device` | Volume label, may be empty |
| `disks[].filesystem` | File system, for example `NTFS`; empty when unreadable |
| `network[].*_total_bytes` | Bytes accumulated since the service started |
| `processes[].state` | Single-character Linux state; `null` on Windows |
| `processes[].cpu_percent` | Share of a single core, can exceed 100; affected by process collection settings |
| `gpus[].name` | Adapter description from the Linux vendor API or Windows DXGI |
| `gpus[].vendor` | `NVIDIA` / `AMD` / `Intel` / `Microsoft` / `Qualcomm` / `ARM` / `Unknown` |
| `gpus[].vendor_id` / `device_id` | PCI vendor and device ids; currently `null` on Linux |
| `gpus[].utilization_percent` | Linux vendor sample or Windows `\GPU Engine` counters; `null` when unmeasurable |
| `gpus[].memory_total_bytes` | Dedicated video memory; `null` when the Linux backend cannot report it |
| `gpus[].shared_memory_bytes` | Shared system memory available to the adapter; currently `null` on Linux |
| `gpus[].memory_used_bytes` | Used video memory; `null` when the Linux backend cannot report it |
| `gpus[].temperature_celsius` | Linux sensors, or Windows NVIDIA NVML; `null` when unavailable |

## Platform differences

The field names, object structure and error semantics are shared. Platform
capabilities change the values:

| Item | Linux `btop_service` | Windows `btop4win_service` |
| --- | --- | --- |
| `processes[].state` | Single-character Linux state such as `R` / `S` | Always `null` |
| `cpu.power_watts` | Returned when RAPL or another sampler is available | Always `null` |
| `cpu.load_average` | Linux 1/5/15-minute load average | Smoothed Processor Queue Length kept for compatibility |
| `gpus[]` source | NVML / ROCm SMI / i915 and other vendor backends | DXGI adapters plus PDH GPU Engine/Adapter Memory |
| `gpus[].vendor_id` / `device_id` | Currently `null` | PCI vendor and device ids |
| `gpus[].shared_memory_bytes` | Currently `null` | Shared system memory reported by the adapter |
| `gpus[].temperature_celsius` | Platform sensors | NVIDIA NVML only when `nvml.dll` is available |
| `processes[].command` / `user` | Governed by `/proc` permissions | Governed by WMI and process-token permissions |

## Field availability and process trimming

Unavailable values are `null` rather than omitted; `0` means supported and currently
zero. Arrays may be empty. Linux process command and user data depend on `/proc`
permissions. Windows `command` and `user` depend on WMI, process tokens and the
service account.

Process fields can be trimmed with `--process-fields minimal|standard|full`,
`--hide-command-line`, `--hide-process-user`, `--max-processes`, and
`--disable-processes`; the options are identical on both platforms.
`minimal` returns only `pid` / `name` / `cpu_percent` / `memory_bytes`;
`standard` adds parent, state and thread fields; `nice` is returned only by `full`.
