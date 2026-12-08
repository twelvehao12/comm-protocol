#include "protoengine/protocol_validator.hpp"
#include <algorithm>
#include <set>

namespace protoengine {
namespace {
bool isInteger(FieldType t) {
    return t == FieldType::U8 || t == FieldType::U16 || t == FieldType::U32 || t == FieldType::U64 ||
           t == FieldType::I8 || t == FieldType::I16 || t == FieldType::I32 || t == FieldType::I64;
}
bool isUnsignedInteger(FieldType t) {
    return t == FieldType::U8 || t == FieldType::U16 || t == FieldType::U32 || t == FieldType::U64;
}
std::uint64_t maxForUnsigned(FieldType t) {
    switch (t) {
    case FieldType::U8: return 0xFFu;
    case FieldType::U16: return 0xFFFFu;
    case FieldType::U32: return 0xFFFFFFFFull;
    case FieldType::U64: return UINT64_MAX;
    default: return 0;
    }
}

commcodec::Result<void> validateFields(const std::vector<FieldDefinition>& fields, std::size_t maxFrameSize) {
    std::map<std::string, FieldType> available;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& f = fields[i];
        if (f.name.empty())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "field name must not be empty");
        if (available.find(f.name) != available.end())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "duplicate field name: " + f.name);

        auto requirePriorInteger = [&](const std::string& ref, const char* purpose) -> commcodec::Result<void> {
            auto it = available.find(ref);
            if (it == available.end())
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " " + purpose + " references a field that must appear earlier: " + ref);
            if (!isInteger(it->second))
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " " + purpose + " must reference an integer field: " + ref);
            return {};
        };

        if (f.when) {
            auto it = available.find(f.when->field);
            if (it == available.end())
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " condition references a field that must appear earlier: " + f.when->field);
            if (!isInteger(it->second))
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " condition field must be an integer: " + f.when->field);
            if (!f.when->bit_set && !f.when->equals)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " condition must define bit_set or equals");
            if (f.when->bit_set && f.when->equals)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " condition cannot define both bit_set and equals");
        }
        if (!f.length_from.empty()) {
            auto r = requirePriorInteger(f.length_from, "length_from");
            if (!r) return r;
        }
        if (!f.count_from.empty()) {
            auto r = requirePriorInteger(f.count_from, "count_from");
            if (!r) return r;
        }
        if (f.length && (f.type == FieldType::Bytes || f.type == FieldType::String) && *f.length > maxFrameSize)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " fixed length exceeds max_frame_size");
        if (f.element_length && *f.element_length > maxFrameSize)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " element_length exceeds max_frame_size");
        if (f.type == FieldType::Array && f.length && *f.length > 65536)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " fixed array count exceeds 65536");
        if (f.min_value && f.max_value && *f.min_value > *f.max_value)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " min is greater than max");

        if (f.length && !f.length_from.empty())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " cannot define both length and length_from");
        if (f.length && !f.count_from.empty())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " cannot define both length and count_from");
        if (f.type == FieldType::Bytes && !f.length && f.length_from.empty())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                f.name + " bytes field requires length or length_from; use remaining for trailing bytes");
        if (f.type == FieldType::String && !f.length && f.length_from.empty())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                f.name + " string field requires length or length_from");
        if (f.type == FieldType::Array) {
            if (!f.length && f.count_from.empty())
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " array requires length or count_from");
            if (f.element_type == FieldType::Struct || f.element_type == FieldType::Array || f.element_type == FieldType::Remaining)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " V1.0 arrays require scalar element_type");
            if ((f.element_type == FieldType::Bytes || f.element_type == FieldType::String) && !f.element_length)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " byte/string array requires element_length");
            if (f.element_length && f.element_type != FieldType::Bytes && f.element_type != FieldType::String)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    f.name + " element_length is only valid for bytes/string arrays");
        }
        if (f.type == FieldType::Enum && !isUnsignedInteger(f.enum_base_type))
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " enum base must be an unsigned integer type");
        if (f.type == FieldType::Bitfield) {
            const auto width = f.length.value_or(1);
            if (width == 0 || width > 8)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, f.name + " bitfield length must be 1..8 bytes");
            for (const auto& bit : f.bit_positions) {
                if (bit.second >= width * 8)
                    return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                        f.name + " bit position out of range: " + bit.first);
            }
        }
        if (f.type == FieldType::Remaining && i + 1 != fields.size())
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                f.name + " remaining field must be the final field in its schema");
        if (f.type == FieldType::Struct) {
            auto nested = validateFields(f.children, maxFrameSize);
            if (!nested) return nested;
        }
        available.emplace(f.name, f.type);
    }
    return {};
}
}

