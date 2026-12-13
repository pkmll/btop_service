# btop_service JSON API

[简体中文](API.md) | [English](API.en.md)

Linux `btop_service` 与 Windows `btop4win_service` 共用本 JSON API 契约。当前 API
版本为 `1.0.0`，路径主版本为 `/api/v1`。响应使用 UTF-8 编码的紧凑 JSON；
格式化和筛选应由客户端完成，例如使用 `jq`。

后台线程按固定间隔刷新快照，接口返回最近一次采样。Linux 由 `--interval` 设置；
Windows 由 `--interval` 设置，未指定时读取 `btop.conf` 的 `update_ms`。

示例统一使用 `curl`；Windows PowerShell 中请使用 `curl.exe`。

## 认证

当 API Key 校验启用时，所有端点都需要以下任一请求头：

```http
Authorization: Bearer <key>
```

或

```http
X-API-Key: <key>
```

Key 的来源和启用规则见 [README](README.md)。

## 跨域

`--cors` 接受 `*`（默认）、`none`，或逗号分隔的精确来源列表。通配模式返回
`Access-Control-Allow-Origin: *`；白名单模式只回显匹配的 `Origin` 并附加
`Vary: Origin`。预检请求不需要 API Key，但仍受连接数和速率限制：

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

```powershell
curl -s http://127.0.0.1:8080/health
```

响应：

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

| 字段 | 说明 |
| --- | --- |
| `api_version` | JSON API 契约版本，当前为 `1.0.0` |
| `status` | `ok` 或 `degraded`（采样失败时降级并附带 `error`） |
| `sampler` | 采样线程状态，`running` / `stopped` |
| `last_sample_age_ms` | 距上次采样的毫秒数，尚未采样时为 `null` |
| `last_sample_duration_ms` | 上次采样耗时 |
| `processes` / `gpus` | 最近一次快照的条目数 |
| `processes_enabled` | 是否启用了进程采集 |
| `error` | 采样失败时为通用消息，详细错误只写入服务日志 |

采样失败时返回 `503`，body 中 `status` 为 `degraded` 并带通用 `error` 字段；
内部异常详情不会返回给客户端。

## 错误响应

| 状态码 | 触发条件 | 响应头 |
| --- | --- | --- |
| `401` | 缺少或错误的 API Key | `WWW-Authenticate: Bearer` |
| `404` | 未知路径 | |
| `405` | 非 GET 方法 | `Allow: GET, OPTIONS` |
| `408` | 请求在超时内没有发完 | |
| `429` | 触发限速或认证失败锁定 | `Retry-After` |
| `431` | 请求头超过 16 KB | |
| `503` | 采样失败，或并发连接超限 | 连接超限时带 `Retry-After` |

所有错误响应都是 `{"error":"..."}` 形式的 JSON。已解析请求的错误响应带适用的
CORS 头；连接数超限、限流和认证锁定在读取请求头之前拒绝，只有通配模式能带
`Access-Control-Allow-Origin: *`。

## `GET /api/v1/metrics`

```powershell
curl -s http://127.0.0.1:8080/api/v1/metrics | jq .
```

启用 API Key 时：

```powershell
curl -s -H "Authorization: Bearer $env:BTOP_SERVICE_API_KEY" `
  http://127.0.0.1:8080/api/v1/metrics | jq .
