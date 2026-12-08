#pragma once
#include "protoengine/value.hpp"
#include "protoengine/protocol_definition.hpp"
#include <string>
namespace protoengine {
struct DecodedMessage {
    std::string protocol_id;
    std::string command_name;
    MessageDirection direction{MessageDirection::Both};
    std::uint64_t group{0};
    std::uint64_t command{0};
    std::uint64_t status{0};
    FieldMap header;
    FieldMap fields;
    commcodec::Bytes raw_payload;
    bool checksum_valid{false};
    bool known_command{false};
};
}
