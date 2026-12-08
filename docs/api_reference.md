# C++ API 参考（V1.0）

## 1. 基础类型

```cpp
namespace commcodec {
using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;
enum class Endian { Little, Big };
}
```

所有编解码接口都使用 `Bytes`，不接管串口/TCP 等外部传输缓冲区。

## 2. Result 与错误

可能失败的操作返回 `commcodec::Result<T>` 或 `Result<void>`：

```cpp
auto result = engine.encode("ping");
if (!result) {
    std::cerr << result.error().message << '\n';
    return;
}
const commcodec::Bytes& frame = result.value();
```

主要错误码：

- `InvalidArgument`：参数非法。
- `OutOfRange`：数值超出字段范围。
- `BufferTooSmall`：输入字节不足。
- `InvalidFrame`：帧头/帧尾/帧结构非法。
- `InvalidEscape`：转义序列非法。
- `ChecksumMismatch`：校验失败。
- `InvalidConfiguration`：协议定义或配置非法。
- `UnknownCommand`：命令未定义。
- `TypeMismatch`：字段值类型不匹配。
- `MissingField`：缺少必需字段。
- `LengthMismatch`：长度或数组数量不匹配。
- `Unsupported`：当前版本不支持的操作。

## 3. 日志回调

```cpp
commcodec::Logger logger(
    [](const commcodec::LogRecord& record) {
        // record.level / record.component / record.message
    },
    commcodec::LogLevel::Debug
);
```

Logger 可传给 `ProtocolEngine` 和 `StreamDecoder`。空回调不会输出日志；日志回调异常会被吞掉，不影响编解码流程。

## 4. 底层编解码

### ByteReader / ByteWriter

```cpp
commcodec::ByteReader reader(bytes);
auto value = reader.readU16(commcodec::Endian::Little);
auto payload = reader.readBytes(8);

commcodec::ByteWriter writer;
writer.writeU16(0x1234, commcodec::Endian::Little);
writer.writeBytes(payloadBytes);
commcodec::Bytes result = writer.take();
```

### Checksum

```cpp
commcodec::ChecksumSpec spec;
spec.algorithm = commcodec::ChecksumAlgorithm::Crc16Modbus;
spec.output_size = 2;
spec.polynomial = 0xA001;
spec.init = 0;
spec.xor_out = 0;
spec.reflected = true;
spec.byte_order = commcodec::Endian::Little;
auto checksum = commcodec::Checksum::calculate(data, spec);
```

### FrameCodec

`FrameCodec::wrap` 输入已经完成协议层字段和校验计算的未转义 PHY body，输出物理帧。`unwrap` 执行完整帧校验并返回反转义 body。

### StreamDecoder

```cpp
commcodec::StreamDecoder decoder(frameSpec, logger);
decoder.feed(receivedBytes.data(), receivedBytes.size());
commcodec::Bytes body;
while (decoder.popFrame(body)) {
    // body 是未转义的 PHY body，尚未进行协议字段解析和 checksum 验证
}
```

每条连接建议使用独立 StreamDecoder/ProtocolEngine。

## 5. 协议定义对象

主要结构位于：

- `protoengine::FieldDefinition`
- `protoengine::PrefixFieldDefinition`
- `protoengine::CommandDefinition`
- `protoengine::ProtocolDefinition`

如果 App 不使用 JSON，可以直接在 C++ 中构造这些对象，然后先调用：

```cpp
auto valid = protoengine::ProtocolValidator::validate(definition);
if (!valid) {
    // 处理 valid.error()
}
auto shared = std::make_shared<const protoengine::ProtocolDefinition>(definition);
protoengine::ProtocolEngine engine(shared);
```

`ProtocolEngine` 构造时也会再次校验定义；非法定义会抛出 `std::invalid_argument`。

## 6. ProtocolEngine

### 编码

```cpp
commcodec::Result<commcodec::Bytes> encode(
    const std::string& command_name,
    const protoengine::FieldMap& fields = {},
    const protoengine::FieldMap& header_overrides = {}) const;
```

`fields` 是命令数据字段；`header_overrides` 覆盖协议头默认值。`bytes` 字段可以传 `commcodec::Bytes`，也可以传十六进制字符串。

### 完整帧解码

```cpp
auto decoded = engine.decode(frame);
```

### 已反转义 PHY body 解码

```cpp
auto decoded = engine.decodeBody(unescapedBody);
```

该接口通常用于与 `StreamDecoder` 配合，不需要再次执行物理帧转义解析。

### 流式解码

```cpp
engine.feed(receivedChunk);
protoengine::DecodedMessage message;
while (engine.popDecoded(message)) {
    // 处理完整消息
}
```

`feed` 遇到非法帧时会丢弃该帧并通过日志回调报告，不会中止后续流数据处理。

## 7. Value 与字段值

`protoengine::Value` 支持：

- null、bool
- int64、uint64、double
- string
- `commcodec::Bytes`
- `Value::Array`
- `Value::Object`

字段 Map：

```cpp
protoengine::FieldMap fields;
fields["screen_id"] = protoengine::Value(std::uint64_t{1234});
fields["file_name"] = protoengine::Value(std::string("50 30 30 30"));
```

解码返回的 bytes 类型是 `commcodec::Bytes`，enum 命中映射时返回枚举名称字符串，bitfield 返回 bool object，struct 返回 object，array 返回 array。

## 8. 线程安全

- `ProtocolDefinition` 应在构造引擎后保持只读。
- 同一个 `ProtocolEngine` 实例的 `encode/decode` 可共享只读定义，但不要与同实例的 `feed/popDecoded/resetStream` 并发调用。
- `feed/popDecoded/resetStream` 是有状态流接口，不保证线程安全。
- 日志回调的线程安全由宿主 App 负责。


## 9. TOML 配置加载器

仅当构建时启用 `PROTO_BUILD_TOML=ON`，才生成 `proto_config_toml`。

```cpp
#include "proto_config_toml/toml_config_loader.hpp"

auto definition = proto_config_toml::TomlConfigLoader::loadFile("protocol.toml");
if (!definition) {
    std::cerr << definition.error().message << '\n';
    return;
}
protoengine::ProtocolEngine engine(definition.value());
```

`TomlConfigLoader::loadText()` 从字符串加载。它与 `JsonConfigLoader` 共用格式无关的 `ProtocolDefinition` 构建器和 `ProtocolValidator`。
