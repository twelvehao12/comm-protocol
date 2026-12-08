#pragma once

#include "commcodec/result.hpp"
#include "protoengine/protocol_definition.hpp"
#include "protoengine/value.hpp"

#include <memory>
#include <string>

namespace proto_config_detail {

// Converts the format-neutral Value tree into the shared runtime definition.
// Both JSON and TOML adapters use this function so their semantics stay identical.
commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
parseProtocolDefinition(const protoengine::Value& root, const std::string& source_format);

} // namespace proto_config_detail
