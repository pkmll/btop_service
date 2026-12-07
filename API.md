# btop_service JSON API

[简体中文](API.md) | [English](API.en.md)

`btop_service` 提供只读 JSON API。响应使用 UTF-8 编码的紧凑 JSON；格式化和
筛选应由客户端完成，例如使用 `jq`。

默认采样结果由后台线程更新，接口返回最近一次采样。采样周期由
`--interval` 设置。

## 认证

当 API Key 验证启用时，所有端点都需要以下任一请求头：

```http
Authorization: Bearer <key>
```

或：

```http
X-API-Key: <key>
```

Key 的来源和启用规则见项目 README。

## CORS

CORS 由 `--cors` 控制：

- `--cors '*'`：默认值，允许任意 Origin；响应包含
  `Access-Control-Allow-Origin: *`，不发送 `Vary: Origin`。
- `--cors none`：不发送任何 CORS 头。
- `--cors https://frontend.example`：只允许这一个精确 Origin。匹配时回显该
  Origin 并发送 `Vary: Origin`；陌生或缺失 Origin 时不发送任何
  `Access-Control-Allow-*` 头，由浏览器自行拦截。

允许的来源会收到以下响应头：

```http
Access-Control-Allow-Origin: *
Access-Control-Allow-Methods: GET, OPTIONS
Access-Control-Allow-Headers: Authorization, X-API-Key, Content-Type
Access-Control-Max-Age: 86400
```

白名单模式下，第一行会替换为实际允许的 Origin，并额外包含：

```http
Vary: Origin
```

浏览器会对带 `Authorization` 或 `X-API-Key` 的请求发送 OPTIONS 预检。预检
在鉴权之前处理，不需要 API Key，返回 `204 No Content` 且无响应体。真正的
GET 请求仍然按照监听地址和 API Key 策略进行验证；401、404、405、500、503
等已解析请求的响应同样携带适用的 CORS 头。

CORS 不使用 Cookie，也没有设置 `Access-Control-Allow-Credentials`。默认
允许任意 Origin 时，免 Key 的本机/LAN 服务可被任意网页读取；生产环境应
启用 API Key，使用 `--cors none`，或用 `--cors <origin>` 限制来源。

## `GET /health`

```bash
curl -s http://127.0.0.1:8080/health
```

响应：

```json
{"status":"ok"}
```

该接口只表示服务进程可以响应，不包含监控数据。

## `GET /api/v1/metrics`

```bash
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

启用 API Key 时：

```bash
curl -H "Authorization: Bearer $BTOP_SERVICE_API_KEY" \
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

接口返回完整监控快照，没有分页、字段筛选或服务端格式化选项。

### 响应示例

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

## 根对象

| 字段 | 类型 | 说明 |
|---|---|---|
| `timestamp_ms` | integer | 本次采样时间的 Unix 时间戳，单位毫秒。 |
| `uptime_seconds` | number | 系统运行时间，单位秒。 |
| `cpu` | object | CPU 汇总数据和每核心数据。 |
| `memory` | object | 物理内存和 Swap 数据。 |
| `disks` | array | 已挂载磁盘列表；没有可用数据时为空数组。 |
| `network` | array | 网络接口列表。 |
| `processes` | array | 进程列表。 |
| `gpus` | array | GPU 列表；没有 GPU 或构建时关闭 GPU 支持时为空数组。 |

## `cpu`

| 字段 | 类型 | 说明 |
|---|---|---|
| `name` | string | CPU 型号名称。 |
| `usage_percent` | integer | 全部 CPU 的当前使用率，0–100。 |
| `cores` | integer[] | 每个逻辑核心的当前使用率，顺序与系统核心编号一致。 |
| `load_average` | number[] | 1、5、15 分钟平均负载。 |
| `frequency` | string | 当前/标称频率的展示字符串，例如 `2.1 GHz`。 |
| `temperature_celsius` | number 或 null | CPU 温度；传感器不可用时为 `null`。 |
| `power_watts` | number 或 null | CPU 功耗；不支持或不可读时为 `null`。 |

## `memory`

所有内存值单位均为字节。

| 字段 | 类型 | 说明 |
|---|---|---|
| `total_bytes` | integer | 物理内存总量。 |
| `used_bytes` | integer | 已使用内存。 |
| `available_bytes` | integer | 可用内存。 |
| `cached_bytes` | integer | 缓存占用。 |
| `free_bytes` | integer | 未使用内存。 |
| `usage_percent` | integer | 内存使用率，0–100。 |
| `swap_total_bytes` | integer | Swap 总量。 |
| `swap_used_bytes` | integer | Swap 已使用量。 |
| `swap_free_bytes` | integer | Swap 剩余量。 |

