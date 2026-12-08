# 通用通信协议编解码器（comm-protocol）V1.0

一个面向 PC 与嵌入式 Linux 的配置驱动二进制通信协议编解码框架。项目将通用字节/帧编解码、协议 Schema/命令引擎、JSON/TOML 配置适配器和独立 CLI 分离，便于单独集成和裁剪。

## 1. V1.0 能力

- 通用字节读写：有符号/无符号整数、大小端、原始字节。
- 校验：CRC16（可配置反射/多项式/初值/XOR）、CRC32、SUM16、XOR8、无校验。
- 转义：可配置源字节到替换字节序列的映射。
- 帧封装/拆解：同步头、转义、结束符、最大帧长。
- 流式解帧：支持分包、粘包、噪声跳过、非法转义丢弃和重新同步。
- 配置驱动 Schema：整数、浮点、bytes、string、BCD、enum、bitfield、struct、scalar array、remaining。
- JSON 与 TOML 双配置格式：两种格式共用同一 `ProtocolDefinition` 构建器和 `ProtocolValidator`。
- TOML 使用 vendored toml++ v3.5.1 单头文件，不需要额外动态库。
- 独立 `ProtocolValidator`：与 JSON 格式无关的协议定义校验。
- 字段约束：固定长度、`length_from`、`count_from`、默认值、常量、min/max、`when` 条件。
- 命令管理：按名称编码、按命令组/命令号解码、请求/响应候选匹配、未知命令保留原始数据。
- 可选日志回调：核心库不依赖任何日志库；不传回调时日志为空操作。
- 独立 CLI：`list`、`info`、`encode`、`decode`，支持十六进制、JSON 参数、文件输入输出。
- BX-5(M)K/6K V4.2 配置与测试向量。

## 2. 架构

```text
                    protoctl (可选 CLI)
                           |
                ┌──────────┴──────────┐
                |                     |
       proto_config_json     proto_config_toml
       (Boost.JSON)           (vendored toml++)
                |                     |
                └──────────┬──────────┘
                           |
                 proto_config_common
              (格式无关的定义构建器)
                           |
                       protoengine
             (Schema + Validator + Runtime)
                           |
                       commcodec
       (Byte / Checksum / Escape / Frame / Stream)
```

依赖关系：

| Target | 依赖 | 说明 |
|---|---|---|
| `commcodec` | C++ 标准库 | 最底层通用字节与帧处理 |
| `protoengine` | `commcodec` | 配置对象驱动的协议引擎，不依赖 JSON |
| `proto_config_common` | `protoengine` | 格式无关的 `Value` -> `ProtocolDefinition` 构建和统一校验 |
| `proto_config_json` | `protoengine`、`proto_config_common`、Boost.JSON 头文件 | 将 JSON 转换为内部 `ProtocolDefinition` |
| `proto_config_toml` | `protoengine`、`proto_config_common`、vendored toml++ | 将 TOML 转换为内部 `ProtocolDefinition` |
| `protoctl` | `proto_config_json`，可选 `proto_config_toml` | 独立命令行应用，按扩展名加载配置 |

其他 C++ 应用可以只链接 `commcodec`，也可以链接 `protoengine` 并自行构造 `ProtocolDefinition`。按需链接 `proto_config_json` 或 `proto_config_toml`；不使用某种配置格式时，不必引入对应适配器。

## 3. 目录结构

```text
comm-protocol/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── include/
│   ├── commcodec/             # 通用编解码公共 API
│   ├── protoengine/           # 协议引擎、Schema、Validator 公共 API
│   ├── proto_config_json/     # JSON 加载器公共 API
│   └── proto_config_toml/     # TOML 加载器公共 API
├── third_party/tomlplusplus/  # toml++ 单头文件与许可证
├── src/
│   ├── codec/
│   │   ├── byte_codec/
│   │   ├── checksum/
│   │   ├── escape/
│   │   ├── frame/
│   │   └── stream/
│   ├── engine/
│   │   ├── schema/
│   │   ├── protocol_validator.cpp
│   │   └── protocol_engine.cpp
│   ├── config_common/         # 格式无关的 ProtocolDefinition 构建器
│   ├── config_json/
│   └── config_toml/
├── app/protoctl/              # 独立 CLI
├── configs/bx5_6k/            # BX-5 配置与测试向量
├── configs/custom_rs485_demo/ # 自定义 RS485 示例配置
├── tests/                     # 单元/集成测试
├── examples/cpp_integration/  # JSON C++ 集成示例
├── examples/toml_smoke_test.cpp # TOML C++ 集成示例
├── cmake/toolchains/          # 交叉编译工具链模板
└── docs/
    ├── architecture.md
    ├── config_format.md
    ├── api_reference.md
    ├── bx5_notes.md
    ├── reference_code_reuse.md
    └── build_validation.md
```

