# JSON 协议配置格式（V1.0）

完整 BX-5 配置参见 `configs/bx5_6k/protocol.json`。

## 顶层结构

```json
{
  "protocol": { "id": "demo", "name": "Demo", "version": "1.0" },
  "framing": { "sync": { "byte": "0xAA", "repeat": 2 }, "terminator": "0x55" },
  "header_fields": [],
  "message_prefix": [],
  "checksum": { "mode_field": "check_mode", "bytes": 2, "modes": {} },
  "commands": [],
  "options": { "allow_unknown_command": true }
}
```

## framing

- `sync`: `{ "byte": "0xA5", "repeat": 8, "allow_short": true }` 表示重复同步字节；`allow_short` 为 true 时流解码允许只收到一个或多个同步字节（BX-5 的接收规则如此）。也可以使用显式字节数组，此时按完整序列匹配。
- `terminator`: 帧结束字节。
- `max_frame_size`: 最大反转义 PHY body 长度。
- `escape.enabled`: 是否启用转义。
- `escape.rules`: 每条规则由 `source` 和 `replacement` 组成。

## FieldDefinition

```json
{
  "name": "payload_len",
  "type": "u16",
  "endian": "little",
  "default": 0,
  "min": 0,
  "max": 4096
}
```

### 动态长度与数组

```json
[
  { "name": "count", "type": "u8" },
  { "name": "items", "type": "array", "element_type": "u16", "count_from": "count", "endian": "little" },
  { "name": "payload_len", "type": "u16" },
  { "name": "payload", "type": "bytes", "length_from": "payload_len" }
]
```

### 条件字段

```json
[
  { "name": "flags", "type": "u8", "default": 0 },
  { "name": "extended", "type": "bytes", "length": 8,
    "when": { "field": "flags", "bit_set": 0 } }
]
```

`bit_set` 的值是位掩码，不是 bit index。例如 `bit_set: 1` 表示检查 bit0。

### Enum

```json
{
  "name": "mode",
  "type": "enum",
  "base": "u8",
  "values": { "normal": 0, "extended": 1 }
}
```

编码时可传 `"normal"` 或数值 `0`。解码时若数值命中枚举表则返回枚举名称，否则返回原始数值。

### Bitfield

```json
{
  "name": "flags",
  "type": "bitfield",
  "length": 1,
  "bits": { "enabled": 0, "alarm": 2 }
}
```

编码值示例：`{"enabled":true,"alarm":false}`。

### Struct

```json
{
  "name": "timestamp",
  "type": "struct",
  "fields": [
    { "name": "year", "type": "u16", "endian": "little" },
    { "name": "month", "type": "u8" }
  ]
}
```

### Checksum

```json
{
  "mode_field": "check_mode",
  "bytes": 2,
  "modes": {
    "0": {
      "algorithm": "crc16_modbus",
      "init": "0x0000",
      "polynomial": "0xA001",
      "xor_out": "0x0000",
      "reflected": true,
      "byte_order": "little"
    },
    "1": "sum16",
    "2": "none"
  }
}
```

支持 `crc16_modbus`、`crc32`、`sum16`、`xor8`、`none`。CRC 模式可以指定 `init`、`polynomial`/`poly`、`xor_out`、`reflected`、`byte_order`。校验字段字节数由 `bytes` 统一指定；使用 XOR8 时应设为 1，CRC32 时通常设为 4。

## message_prefix

消息前缀字段定义命令组、命令号和状态字段：

```json
[
  { "name": "group", "type": "u8", "role": "group" },
  { "name": "command", "type": "u8", "role": "command" },
  { "name": "status", "type": "u8", "role": "status", "request_default": 1, "response_default": 0 },
  { "name": "reserved", "type": "bytes", "length": 2, "default": "0000" }
]
```

`role` 可选值：`group`、`command`、`status`。未指定 role 的字段按普通前缀字段处理。

## commands

```json
{
  "name": "set_value",
  "group": "0x10",
  "command": "0x02",
  "direction": "request",
  "fields": [ { "name": "value", "type": "u16" } ],
  "responses": ["ack", "nack"]
}
```