## `disks[]`

| 字段 | 类型 | 说明 |
|---|---|---|
| `mountpoint` | string | 挂载点。 |
| `device` | string | 设备路径。 |
| `filesystem` | string | 文件系统类型。 |
| `total_bytes` | integer | 文件系统总容量，单位字节。 |
| `used_bytes` | integer | 已使用容量，单位字节。 |
| `free_bytes` | integer | 可用容量，单位字节。 |
| `usage_percent` | integer | 已使用百分比。 |

## `network[]`

| 字段 | 类型 | 说明 |
|---|---|---|
| `interface` | string | 网络接口名。 |
| `ipv4` | string | 接口报告的 IPv4 地址；不可用时为空字符串。 |
| `ipv6` | string | 接口报告的 IPv6 地址；不可用时为空字符串。 |
| `connected` | boolean | 接口是否处于连接/可用状态。 |
| `download_bytes_per_second` | integer | 当前下载速率，单位字节/秒。 |
| `upload_bytes_per_second` | integer | 当前上传速率，单位字节/秒。 |
| `download_total_bytes` | integer | 累计接收字节数。 |
| `upload_total_bytes` | integer | 累计发送字节数。 |

## `processes[]`

| 字段 | 类型 | 说明 |
|---|---|---|
| `pid` | integer | 进程 ID。 |
| `parent_pid` | integer | 父进程 ID。 |
| `name` | string | 进程名。 |
| `command` | string | 命令行；不可用时可能为空。 |
| `user` | string | 运行进程的用户。 |
| `state` | string | 单字符 Linux 进程状态，例如 `R`、`S`、`D`、`Z`。 |
| `cpu_percent` | number | 当前采样周期的 CPU 使用率。 |
| `cpu_cumulative_percent` | number | 进程生命周期内的累计 CPU 使用率。 |
| `memory_bytes` | integer | 进程内存占用，单位字节。 |
| `threads` | integer | 线程数。 |
| `nice` | integer | nice 值。 |

## `gpus[]`

| 字段 | 类型 | 说明 |
|---|---|---|
| `index` | integer | GPU 在数组中的从 0 开始的索引。 |
| `name` | string | GPU 名称。 |
| `utilization_percent` | integer 或 null | GPU 使用率；不支持时为 `null`。 |
| `memory_total_bytes` | integer 或 null | GPU 显存总量；不支持时为 `null`。 |
| `memory_used_bytes` | integer 或 null | GPU 已用显存；不支持时为 `null`。 |
| `memory_utilization_percent` | integer 或 null | 显存带宽/占用百分比；不支持时为 `null`。 |
| `temperature_celsius` | integer 或 null | GPU 温度；不支持时为 `null`。 |
| `power_watts` | number 或 null | GPU 功耗，单位瓦特；不支持时为 `null`。 |
| `clock_mhz` | integer 或 null | GPU 核心时钟，单位 MHz；不支持时为 `null`。 |
| `memory_clock_mhz` | integer 或 null | GPU 显存时钟，单位 MHz；不支持时为 `null`。 |

## 错误响应

错误响应同样是 JSON 对象，包含一个 `error` 字符串：

```json
{"error":"unauthorized"}
```

常见状态码：

| 状态码 | 说明 |
|---|---|
| `400` | HTTP 请求格式错误。 |
| `401` | 缺少或错误的 API Key。响应带 `WWW-Authenticate: Bearer`。 |
| `404` | 未知路径。 |
| `405` | 请求方法不是 `GET`；响应带 `Allow: GET`。 |
| `431` | 请求头过大。 |
| `500` | 服务内部错误。 |
| `503` | 指标采集暂时失败。 |

## 数据语义

- 所有字节值都以字节为单位，不是 KiB 或 MiB。
- `null` 表示平台或设备不支持该指标；`0` 表示支持且当前值为零。
- `disks`、`network`、`processes`、`gpus` 可能是空数组。
- 进程命令、用户名和网络地址属于主机敏感信息，请按 README 的部署安全建议限制访问。
- 响应是紧凑 JSON，不要在服务端依赖缩进；使用 `jq` 等客户端工具格式化。