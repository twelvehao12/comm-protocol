# 参考工程复用评估

依据用户提供的 `参考代码.zip`。

## Logger

参考工程 `logger/logger.h` 和 `logger/logger.cpp` 提供等级过滤、宏封装、单例、互斥锁和文件滚动。其实现包含 `sys/stat.h`、`unistd.h`、`gettimeofday`、`localtime_r` 等 POSIX 接口，适合 Linux 工程，但不适合作为跨 Windows/Linux 的核心库强依赖。

V1.0 保留宿主 Logger 的使用方式：核心库通过 `commcodec::Logger` 回调输出 `LogRecord`，宿主 App 可以把记录转发到参考工程的 `LOG_DEBUG/LOG_INFO/LOG_WARN/LOG_ERROR`。这样既可复用现有日志实现，又不把单例、文件系统和平台 API 带进核心库。

## FSM

参考工程 `state_handler/fsm.h`、`fsm.c` 是事件驱动 FSM，使用状态表、事件、事件队列，并配套 EventQueue/MemPool。它适合绕线棒识别这类“等待触发—稳定检测—识别—回到空闲”的应用流程。

通信流解帧的输入是连续字节，不需要事件对象和事件队列。V1.0 复用 FSM 的显式状态/状态转移思想，单独实现更小的 `StreamDecoder`：`Sync`、`Body`、`Escape`。它支持跨 feed 保存未完成的转义序列，完成帧后由调用方 pop，不引入参考工程的 EventQueue/MemPool 依赖。

## Config

参考工程 `config/app_config.*` 使用 INIReader 管理应用参数。INI 适合摄像头、日志、HSV 阈值等平坦参数，但通信协议包含嵌套结构、字段类型、数组、条件字段、枚举、动态长度等，因此 V1.0 使用 JSON 描述协议 Schema。配置解析层独立为 `proto_config_json`，后续可以增加 YAML/TOML loader，而不修改 `protoengine`。

## CMake

参考工程的 `CMakeLists.txt`、`CMakePresets.json` 展示了 PC 与 Rockchip 交叉编译配置、Debug/Release 预设和工具链文件的组织方式。V1.0 延续 Presets + Toolchain 的管理方式，但将工程拆成 `commcodec`、`protoengine`、`proto_config_json`、`protoctl` 等独立 Target，便于静态库集成和功能裁剪。

### 参考 Logger 的回调适配示例

在 Linux App 中同时包含参考工程的 `logger/logger.h` 和本库头文件即可：

```cpp
commcodec::Logger makeCommLogger() {
    return commcodec::Logger([](const commcodec::LogRecord& record) {
        const std::string text = record.component + ": " + record.message;
        switch (record.level) {
        case commcodec::LogLevel::Debug:
            LOG_DEBUG("%s", text.c_str());
            break;
        case commcodec::LogLevel::Info:
            LOG_INFO("%s", text.c_str());
            break;
        case commcodec::LogLevel::Warning:
            LOG_WARN("%s", text.c_str());
            break;
        case commcodec::LogLevel::Error:
            LOG_ERROR("%s", text.c_str());
            break;
        case commcodec::LogLevel::Off:
            break;
        }
    }, commcodec::LogLevel::Debug);
}
```

这样可复用参考 Logger 的控制台/文件输出和滚动策略；若 PC Windows 版本不便直接使用其 POSIX 文件实现，可在 Windows App 中注入其他日志回调，核心库不需要改动。