同一个 group/command 可以配置多个方向候选，例如请求与响应命令号相同。解码时会尝试候选 Schema，并选择能够完整消费数据域的唯一候选；若多个候选均匹配则返回歧义错误。


---

# TOML 协议配置格式

项目同时支持 TOML。TOML 与 JSON 使用完全相同的字段名称和语义，最终均转换为 `protoengine::ProtocolDefinition`，并执行同一套 `ProtocolValidator` 校验。

完整示例：

- `configs/bx5_6k/protocol.toml`
- `configs/custom_rs485_demo/protocol.toml`

## 基本结构

```toml
[protocol]
id = "demo"
name = "Demo Protocol"
version = "1.0"

[framing]
sync = [0x7E]
terminator = 0x7F
max_frame_size = 4096

[framing.escape]
enabled = true

[[framing.escape.rules]]
source = 0x7E
replacement = [0x7D, 0x5E]

[[header_fields]]
name = "check_mode"
type = "u8"
default = 0

[[header_fields]]
name = "flags"
type = "u8"
default = 0

[[header_fields]]
name = "session_id"
type = "u16"
endian = "little"

[header_fields.when]
field = "flags"
bit_set = 1

[[message_prefix]]
name = "group"
type = "u8"
role = "group"

[[message_prefix]]
name = "command"
type = "u8"
role = "command"

[checksum]
bytes = 2
mode_field = "check_mode"

[checksum.modes]
0 = "crc16_modbus"
1 = "sum16"

[[commands]]
name = "ping"
group = 0xA2
command = 0x00
direction = "request"
fields = []
responses = ["ack", "nack"]

[options]
allow_unknown_command = true
```

## TOML 映射约定

| Schema 概念 | TOML 写法 | 说明 |
|---|---|---|
| 普通对象 | `[protocol]` | TOML table |
| 对象数组 | `[[commands]]` | Array of Tables |
| 嵌套对象 | `[framing.escape]` | 子 table |
| 嵌套对象数组 | `[[framing.escape.rules]]` | 嵌套 Array of Tables |
| 数组 | `replacement = [0x7D, 0x5E]` | TOML array |
| 十六进制数值 | `group = 0xA2` | 使用 TOML 原生整数，避免将数值写成字符串 |
| 条件字段 | `[header_fields.when]` | 附属于当前 `[[header_fields]]` 条目的子表 |
| 枚举映射 | `[commands.fields.values]` | 附属于当前字段条目的子表 |
| 位域映射 | `[commands.fields.bits]` | 附属于当前字段条目的子表 |

TOML 没有 JSON `null` 对应值；协议 Schema 不需要用 `null` 表示可选字段，未设置的字段直接省略即可。协议字节串默认值仍可以使用十六进制字符串，例如 `default = "0000"`，其语义与 JSON 配置保持一致。TOML 整数范围是有符号 64 位；若某个 `u64` 常量大于 `INT64_MAX`，请用字符串形式的十六进制数表示，例如 `default = "0xFFFFFFFFFFFFFFFF"`，加载器会按无符号数解析。

## 字段类型、条件、长度与校验

`FieldDefinition`、`when`、`length_from`、`count_from`、`enum`、`bitfield`、`struct`、`array`、`checksum` 的字段定义与 JSON 版本完全一致。请参阅本文前面的 JSON Schema 章节；只需将 JSON 对象数组改写为 TOML 的 `[[...]]` 表数组，将嵌套对象改写为 TOML 子表。

## 加载 API

```cpp
#include "proto_config_toml/toml_config_loader.hpp"
#include "protoengine/protocol_engine.hpp"

auto definition = proto_config_toml::TomlConfigLoader::loadFile(
    "configs/bx5_6k/protocol.toml");
if (!definition) {
    // definition.error().code / definition.error().message
    return;
}

protoengine::ProtocolEngine engine(definition.value());
auto frame = engine.encode("ping");
```

`TomlConfigLoader::loadText()` 可用于内存中的 TOML 文本。TOML 语法错误返回 `ParseError`；类型不匹配、缺少字段、非法引用或协议规则不合法返回 `InvalidConfiguration`。