```

接口返回完整监控快照，没有分页、字段筛选或服务端格式化选项。

### 响应示例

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

### 字段说明

| 字段 | 说明 |
| --- | --- |
| `api_version` | JSON API 契约版本，当前为 `1.0.0` |
| `timestamp_ms` | 采样时间（Unix 毫秒） |
| `uptime_seconds` | 系统运行时间 |
| `cpu.cores[]` | 每个逻辑核心的使用率百分比 |
| `cpu.frequency` | 当前主频字符串，例如 `1.7 GHz` |
| `cpu.temperature_celsius` | Linux 由硬件传感器提供；Windows 需要 Libre Hardware Monitor；不可用时为 `null` |
| `cpu.power_watts` | Linux 在支持时返回；Windows 采集路径不提供，恒为 `null` |
| `memory.free_bytes` | `total_bytes - used_bytes` |
| `memory.swap_*` | Linux Swap 或 Windows 页面文件 |
| `disks[].mountpoint` | 挂载点或盘符，例如 `/` 或 `C:\\` |
| `disks[].device` | 卷标，可能为空 |
| `disks[].filesystem` | 文件系统，例如 `NTFS`；读取失败时为空 |
| `network[].*_total_bytes` | 服务启动以来的累计字节数 |
| `processes[].state` | Linux 为单字符状态；Windows 为 `null` |
| `processes[].cpu_percent` | 相对单核的占用，可能超过 100；受进程采集配置影响 |
| `gpus[].name` | Linux 厂商 API 或 Windows DXGI 返回的适配器描述 |
| `gpus[].vendor` | `NVIDIA` / `AMD` / `Intel` / `Microsoft` / `Qualcomm` / `ARM` / `Unknown` |
| `gpus[].vendor_id` / `device_id` | PCI 厂商号与设备号；Linux 当前为 `null` |
| `gpus[].utilization_percent` | Linux 厂商采集或 Windows `\GPU Engine` 计数器；不可测时为 `null` |
| `gpus[].memory_total_bytes` | 专用显存；Linux 视后端可用性返回或 `null` |
| `gpus[].shared_memory_bytes` | 可共享的系统内存；Linux 当前为 `null` |
| `gpus[].memory_used_bytes` | 已用显存；Linux 视后端可用性返回或 `null` |
| `gpus[].temperature_celsius` | 依赖 Linux 传感器或 Windows NVIDIA NVML；不可用时为 `null` |

## 字段可用性与进程裁剪

无法测量的字段返回 `null`，而不是省略；`0` 表示支持且当前值为零。数组可能为空。
Linux 的进程命令和用户名由 `/proc` 权限决定；Windows 的 `command` 和 `user`
受 WMI、进程令牌和运行账号权限影响。

进程字段可以用 `--process-fields minimal|standard|full`、`--hide-command-line`、
`--hide-process-user`、`--max-processes`、`--disable-processes` 裁剪，两端选项一致。
`minimal` 只返回 `pid` / `name` / `cpu_percent` / `memory_bytes`；`standard` 增加父进程、
状态和线程等字段；`nice` 仅在 `full` 中返回。

## 平台差异

两端共享字段名、对象结构和错误语义，平台能力不同导致取值不同：

| 项目 | Linux `btop_service` | Windows `btop4win_service` |
| --- | --- | --- |
| `processes[].state` | 单字符 Linux 进程状态，例如 `R` / `S` | 恒为 `null` |
| `cpu.power_watts` | 支持 RAPL 等采样路径时返回值 | 恒为 `null` |
| `cpu.load_average` | Linux 1/5/15 分钟平均负载 | 平滑后的 Processor Queue Length，仅作兼容字段 |
| `gpus[]` 数据源 | NVML / ROCm SMI / i915 等厂商后端 | DXGI 适配器 + PDH GPU Engine/Adapter Memory |
| `gpus[].vendor_id` / `device_id` | 当前为 `null` | PCI 厂商号与设备号 |
| `gpus[].shared_memory_bytes` | 当前为 `null` | 适配器可共享的系统内存 |
| `gpus[].temperature_celsius` | 由平台传感器提供 | 仅 NVIDIA 且 `nvml.dll` 可用时有值 |
| `processes[].command` / `user` | 由 `/proc` 权限决定 | 受 Windows WMI / 进程令牌权限影响 |

进程字段可用 `--process-fields`、`--hide-command-line`、`--hide-process-user`、
`--max-processes`、`--disable-processes` 裁剪；两端选项一致。
