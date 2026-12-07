# btop_service JSON API

[简体中文](API.md) | [English](API.en.md)

`btop_service` exposes a read-only JSON API. Responses are UTF-8 compact JSON;
formatting and filtering belong on the client, for example with `jq`.

A background thread updates the cached sample. The endpoint returns the most
recent sample. Use `--interval` to configure the sampling period.

## Authentication

When API key authentication is enabled, every endpoint requires one of these
headers:

```http
Authorization: Bearer <key>
```

or:

```http
X-API-Key: <key>
```

See the project README for key sources and the automatic authentication policy.

## CORS

CORS is controlled by `--cors`:

- `--cors '*'`: the default; allows any Origin. Responses contain
  `Access-Control-Allow-Origin: *` and do not send `Vary: Origin`.
- `--cors none`: sends no CORS headers.
- `--cors https://frontend.example`: allows exactly one Origin. A match echoes
  that Origin and sends `Vary: Origin`; unknown or missing Origins receive no
  `Access-Control-Allow-*` headers and are blocked by the browser.

Allowed origins receive these response headers:

```http
Access-Control-Allow-Origin: *
Access-Control-Allow-Methods: GET, OPTIONS
Access-Control-Allow-Headers: Authorization, X-API-Key, Content-Type
Access-Control-Max-Age: 86400
```

In allowlist mode the first line is replaced with the actual allowed Origin and
the response also contains:

```http
Vary: Origin
```

Browsers send an OPTIONS preflight for requests carrying `Authorization` or
`X-API-Key`. Preflight is handled before authentication, does not require an API
key, and returns `204 No Content` with an empty body. The actual GET request is
still validated according to the listen-address and API key policy. Responses to
parsed requests, including 401, 404, 405, 500, and 503, carry the applicable CORS
headers.

CORS does not use cookies and `Access-Control-Allow-Credentials` is not set.
With the default wildcard, a loopback/LAN service without an API key can be read
by any web page. In production, enable an API key, use `--cors none`, or use
`--cors <origin>` to restrict origins.

## `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

Response:

```json
{"status":"ok"}
```

This endpoint only indicates that the service process can respond. It does not
contain monitoring data.

## `GET /api/v1/metrics`

```bash
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

With API key authentication:

```bash
curl -H "Authorization: Bearer $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

The endpoint returns a complete monitoring snapshot. There is no pagination,
field filtering, or server-side formatting option.

### Example response

```json
{
  "timestamp_ms": 1796549096886,
  "uptime_seconds": 3546.870,
  "cpu": {
    "name": "12th Gen i5-1240P",
    "usage_percent": 0,
    "cores": [3, 0, 1, 0],
    "load_average": [0.087, 0.275, 0.270],
    "frequency": "2.1 GHz",
    "temperature_celsius": null,
    "power_watts": null
  },
  "memory": {
    "total_bytes": 31262838784,
    "used_bytes": 1842987008,
    "available_bytes": 29419851776,
    "cached_bytes": 421875712,
    "free_bytes": 29300551680,
    "usage_percent": 6,
    "swap_total_bytes": 0,
    "swap_used_bytes": 0,
    "swap_free_bytes": 0
  },
  "disks": [
    {
      "mountpoint": "/",
      "device": "/dev/nvme0n1p2",
      "filesystem": "ext4",
      "total_bytes": 512110190592,
      "used_bytes": 109951162777,
      "free_bytes": 402159027815,
      "usage_percent": 21
    }
  ],
  "network": [
    {
      "interface": "eth0",
      "ipv4": "192.168.1.20",
      "ipv6": "fe80::1234:5678:9abc:def0",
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
      "name": "btop_service",
      "command": "/opt/btop_service/btop_service --host 0.0.0.0 --port 8080",
      "user": "root",
      "state": "S",
      "cpu_percent": 0.100,
      "cpu_cumulative_percent": 0.014,
      "memory_bytes": 5976064,
      "threads": 2,
      "nice": 0
    }
  ],
  "gpus": [
    {
      "index": 0,
      "name": "Intel Graphics",
      "utilization_percent": 5,
      "memory_total_bytes": 8589934592,
      "memory_used_bytes": 536870912,
      "memory_utilization_percent": 6,
      "temperature_celsius": 42,
      "power_watts": 3.250,
      "clock_mhz": 1200,
      "memory_clock_mhz": 3200
    }
  ]
}
```

## Root object

| Field | Type | Description |
|---|---|---|
| `timestamp_ms` | integer | Unix timestamp of this sample in milliseconds. |
| `uptime_seconds` | number | System uptime in seconds. |
| `cpu` | object | CPU totals and per-core data. |
| `memory` | object | Physical memory and swap data. |
| `disks` | array | Mounted disks; empty when unavailable. |
| `network` | array | Network interfaces. |
| `processes` | array | Process list. |
| `gpus` | array | GPUs; empty when unavailable or GPU support is disabled. |

