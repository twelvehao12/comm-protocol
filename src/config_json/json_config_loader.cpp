#include "proto_config_json/json_config_loader.hpp"

#include "../config_common/protocol_definition_parser.hpp"

#include <boost/json.hpp>

#include <fstream>
#include <sstream>
#include <utility>

namespace proto_config_json {
namespace bj = boost::json;
namespace {

protoengine::Value convertJsonValue(const bj::value &value) {
    if (value.is_null())
        return {};
    if (value.is_bool())
        return protoengine::Value(value.as_bool());
    if (value.is_int64())
        return protoengine::Value(value.as_int64());
    if (value.is_uint64())
        return protoengine::Value(value.as_uint64());
    if (value.is_double())
        return protoengine::Value(value.as_double());
    if (value.is_string())
        return protoengine::Value(std::string(value.as_string().c_str()));
    if (value.is_array()) {
        protoengine::Value::Array array;
        array.reserve(value.as_array().size());
        for (const auto &item : value.as_array())
            array.push_back(convertJsonValue(item));
        return protoengine::Value(std::move(array));
    }
    if (value.is_object()) {
        protoengine::Value::Object object;
        for (const auto &item : value.as_object())
            object.emplace(std::string(item.key_c_str()), convertJsonValue(item.value()));
        return protoengine::Value(std::move(object));
    }
    return {};
}

} // namespace

commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
JsonConfigLoader::loadFile(const std::string &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::IoError, "cannot open JSON config: " + path);

    std::ostringstream stream;
    stream << input.rdbuf();
    return loadText(stream.str());
}

commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
JsonConfigLoader::loadText(const std::string &json_text) {
    bj::value root;
    try {
        root = bj::parse(json_text);
    } catch (const std::exception &error) {
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::ParseError, std::string("JSON parse error: ") + error.what());
    }

    return proto_config_detail::parseProtocolDefinition(convertJsonValue(root), "JSON");
}

} // namespace proto_config_json