commcodec::Result<void> ProtocolValidator::validate(const ProtocolDefinition& d) {
    if (d.id.empty())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "protocol id is required");
    if (d.frame.sync.empty())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "frame sync sequence must not be empty");
    if (d.frame.max_frame_size == 0 || d.frame.max_frame_size > 16u * 1024u * 1024u)
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "frame max_frame_size must be 1..16 MiB");
    if (std::find(d.frame.sync.begin(), d.frame.sync.end(), d.frame.terminator) != d.frame.sync.end())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "frame sync sequence must not contain the terminator byte");
    const bool repeatedSync = std::all_of(d.frame.sync.begin(), d.frame.sync.end(),
        [&](commcodec::Byte b) { return b == d.frame.sync.front(); });
    if (d.frame.allow_short_sync && !repeatedSync)
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
            "allow_short_sync is only valid for a repeated single-byte sync sequence");

    if (d.frame.escape_enabled) {
        std::set<commcodec::Byte> sources;
        for (std::size_t i = 0; i < d.frame.escape_rules.size(); ++i) {
            const auto& rule = d.frame.escape_rules[i];
            if (rule.replacement.empty())
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "escape replacement must not be empty");
            if (!sources.insert(rule.source).second)
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "duplicate escape source byte");
            for (auto b : rule.replacement) {
                if (b == d.frame.sync.front() || b == d.frame.terminator)
                    return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                        "escape replacement must not contain sync/terminator control bytes");
            }
            for (std::size_t j = 0; j < i; ++j) {
                const auto& other = d.frame.escape_rules[j].replacement;
                const auto& current = rule.replacement;
                const auto n = std::min(other.size(), current.size());
                if (std::equal(current.begin(), current.begin() + static_cast<std::ptrdiff_t>(n), other.begin()))
                    return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                        "escape replacement sequences must be prefix-free");
            }
        }
    }

    auto headerValid = validateFields(d.header_fields, d.frame.max_frame_size);
    if (!headerValid) return headerValid;
    if (d.checksum_bytes > 4)
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "checksum bytes must be 0..4");
    if (d.checksum_modes.empty())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "checksum modes must define at least one mode");
    for (const auto& mode : d.checksum_modes) {
        const auto alg = mode.second.algorithm;
        const auto bytes = d.checksum_bytes;
        if ((alg == commcodec::ChecksumAlgorithm::Crc16Modbus || alg == commcodec::ChecksumAlgorithm::Sum16) && bytes != 2)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "CRC16/SUM16 requires checksum_bytes=2");
        if (alg == commcodec::ChecksumAlgorithm::Crc32 && bytes != 4)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "CRC32 requires checksum_bytes=4");
        if (alg == commcodec::ChecksumAlgorithm::Xor8 && bytes != 1)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "XOR8 requires checksum_bytes=1");
    }
    if (!d.checksum_mode_field.empty()) {
        auto it = std::find_if(d.header_fields.begin(), d.header_fields.end(),
            [&](const FieldDefinition& f) { return f.name == d.checksum_mode_field; });
        if (it == d.header_fields.end() || !isUnsignedInteger(it->type))
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                "checksum mode field must reference an integer header field");
    } else if (d.checksum_modes.find(0) == d.checksum_modes.end()) {
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
            "checksum mode 0 is required when checksum mode field is omitted");
    }

    if (d.prefix_fields.empty())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "message prefix must not be empty");
    std::vector<FieldDefinition> prefixSchema;
    std::size_t groupRoles = 0, commandRoles = 0;
    const PrefixFieldDefinition* groupField = nullptr;
    const PrefixFieldDefinition* commandField = nullptr;
    for (const auto& p : d.prefix_fields) {
        prefixSchema.push_back(p.field);
        if (p.role == PrefixRole::CommandGroup) { ++groupRoles; groupField = &p; }
        if (p.role == PrefixRole::CommandId) { ++commandRoles; commandField = &p; }
        if (p.role == PrefixRole::Status && !isUnsignedInteger(p.field.type))
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "status prefix must be an unsigned integer");
    }
    if (groupRoles != 1 || commandRoles != 1)
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
            "message prefix must define exactly one group and command role");
    if (!isUnsignedInteger(groupField->field.type) || !isUnsignedInteger(commandField->field.type))
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
            "command group and command ID prefix fields must be unsigned integers");
    auto prefixValid = validateFields(prefixSchema, d.frame.max_frame_size);
    if (!prefixValid) return prefixValid;

    if (d.commands.empty())
        return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration, "commands must not be empty");
    std::set<std::string> names;
    for (const auto& c : d.commands) {
        if (c.name.empty() || !names.insert(c.name).second)
            return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                "command name is empty or duplicated: " + c.name);
        if (c.group > maxForUnsigned(groupField->field.type) || c.command > maxForUnsigned(commandField->field.type))
            return commcodec::Result<void>::failure(commcodec::ErrorCode::OutOfRange,
                "command group/ID does not fit its message prefix field: " + c.name);
        auto fieldsValid = validateFields(c.fields, d.frame.max_frame_size);
        if (!fieldsValid) return fieldsValid;
    }
    for (const auto& c : d.commands) {
        for (const auto& response : c.responses) {
            if (names.find(response) == names.end())
                return commcodec::Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,
                    "command response mapping references an unknown command: " + response);
        }
    }
    return {};
}
}
