# V1.0 构建与验证记录

验证日期：2026-12-03

## 已执行验证

| 项目 | 结果 |
|---|---|
| PC Debug 配置与编译 | PASS |
| PC Debug CTest | PASS，1/1 测试程序通过 |
| PC Release + `-Werror` 编译 | PASS |
| PC Release CTest | PASS，1/1 测试程序通过 |
| 仅核心库构建（关闭 JSON/App/Tests） | PASS |
| `cmake --install` 安装 | PASS |
| 外部 CMake 项目 `find_package(commprotocol)` 集成 | PASS |
| BX-5 PING 原始报文向量 | PASS，逐字节一致 |
| BX-5 FORMAT 原始报文向量 | PASS，逐字节一致 |
| BX-5 校时原始报文向量 | PASS，逐字节一致 |
| 自定义 RS485 示例配置、转义和流式解析 | PASS |

## BX-5 黄金报文

PING（PDF 第 27 页）：

```text
A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00 68 F8 5A
```

FORMAT（PDF 第 27 页）：

```text
A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A1 00 01 00 00 2C F8 5A
```

SET_TIME（PDF 第 28 页）：

```text
A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 0D 00 A2 03 01 08 00 13 20 01 25 11 17 26 05 B0 3F 5A
```

## 尚未执行的验证

本次环境没有 RV1126B Rockchip SDK 交叉工具链和实际开发板，因此没有声称已完成 RV1126B 交叉编译或板端运行验证。`cmake/toolchains/rv1126b.cmake` 已提供模板；需要在目标 SDK 环境填入实际 `g++`、sysroot，并确保 Boost.JSON 头文件可见后执行交叉编译。核心库关闭 JSON 后已在当前 PC 环境独立构建通过。

---

# TOML 配置适配器扩展验证（2026-12-04）

## 新增实现

| 项目 | 内容 |
|---|---|
| TOML 解析器 | vendored toml++ v3.5.1 单头文件 |
| 公共配置转换 | `proto_config_common`：`Value` -> `ProtocolDefinition` |
| TOML Loader | `proto_config_toml::TomlConfigLoader::loadFile/loadText` |
| 统一校验 | JSON/TOML 共用 `ProtocolValidator` |
| CLI | 根据 `.json` / `.toml` 扩展名选择加载器 |
| 示例 | BX-5 与 custom RS485 各增加 `protocol.toml` |
| 一致性测试 | 比较两种格式的全部定义字段，并比较编码帧 |

## 已执行验证

| 验证项 | 结果 |
|---|---|
| PC Debug 配置与编译 | PASS |
| PC Debug CTest | PASS，1/1 测试程序通过 |
| PC Release + `-Werror` 编译 | PASS |
| TOML-only（关闭 Boost.JSON）构建 | PASS |
| TOML-only 模式下 `protoctl` 构建与 TOML 配置 encode/decode | PASS |
| PC Debug CTest（C++ 集成测试 + TOML CLI info/encode/decode/嵌套字段） | PASS，5/5 |
| TOML C++ 集成示例（BX-5 与 custom RS485 配置加载） | PASS |
| Core-only（关闭 JSON/TOML/App/Tests）构建 | PASS |
| `cmake --install` 安装 | PASS |
| 安装后外部 CMake `find_package(commprotocol)`，链接 `commprotocol::proto_config_toml` | PASS |
| BX-5 JSON/TOML 完整 `ProtocolDefinition` 一致性 | PASS |
| Custom RS485 JSON/TOML 完整 `ProtocolDefinition` 一致性 | PASS |
| BX-5 PING JSON/TOML 编码结果逐字节一致 | PASS |
| Custom RS485 嵌套 struct/bitfield JSON/TOML 编码结果一致 | PASS |
| TOML 语法错误返回 `ParseError` | PASS |
| TOML Schema 非法返回 `InvalidConfiguration` | PASS |
| CLI 使用 TOML 配置执行 list/info/encode/decode | PASS |

## 构建命令

```bash
cmake --preset pc-debug
cmake --build --preset pc-debug -j2
ctest --preset pc-debug

cmake --preset pc-release -DPROTO_WARNINGS_AS_ERRORS=ON
cmake --build --preset pc-release -j2
```

TOML-only（无需 Boost.JSON，包含 protoctl）：

```bash
cmake --preset pc-toml-only
cmake --build --preset pc-toml-only -j2
./build/pc-toml-only/protoctl --config configs/bx5_6k/protocol.toml info
```

## 设计说明

- TOML 节点先转换为格式无关的 `protoengine::Value`，再由公共构建器生成定义；TOML 解析库不进入公共 API。
- JSON Loader 也改为使用同一个公共构建器，避免 JSON/TOML 对同一字段产生不同解释。
- `proto_config_common` 是静态内部依赖，并随安装包导出，确保外部静态链接 `proto_config_toml` 时可正常解析依赖。
- `protoctl` 的 `--data` / `--header` 仍使用 JSON object 作为运行时字段输入；CLI 使用内部轻量 JSON 值解析器，不要求 Boost.JSON。JSON 协议配置加载仍由 `proto_config_json` 提供。

当前容器没有 RV1126B Rockchip SDK 和目标板，因此未执行交叉编译及板端验证。TOML-only PC 构建已通过，交叉编译仍需在实际 SDK/sysroot 环境验证。