## `cpu`

| Field | Type | Description |
|---|---|---|
| `name` | string | CPU model name. |
| `usage_percent` | integer | Current aggregate CPU usage, 0–100. |
| `cores` | integer[] | Current usage for each logical core, in system core order. |
| `load_average` | number[] | 1, 5, and 15 minute load averages. |
| `frequency` | string | Display string for the current/nominal frequency, for example `2.1 GHz`. |
| `temperature_celsius` | number or null | CPU temperature; `null` when no sensor is available. |
| `power_watts` | number or null | CPU power; `null` when unsupported or unreadable. |

## `memory`

All memory values are in bytes.

| Field | Type | Description |
|---|---|---|
| `total_bytes` | integer | Total physical memory. |
| `used_bytes` | integer | Used memory. |
| `available_bytes` | integer | Available memory. |
| `cached_bytes` | integer | Cached memory. |
| `free_bytes` | integer | Free memory. |
| `usage_percent` | integer | Memory usage percentage, 0–100. |
| `swap_total_bytes` | integer | Total swap size. |
| `swap_used_bytes` | integer | Used swap. |
| `swap_free_bytes` | integer | Free swap. |

## `disks[]`

| Field | Type | Description |
|---|---|---|
| `mountpoint` | string | Mount point. |
| `device` | string | Device path. |
| `filesystem` | string | Filesystem type. |
| `total_bytes` | integer | Total filesystem capacity in bytes. |
| `used_bytes` | integer | Used capacity in bytes. |
| `free_bytes` | integer | Free capacity in bytes. |
| `usage_percent` | integer | Used percentage. |

## `network[]`

| Field | Type | Description |
|---|---|---|
| `interface` | string | Interface name. |
| `ipv4` | string | IPv4 address reported for the interface; empty when unavailable. |
| `ipv6` | string | IPv6 address reported for the interface; empty when unavailable. |
| `connected` | boolean | Whether the interface is connected/available. |
| `download_bytes_per_second` | integer | Current receive rate in bytes/second. |
| `upload_bytes_per_second` | integer | Current transmit rate in bytes/second. |
| `download_total_bytes` | integer | Total received bytes. |
| `upload_total_bytes` | integer | Total transmitted bytes. |

## `processes[]`

| Field | Type | Description |
|---|---|---|
| `pid` | integer | Process ID. |
| `parent_pid` | integer | Parent process ID. |
| `name` | string | Process name. |
| `command` | string | Command line; may be empty when unavailable. |
| `user` | string | User running the process. |
| `state` | string | One-character Linux process state, for example `R`, `S`, `D`, or `Z`. |
| `cpu_percent` | number | CPU usage for the current sample. |
| `cpu_cumulative_percent` | number | Cumulative CPU usage over the process lifetime. |
| `memory_bytes` | integer | Process memory usage in bytes. |
| `threads` | integer | Thread count. |
| `nice` | integer | Nice value. |

## `gpus[]`

| Field | Type | Description |
|---|---|---|
| `index` | integer | Zero-based array index. |
| `name` | string | GPU name. |
| `utilization_percent` | integer or null | GPU utilization; `null` when unsupported. |
| `memory_total_bytes` | integer or null | Total GPU memory; `null` when unsupported. |
| `memory_used_bytes` | integer or null | Used GPU memory; `null` when unsupported. |
| `memory_utilization_percent` | integer or null | Memory utilization percentage; `null` when unsupported. |
| `temperature_celsius` | integer or null | GPU temperature; `null` when unsupported. |
| `power_watts` | number or null | GPU power in watts; `null` when unsupported. |
| `clock_mhz` | integer or null | GPU core clock in MHz; `null` when unsupported. |
| `memory_clock_mhz` | integer or null | GPU memory clock in MHz; `null` when unsupported. |

## Error responses

Errors are JSON objects with an `error` string:

```json
{"error":"unauthorized"}
```

Common status codes:

| Status | Description |
|---|---|
| `400` | Malformed HTTP request. |
| `401` | Missing or incorrect API key. Includes `WWW-Authenticate: Bearer`. |
| `404` | Unknown path. |
| `405` | Method is not `GET`; includes `Allow: GET`. |
| `431` | Request headers are too large. |
| `500` | Internal service error. |
| `503` | Metrics collection is temporarily unavailable. |

## Data semantics

- All byte values are bytes, not KiB or MiB.
- `null` means the platform or device does not support the metric; `0` means supported with a current value of zero.
- `disks`, `network`, `processes`, and `gpus` may be empty arrays.
- Process command lines, usernames, and network addresses are sensitive host information. Restrict access as described in the README.
- The response is compact JSON. Client tools such as `jq` should be used for formatting.