#include "proto_config_toml/toml_config_loader.hpp"

#include "../config_common/protocol_definition_parser.hpp"

#include <toml.hpp>

#include <fstream>
#include <sstream>
#include <utility>

namespace proto_config_toml {
namespace {

commcodec::Result<protoengine::Value> convertTomlNode(const toml::node &node, const std::string &path) {
    if (node.is_boolean()) {
        const auto value = node.value<bool>();
        if (value)
            return protoengine::Value(*value);
    } else if (node.is_integer()) {
        const auto value = node.value<std::int64_t>();
        if (value)
            return protoengine::Value(*value);
    } else if (node.is_floating_point()) {
        const auto value = node.value<double>();
        if (value)
            return protoengine::Value(*value);
    } else if (node.is_string()) {
        const auto value = node.value<std::string>();
        if (value)
            return protoengine::Value(*value);
    } else if (const auto *array = node.as_array()) {
        protoengine::Value::Array result;
        result.reserve(array->size());
        std::size_t index = 0;
        for (const auto &item : *array) {
            auto converted = convertTomlNode(item, path + "[" + std::to_string(index) + "]");
            if (!converted)
                return converted;
            result.push_back(converted.take());
            ++index;
        }
        return protoengine::Value(std::move(result));
    } else if (const auto *table = node.as_table()) {
        protoengine::Value::Object result;
        for (const auto &item : *table) {
            const std::string key(item.first.str());
            auto converted = convertTomlNode(item.second, path.empty() ? key : path + "." + key);
            if (!converted)
                return converted;
            result.emplace(key, converted.take());
        }
        return protoengine::Value(std::move(result));
    }

    return commcodec::Result<protoengine::Value>::failure(
        commcodec::ErrorCode::InvalidConfiguration,
        "unsupported TOML value at " + path + " (date/time values are not valid protocol schema values)");
}

} // namespace

commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
TomlConfigLoader::loadFile(const std::string &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::IoError, "cannot open TOML config: " + path);

    std::ostringstream stream;
    stream << input.rdbuf();
    return loadText(stream.str());
}

commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
TomlConfigLoader::loadText(const std::string &toml_text) {
    toml::table root;
    try {
        root = toml::parse(toml_text);
    } catch (const toml::parse_error &error) {
        std::ostringstream message;
        message << "TOML parse error: " << error;
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::ParseError, message.str());
    } catch (const std::exception &error) {
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::ParseError, std::string("TOML parse error: ") + error.what());
    }

    auto converted = convertTomlNode(root, "$");
    if (!converted)
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(converted.error());
    return proto_config_detail::parseProtocolDefinition(converted.value(), "TOML");
}

} // namespace proto_config_toml
