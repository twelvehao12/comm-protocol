#pragma once
#include "commcodec/frame_codec.hpp"
#include "commcodec/checksum.hpp"
#include "protoengine/schema.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace protoengine {
enum class MessageDirection { Request, Response, Both };
enum class PrefixRole { None, CommandGroup, CommandId, Status };
struct PrefixFieldDefinition {
    FieldDefinition field;
    PrefixRole role{PrefixRole::None};
    std::uint64_t request_default{0};
    std::uint64_t response_default{0};
};
struct CommandDefinition {
    std::string name;
    std::uint64_t group{0};
    std::uint64_t command{0};
    MessageDirection direction{MessageDirection::Request};
    std::vector<FieldDefinition> fields;
    std::vector<std::string> responses;
};
struct ProtocolDefinition {
    std::string id;
    std::string name;
    std::string version;
    std::string description;
    commcodec::FrameSpec frame;
    std::vector<FieldDefinition> header_fields;
    std::vector<PrefixFieldDefinition> prefix_fields;
    std::string checksum_mode_field;
    std::size_t checksum_bytes{2};
    std::map<std::uint64_t,commcodec::ChecksumSpec> checksum_modes;
    std::vector<CommandDefinition> commands;
    bool allow_unknown_command{true};
};
}
