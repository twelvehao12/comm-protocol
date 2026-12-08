# 架构与模块职责

## 1. 分层原则

### commcodec

只认识字节和帧，不认识命令语义。模块：

- `byte_reader/writer`：游标式基础类型读写。
- `checksum`：CRC16、CRC32、SUM16、XOR8、None。
- `escape`：按规则替换/还原特殊字节。
- `frame`：物理帧同步头、转义和终止符。
- `stream`：增量式状态机，将任意分片字节流恢复成完整的反转义 PHY body。

### protoengine

只认识 `ProtocolDefinition`，不关心 JSON 格式和传输层。

- `SchemaCodec`：按 FieldDefinition 序列化/反序列化字段。
- `ProtocolValidator`：不依赖 JSON 的协议定义校验，检查字段引用、动态长度、条件字段、帧转义规则、校验配置和命令映射。
- `ProtocolEngine::encode`：命令名 + 字段值 -> Header + Prefix + Data + Checksum -> Frame。
- `ProtocolEngine::decode`：Frame -> PHY body -> Header -> checksum verify -> message prefix -> command candidate -> fields。
- `ProtocolEngine::feed`：流式接收接口，内部使用 StreamDecoder。

### proto_config_common

接收格式无关的 `protoengine::Value` 树，负责构建 `ProtocolDefinition`，并调用 `ProtocolValidator`。JSON/TOML 适配器共用该实现，避免两套 Schema 转换规则逐渐产生差异。

### proto_config_json

只负责 Boost.JSON 文档解析和 JSON 值到 `protoengine::Value` 的转换，随后调用 `proto_config_common`。

### proto_config_toml

只负责 toml++ 文档解析和 TOML 节点到 `protoengine::Value` 的转换，随后调用 `proto_config_common`。toml++ 是 vendored 单头文件依赖，不进入公共 API。

### protoctl

CLI 根据配置文件扩展名加载 `.json` 或 `.toml`。`--data` 和 `--header` 的运行时字段值仍采用 JSON object 输入格式。CLI 只负责参数解析、文件读写、调用引擎和格式化输出，不包含协议算法。

## 2. 日志

`commcodec::Logger` 是轻量值对象，内部只有回调和等级阈值。核心库不依赖项目 Logger 单例，不拥有日志文件句柄。建议由 App 将回调转发到既有 Logger。

参考 ZIP 的 `logger/logger.cpp` 使用 `gettimeofday`、`localtime_r`、`unistd.h` 等 POSIX 接口，因此没有直接复制到跨平台核心库；仅复用其日志等级和调用方可控输出的设计思路。

## 3. 状态机

参考 ZIP 的 FSM 是 Event/Queue 驱动的应用状态机。字节流解帧是连续输入驱动的有限状态机，V1.0 单独实现 `Sync/Body/EscapeA6/Escape5B`，避免将事件队列和内存池带入编解码库。

## 4. 线程模型

- `commcodec` 的 Reader/Writer/Checksum/Escape/Frame 对象不持有全局状态。
- `ProtocolDefinition` 以 `shared_ptr<const ...>` 传入，运行时只读。
- `ProtocolEngine::encode/decode` 不修改定义对象。
- `ProtocolEngine::feed/popDecoded/resetStream` 修改流解码状态，不支持同实例并发调用。
- Logger 回调的线程安全由宿主应用负责。
