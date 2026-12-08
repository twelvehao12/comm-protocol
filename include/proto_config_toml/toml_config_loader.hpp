#pragma once

#include "commcodec/result.hpp"
#include "protoengine/protocol_definition.hpp"

#include <memory>
#include <string>

namespace proto_config_toml {

class TomlConfigLoader {
public:
    static commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
    loadFile(const std::string& path);

    static commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
    loadText(const std::string& toml_text);
};

} // namespace proto_config_toml