## 4. 构建要求

### 4.1 基础要求

- CMake 3.21+（Presets 使用 version 3；不用 Presets 时，项目本身要求 CMake 3.20+）
- C++17 编译器（GCC 8+、Clang 8+、MSVC 2019+ 建议）
- Ninja（使用仓库提供的 Presets 时）
- Boost 1.75+ 头文件：仅 `proto_config_json`、`protoctl` 和 JSON 测试需要。Boost.JSON 在本工程中以单个实现翻译单元编译，不需要额外链接 Boost 二进制库。
- toml++ v3.5.1：已随仓库放在 `third_party/tomlplusplus/toml.hpp`，仅编译 `proto_config_toml` 时使用，不需要安装系统 TOML 包。

`commcodec` 和 `protoengine` 本身不依赖 Boost、nlohmann/json、串口库或操作系统 API。CMake 通过 `BOOST_JSON_INCLUDE_DIR` 查找 Boost.JSON 头文件，不要求安装 Boost 二进制库或 Boost CMake package。

### 4.2 PC Debug 构建

```bash
cmake --preset pc-debug
cmake --build --preset pc-debug
ctest --preset pc-debug
```

### 4.3 PC Release 构建

```bash
cmake --preset pc-release
cmake --build --preset pc-release
```

### 4.4 TOML-only 构建（不需要 Boost.JSON）

如果系统 Boost 版本低于 1.75，或者只需要 TOML 配置加载器，可以使用：

```bash
cmake --preset pc-toml-only
cmake --build --preset pc-toml-only
```

该预设构建 `commcodec`、`protoengine`、`proto_config_common`、`proto_config_toml`、TOML C++ 示例和支持 TOML 配置的 `protoctl`，不构建 JSON 配置加载器与跨格式一致性测试。CLI 的 `--data` / `--header` 仍支持 JSON object 输入，但不依赖 Boost.JSON。需要 JSON 配置加载和跨格式一致性测试时，再启用 JSON 并提供 Boost.JSON 1.75+ 头文件。

### 4.5 仅构建核心库（不需要 JSON/TOML/Boost）

```bash
cmake -S . -B build/core-only \
  -DCMAKE_BUILD_TYPE=Release \
  -DPROTO_BUILD_JSON=OFF \
  -DPROTO_BUILD_TOML=OFF \
  -DPROTO_BUILD_APP=OFF \
  -DPROTO_BUILD_TESTS=OFF \
  -DPROTO_BUILD_EXAMPLES=OFF
cmake --build build/core-only
```

该模式构建 `commcodec` 与 `protoengine`，适用于由宿主 App 自己生成 `ProtocolDefinition` 的场景。

## 5. protoctl 使用

以下命令假设当前目录为项目根目录，Windows PowerShell 下将可执行文件替换为 `build\\pc-debug\\protoctl.exe`。

### 5.1 列出命令与协议信息

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json list
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.toml list
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.toml info
```

### 5.2 编码 PING

使用协议表默认包头值：

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json encode ping
```

复现 PDF 第 27 页 PING 示例时，需要显式覆盖 `device_type` 和 `data_len`：

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.toml encode ping \
  --header '{"device_type":254,"data_len":5}'
```

应输出：

```text
A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00 68 F8 5A
```

### 5.3 编码设置屏 ID

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json encode set_screen_id \
  --header '{"dst_addr":65534}' \
  --data '{"screen_id":1234}'
```

### 5.4 编码校时命令

BCD 字段按十进制数值传入，`year_low=13` 对应字节 `0x13`，`year_high=20` 对应字节 `0x20`：

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json encode set_time \
  --header '{"device_type":254,"data_len":13}' \
  --data '{"reserved":"0800","year_low":13,"year_high":20,"month":1,"day":25,"hour":11,"minute":17,"second":26,"weekday":5}'
```

### 5.5 编码文件块

`data` 字段长度必须与 `block_len` 一致：

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json encode write_file \
  --data '{"file_name":"50 30 30 30","last_block_flag":1,"block_num":0,"block_len":3,"block_addr":0,"data":"A5 5A A6"}'
```

### 5.6 解码

```bash
./build/pc-debug/protoctl --config configs/bx5_6k/protocol.json decode \
  --hex 'A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00 68 F8 5A'
```

也支持连续十六进制字符串和二进制文件：

