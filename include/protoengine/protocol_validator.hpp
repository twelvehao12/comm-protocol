#pragma once
#include "commcodec/result.hpp"
#include "protoengine/protocol_definition.hpp"

namespace protoengine {
// Validates protocol definitions independently from the configuration format.
class ProtocolValidator {
public:
    static commcodec::Result<void> validate(const ProtocolDefinition& definition);
};
}