```bash
protoctl --config configs/bx5_6k/protocol.json decode --hex A5A5A5A5A5A5A5A5...
protoctl --config configs/bx5_6k/protocol.json decode --file packet.bin
```

### 5.7 自定义 RS485 示例

```bash
protoctl --config configs/custom_rs485_demo/protocol.json list
protoctl --config configs/custom_rs485_demo/protocol.json encode write_registers \
  --header '{"flags":1,"session_id":4660}' \
  --data '{"register_address":32,"meta":{"version":1,"flags":{"volatile":true,"persist":false}},"count":2,"values":[4660,22136]}'
```

该示例配置展示了另一种帧头/帧尾、转义映射、条件会话 ID、嵌套结构、bitfield 和 `count_from` 数组；它只是编解码配置示例，不定义 RS485 串口收发。

### 5.8 TOML C++ 集成示例

Debug 构建启用 examples 时，会生成 `proto_toml_integration_example`：

```bash
./build/pc-debug/proto_toml_integration_example
# 也可以指定其他 TOML 配置
./build/pc-debug/proto_toml_integration_example configs/custom_rs485_demo/protocol.toml
```

示例会加载 TOML 协议、编码 PING，再解码刚生成的帧。

### 5.9 输入/输出文件

```bash
protoctl --config configs/bx5_6k/protocol.json encode ping --output ping.bin
protoctl --config configs/bx5_6k/protocol.json encode set_screen_id \
  --data-file screen_id.json --output set_screen_id.bin
```

`--data-file` 和 `--header-file` 的内容必须是 JSON object。

## 6. JSON / TOML 配置约定

详见 [docs/config_format.md](docs/config_format.md)。JSON 与 TOML 使用相同字段语义，加载后转换成同一 `ProtocolDefinition`，并调用同一个 `ProtocolValidator`。

- `configs/bx5_6k/protocol.json` / `protocol.toml`：BX-5(M)K/6K V4.2 协议，两种格式的定义一致。
- `configs/bx5_6k/test_vectors.json`：PDF 原始报文测试向量。
- `configs/custom_rs485_demo/protocol.json` / `protocol.toml`：自定义 RS485 示例，覆盖条件字段、结构体、位域和动态数组。

CLI 根据 `--config` 文件扩展名选择加载器：`.json` 使用 Boost.JSON，`.toml` 使用 toml++。`--data`、`--header` 和相应的文件参数仍使用 JSON object 语法，与协议配置文件格式无关。

当前 Schema 字段类型：

| 类型 | 说明 |
|---|---|
| `u8/u16/u32/u64`、`i8/i16/i32/i64` | 整数 |
| `f32/f64` | IEEE 浮点数 |
| `bytes` | 固定或动态长度字节数组 |
| `string` | 固定或动态长度字符串，固定长度不足时补 0 |
| `bcd` | 单字节两位十进制 BCD，输入范围 0..99 |
| `enum` | 枚举，支持 `base` 和 `values` |
| `bitfield` | 1..8 字节位域，输入/输出为 bool object |
| `struct` | 嵌套字段结构 |
| `array` | 固定数量或 `count_from` 的标量数组 |
| `remaining` | 消耗/写入当前 Schema 剩余数据 |

约束：

- `length` 用于固定字节/字符串长度或固定数组元素数量。
- `length_from` 从此前已解析/可用的字段读取长度值。
- `count_from` 从此前已解析/可用的字段读取数组数量。
- `when` 支持 `{ "field": "option", "bit_set": 1 }` 和 `{ "field": "kind", "equals": 2 }`。
- `bytes` 的 JSON 值可以是十六进制字符串或整数数组。
- `array` V1.0 支持标量元素；bytes 数组元素可通过 `element_length` 指定每项长度。

## 7. 可选日志回调

核心库不链接你的 Logger，也不直接调用 `printf`。调用方可注入回调：

```cpp
commcodec::Logger logger(
    [](const commcodec::LogRecord& record) {
        // 转发到项目自己的 LOG_DEBUG / LOG_INFO / LOG_WARN / LOG_ERROR
        myLoggerWrite(record.level, record.component, record.message);
    },
    commcodec::LogLevel::Debug
);

protoengine::ProtocolEngine engine(protocolDefinition, logger);
```

如果不传 Logger 或传入空回调，核心库不产生日志输出。回调由调用方负责线程安全和日志落盘策略。

## 8. C++ App 集成

参考 `examples/cpp_integration/main.cpp`。典型集成：

```cpp
#include "proto_config_json/json_config_loader.hpp"
#include "protoengine/protocol_engine.hpp"

auto definition = proto_config_json::JsonConfigLoader::loadFile("protocol.json");
if (!definition) {
    // 处理 definition.error()
}
protoengine::ProtocolEngine engine(definition.value());
auto frame = engine.encode("ping");
if (!frame) {
    // 处理 frame.error()
}
// 将 frame.value() 交给 App 自己的串口/TCP/其他传输层发送。
```

CMake：

```cmake
# 按需选择一种或两种配置适配器
target_link_libraries(my_app PRIVATE proto_config_json)
# 或者
target_link_libraries(my_app PRIVATE proto_config_toml)
```

TOML API：

```cpp
#include "proto_config_toml/toml_config_loader.hpp"

auto definition = proto_config_toml::TomlConfigLoader::loadFile("protocol.toml");
if (!definition) {
    // 处理 definition.error()
}
protoengine::ProtocolEngine engine(definition.value());
```

只使用协议引擎且不使用 JSON/TOML：

```cmake
target_link_libraries(my_app PRIVATE protoengine)
```

## 9. 安装与其他项目集成

```bash
cmake --install build/pc-release --prefix /opt/commprotocol
```

其他 CMake 项目可以使用：

```cmake
find_package(commprotocol CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE commprotocol::commprotocol)
```

如果只需要协议引擎，可链接 `commprotocol::protoengine`；只需要底层编解码，可链接 `commprotocol::commcodec`。

## 10. RV1126B 交叉编译

`cmake/toolchains/rv1126b.cmake` 是通用模板，需要填入你当前 Rockchip SDK 实际使用的交叉编译器和 sysroot：

```bash
cmake -S . -B build/rv1126b \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/rv1126b.cmake \
  -DCMAKE_CXX_COMPILER=/path/to/arm-rockchip830-linux-uclibcgnueabihf-g++ \
  -DCMAKE_SYSROOT=/path/to/sysroot \
  -DCMAKE_BUILD_TYPE=Release \
  -DPROTO_BUILD_TESTS=OFF \
  -DPROTO_BUILD_EXAMPLES=OFF
cmake --build build/rv1126b -j
```

若启用 JSON 配置加载，需要确保交叉编译环境可访问 Boost.JSON 1.75+ 头文件，可通过 `-DBOOST_JSON_INCLUDE_DIR=/path/to/boost-headers` 指定。若只需要 TOML 配置加载，可使用随仓库提供的 toml++，不需要目标平台 Boost；TOML-only 模式也可以构建 `protoctl`，其 `--data` / `--header` JSON 输入解析由 CLI 自身完成。

## 11. 测试

```bash
cmake --preset pc-debug
cmake --build --preset pc-debug
ctest --preset pc-debug
```

当前测试覆盖：

- 字节读写与大小端。
- CRC16、CRC32。
- 转义/反转义。
- BX-5 PING、FORMAT 文档报文向量。
- JSON/TOML 两种配置加载结果的完整结构一致性。
- JSON/TOML 使用相同输入生成逐字节一致的帧。
- TOML 语法错误和非法协议 Schema 的错误分类。
- 请求/响应同命令号匹配。
- BCD 校时字段。
- 条件 BarCode 包头。
- 动态数组与动态长度字段。
- 自定义 RS485 Schema：条件字段、struct、bitfield、动态数组。
- CRC 错误、SUM16、无校验模式。
- 分包输入、粘包输入和流式解帧。
- 可选日志回调。

## 12. 当前版本边界

- 项目只处理协议字节，不负责串口、RS485 DE/RE 控制、TCP/UDP socket、重试、超时、事务调度或设备发现。
- `ProtocolEngine::feed/popDecoded` 是单连接流解析接口；同一个 Engine 实例不要被多个线程并发调用。建议每条连接一个 Engine，或由外部加锁。
- `FrameCodec::unwrap` 用于完整物理帧校验；`StreamDecoder` 用于任意分片的字节流输入。
- V1.0 的 `when` 是有限条件表达式，不执行脚本。
- 数组当前支持标量元素；数组嵌套结构、任意表达式长度计算、协议热更新事务管理和 C ABI 计划放到后续版本。
- BX-5 PDF 的部分示例与表格默认值存在差异，具体说明见 [docs/bx5_notes.md](docs/bx5_notes.md)。

## 13. 许可证与依赖

本工程源代码未复制参考 ZIP 中的 Logger/FSM 实现；借鉴了其日志抽象、模块分层和 CMake Presets 思路。Boost.JSON 使用系统 Boost 头文件；toml++ v3.5.1 单头文件随仓库分发，许可证见 `third_party/tomlplusplus/LICENSE`。
