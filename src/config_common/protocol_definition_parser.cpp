#include "protocol_definition_parser.hpp"

#include "protoengine/protocol_validator.hpp"

#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <set>
#include <sstream>
#include <utility>

namespace proto_config_detail {
namespace {
using protoengine::Value;
using Object = Value::Object;
using Array = Value::Array;
using commcodec::ErrorCode;
using commcodec::Result;

const Object* asObject(const Value& value) { return value.object(); }
const Array* asArray(const Value& value) { return std::get_if<Array>(&value.data); }
const Value* find(const Object& object, const std::string& key) {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

std::string stringValue(const Value& value, const std::string& fallback = {}) {
    if (const auto* text = std::get_if<std::string>(&value.data)) return *text;
    return fallback;
}

bool boolValue(const Value& value, bool& output) {
    if (const auto* boolean = std::get_if<bool>(&value.data)) {
        output = *boolean;
        return true;
    }
    return false;
}

std::optional<std::uint64_t> parseUnsignedValue(const Value& value) {
    if (const auto* number = std::get_if<std::uint64_t>(&value.data)) return *number;
    if (const auto* number = std::get_if<std::int64_t>(&value.data)) {
        if (*number >= 0) return static_cast<std::uint64_t>(*number);
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&value.data)) {
        try {
            std::size_t parsed = 0;
            const auto number = std::stoull(*text, &parsed, 0);
            if (parsed == text->size()) return number;
        } catch (...) {
        }
    }
    return std::nullopt;
}

std::optional<std::int64_t> parseSignedValue(const Value& value) {
    if (const auto* number = std::get_if<std::int64_t>(&value.data)) return *number;
    if (const auto* number = std::get_if<std::uint64_t>(&value.data)) {
        if (*number <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return static_cast<std::int64_t>(*number);
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&value.data)) {
        try {
            std::size_t parsed = 0;
            const auto number = std::stoll(*text, &parsed, 0);
            if (parsed == text->size()) return number;
        } catch (...) {
        }
    }
    return std::nullopt;
}

std::optional<double> parseDoubleValue(const Value& value) {
    if (const auto* number = std::get_if<double>(&value.data)) return *number;
    if (const auto* number = std::get_if<std::int64_t>(&value.data)) return static_cast<double>(*number);
    if (const auto* number = std::get_if<std::uint64_t>(&value.data)) return static_cast<double>(*number);
    return std::nullopt;
}

std::optional<std::uint64_t> optionalNumber(const Object& object, const std::string& key) {
    const auto* value = find(object, key);
    return value ? parseUnsignedValue(*value) : std::nullopt;
}

std::optional<std::size_t> optionalSize(const Object& object, const std::string& key) {
    const auto number = optionalNumber(object, key);
    if (!number || *number > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return std::nullopt;
    return static_cast<std::size_t>(*number);
}

Result<protoengine::FieldType> parseFieldType(const std::string& name) {
    using T = protoengine::FieldType;
    if (name == "u8") return T::U8;
    if (name == "u16") return T::U16;
    if (name == "u32") return T::U32;
    if (name == "u64") return T::U64;
    if (name == "i8") return T::I8;
    if (name == "i16") return T::I16;
    if (name == "i32") return T::I32;
    if (name == "i64") return T::I64;
    if (name == "f32" || name == "float") return T::F32;
    if (name == "f64" || name == "double") return T::F64;
    if (name == "bytes") return T::Bytes;
    if (name == "string") return T::String;
    if (name == "bcd") return T::Bcd;
    if (name == "enum") return T::Enum;
    if (name == "bitfield") return T::Bitfield;
    if (name == "struct") return T::Struct;
    if (name == "array") return T::Array;
    if (name == "remaining") return T::Remaining;
    return Result<T>::failure(ErrorCode::InvalidConfiguration, "unknown field type: " + name);
}

Result<std::vector<protoengine::FieldDefinition>> parseFields(const Value& value);

Result<protoengine::FieldDefinition> parseField(const Value& value) {
    const auto* object = asObject(value);
    if (!object)
        return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
            "field definition must be a table/object");

    protoengine::FieldDefinition field;
    const auto* name = find(*object, "name");
    if (!name || !std::holds_alternative<std::string>(name->data) || stringValue(*name).empty())
        return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
            "field name is required and must be a non-empty string");
    field.name = stringValue(*name);

    const auto* type = find(*object, "type");
    if (!type || !std::holds_alternative<std::string>(type->data))
        return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
            "field type is required and must be a string: " + field.name);
    auto parsedType = parseFieldType(stringValue(*type));
    if (!parsedType) return Result<protoengine::FieldDefinition>(parsedType.error());
    field.type = parsedType.value();

    if (const auto* endian = find(*object, "endian")) {
        if (!std::holds_alternative<std::string>(endian->data) ||
            (stringValue(*endian) != "little" && stringValue(*endian) != "big")) {
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "endian must be 'little' or 'big': " + field.name);
        }
        field.endian = stringValue(*endian) == "big" ? commcodec::Endian::Big : commcodec::Endian::Little;
    }

    if (find(*object, "length")) {
        const auto length = optionalSize(*object, "length");
        if (!length) return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
            "invalid length for field " + field.name);
        field.length = *length;
    }
    if (const auto* lengthFrom = find(*object, "length_from")) {
        if (!std::holds_alternative<std::string>(lengthFrom->data))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "length_from must be a string: " + field.name);
        field.length_from = stringValue(*lengthFrom);
    }
    if (const auto* countFrom = find(*object, "count_from")) {
        if (!std::holds_alternative<std::string>(countFrom->data))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "count_from must be a string: " + field.name);
        field.count_from = stringValue(*countFrom);
    }
    if (const auto* defaultValue = find(*object, "default")) field.default_value = *defaultValue;
    if (const auto* constValue = find(*object, "const")) field.const_value = *constValue;
    if (const auto* minValue = find(*object, "min")) {
        const auto number = parseDoubleValue(*minValue);
        if (!number || !std::isfinite(*number))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "min must be a finite number: " + field.name);
        field.min_value = *number;
    }
    if (const auto* maxValue = find(*object, "max")) {
        const auto number = parseDoubleValue(*maxValue);
        if (!number || !std::isfinite(*number))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "max must be a finite number: " + field.name);
        field.max_value = *number;
    }

    if (const auto* whenValue = find(*object, "when")) {
        const auto* conditionObject = asObject(*whenValue);
        if (!conditionObject)
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "when must be a table/object: " + field.name);
        protoengine::FieldCondition condition;
        if (const auto* conditionField = find(*conditionObject, "field")) {
            if (!std::holds_alternative<std::string>(conditionField->data))
                return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                    "when.field must be a string: " + field.name);
            condition.field = stringValue(*conditionField);
        }
        const bool hasBitSet = find(*conditionObject, "bit_set") != nullptr;
        const bool hasEquals = find(*conditionObject, "equals") != nullptr;
        if (hasBitSet) {
            const auto bit = optionalNumber(*conditionObject, "bit_set");
            if (!bit) return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "invalid when.bit_set: " + field.name);
            condition.bit_set = *bit;
        }
        if (hasEquals) {
            const auto equal = parseSignedValue(*find(*conditionObject, "equals"));
            if (!equal) return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "invalid when.equals: " + field.name);
            condition.equals = *equal;
        }
        if (condition.field.empty() || (!hasBitSet && !hasEquals) || (hasBitSet && hasEquals))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "when must specify field and exactly one of bit_set or equals: " + field.name);
        field.when = condition;
    }

    if (field.type == protoengine::FieldType::Array) {
        const auto* elementType = find(*object, "element_type");
        if (!elementType || !std::holds_alternative<std::string>(elementType->data))
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "array element_type is required and must be a string: " + field.name);
        auto parsedElement = parseFieldType(stringValue(*elementType));
        if (!parsedElement) return Result<protoengine::FieldDefinition>(parsedElement.error());
        field.element_type = parsedElement.value();
        if (find(*object, "element_length")) {
            const auto length = optionalSize(*object, "element_length");
            if (!length) return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "invalid element_length: " + field.name);
            field.element_length = *length;
        }
    }

    if (field.type == protoengine::FieldType::Struct) {
        const auto* children = find(*object, "fields");
        if (!children)
            return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                "struct fields missing: " + field.name);
        auto parsedChildren = parseFields(*children);
        if (!parsedChildren) return Result<protoengine::FieldDefinition>(parsedChildren.error());
        field.children = parsedChildren.take();
    }

    if (field.type == protoengine::FieldType::Enum) {
        if (const auto* base = find(*object, "base")) {
            if (!std::holds_alternative<std::string>(base->data))
                return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                    "enum base must be a field type string: " + field.name);
            auto parsedBase = parseFieldType(stringValue(*base));
            if (!parsedBase) return Result<protoengine::FieldDefinition>(parsedBase.error());
            field.enum_base_type = parsedBase.value();
        }
        if (const auto* values = find(*object, "values")) {
            const auto* enumValues = asObject(*values);
            if (!enumValues)
                return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                    "enum values must be a table/object: " + field.name);
            for (const auto& item : *enumValues) {
                const auto number = parseUnsignedValue(item.second);
                if (!number || *number > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                    return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                        "invalid enum value: " + field.name + "." + item.first);
                field.enum_values.emplace(item.first, static_cast<std::int64_t>(*number));
            }
        }
    }

    if (field.type == protoengine::FieldType::Bitfield) {
        if (const auto* bits = find(*object, "bits")) {
            const auto* bitValues = asObject(*bits);
            if (!bitValues)
                return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                    "bitfield bits must be a table/object: " + field.name);
            for (const auto& item : *bitValues) {
                const auto number = parseUnsignedValue(item.second);
                if (!number || *number > std::numeric_limits<unsigned>::max())
                    return Result<protoengine::FieldDefinition>::failure(ErrorCode::InvalidConfiguration,
                        "invalid bit position: " + field.name + "." + item.first);
                field.bit_positions.emplace(item.first, static_cast<unsigned>(*number));
            }
        }
    }
    return field;
}

Result<std::vector<protoengine::FieldDefinition>> parseFields(const Value& value) {
    const auto* array = asArray(value);
    if (!array)
        return Result<std::vector<protoengine::FieldDefinition>>::failure(ErrorCode::InvalidConfiguration,
            "fields must be an array");
    std::vector<protoengine::FieldDefinition> fields;
    fields.reserve(array->size());
    for (const auto& item : *array) {
        auto field = parseField(item);
        if (!field) return Result<std::vector<protoengine::FieldDefinition>>(field.error());
        fields.push_back(field.take());
    }
    return fields;
}

bool parseChecksumAlgorithm(const std::string& name, commcodec::ChecksumAlgorithm& output) {
    if (name == "crc16" || name == "crc16_modbus" || name == "crc16_ccitt") {
        output = commcodec::ChecksumAlgorithm::Crc16Modbus;
        return true;
    }
    if (name == "crc32") { output = commcodec::ChecksumAlgorithm::Crc32; return true; }
    if (name == "sum16") { output = commcodec::ChecksumAlgorithm::Sum16; return true; }
    if (name == "none") { output = commcodec::ChecksumAlgorithm::None; return true; }
    if (name == "xor8") { output = commcodec::ChecksumAlgorithm::Xor8; return true; }
    return false;
}

bool parseDirection(const std::string& name, protoengine::MessageDirection& output) {
    if (name == "request") { output = protoengine::MessageDirection::Request; return true; }
    if (name == "response") { output = protoengine::MessageDirection::Response; return true; }
    if (name == "both") { output = protoengine::MessageDirection::Both; return true; }
    return false;
}

Result<std::uint64_t> requiredUnsigned(const Object& object, const std::string& key, const std::string& context) {
    const auto* value = find(object, key);
    if (!value)
        return Result<std::uint64_t>::failure(ErrorCode::InvalidConfiguration, context + "." + key + " is required");
    const auto number = parseUnsignedValue(*value);
    if (!number)
        return Result<std::uint64_t>::failure(ErrorCode::InvalidConfiguration, context + "." + key + " must be a non-negative integer or integer string");
    return *number;
}

} // namespace

Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
parseProtocolDefinition(const Value& root, const std::string& source_format) {
    const auto* rootObject = asObject(root);
    if (!rootObject)
        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            ErrorCode::InvalidConfiguration, "root " + source_format + " value must be a table/object");

    const auto* protocolValue = find(*rootObject, "protocol");
    const auto* protocol = protocolValue ? asObject(*protocolValue) : nullptr;
    if (!protocol)
        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            ErrorCode::InvalidConfiguration, "protocol table/object is required");

    auto definition = std::make_shared<protoengine::ProtocolDefinition>();
    auto readProtocolString = [&](const char* key, std::string& target) -> Result<void> {
        if (const auto* value = find(*protocol, key)) {
            if (!std::holds_alternative<std::string>(value->data))
                return Result<void>::failure(ErrorCode::InvalidConfiguration,
                    std::string("protocol.") + key + " must be a string");
            target = stringValue(*value);
        }
        return {};
    };
    for (auto result : {readProtocolString("id", definition->id),
                        readProtocolString("name", definition->name),
                        readProtocolString("version", definition->version),
                        readProtocolString("description", definition->description)}) {
        if (!result) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(result.error());
    }

    if (const auto* framingValue = find(*rootObject, "framing")) {
        const auto* framing = asObject(*framingValue);
        if (!framing)
            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
                ErrorCode::InvalidConfiguration, "framing must be a table/object");

        if (const auto* syncValue = find(*framing, "sync")) {
            if (const auto* syncObject = asObject(*syncValue)) {
                const auto byte = optionalNumber(*syncObject, "byte").value_or(0xA5u);
                if (find(*syncObject, "byte") && !optionalNumber(*syncObject, "byte"))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.sync.byte must be an unsigned byte value");
                if (byte > 0xFFu)
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.sync.byte must fit in one byte");
                const auto repeat = optionalNumber(*syncObject, "repeat").value_or(8u);
                if (find(*syncObject, "repeat") && !optionalNumber(*syncObject, "repeat"))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.sync.repeat must be an integer");
                if (repeat == 0 || repeat > 1024)
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.sync.repeat must be 1..1024");
                definition->frame.sync.assign(static_cast<std::size_t>(repeat), static_cast<commcodec::Byte>(byte));
                if (const auto* allow = find(*syncObject, "allow_short")) {
                    bool enabled = false;
                    if (!boolValue(*allow, enabled))
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "framing.sync.allow_short must be boolean");
                    definition->frame.allow_short_sync = enabled;
                }
            } else if (const auto* syncArray = asArray(*syncValue)) {
                definition->frame.sync.clear();
                for (const auto& byteValue : *syncArray) {
                    const auto byte = parseUnsignedValue(byteValue);
                    if (!byte || *byte > 0xFFu)
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "framing.sync array entries must be byte values");
                    definition->frame.sync.push_back(static_cast<commcodec::Byte>(*byte));
                }
            } else {
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "framing.sync must be a table/object or byte array");
            }
        }

        if (const auto* terminator = find(*framing, "terminator")) {
            const auto number = parseUnsignedValue(*terminator);
            if (!number || *number > 0xFFu)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "framing.terminator must fit in one byte");
            definition->frame.terminator = static_cast<commcodec::Byte>(*number);
        }
        if (find(*framing, "max_frame_size")) {
            const auto max = optionalSize(*framing, "max_frame_size");
            if (!max)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "framing.max_frame_size must be a positive size");
            definition->frame.max_frame_size = *max;
        }
        if (const auto* escapeValue = find(*framing, "escape")) {
            const auto* escape = asObject(*escapeValue);
            if (!escape)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "framing.escape must be a table/object");
            if (const auto* enabledValue = find(*escape, "enabled")) {
                bool enabled = false;
                if (!boolValue(*enabledValue, enabled))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.escape.enabled must be boolean");
                definition->frame.escape_enabled = enabled;
            }
            if (const auto* rulesValue = find(*escape, "rules")) {
                const auto* rules = asArray(*rulesValue);
                if (!rules)
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "framing.escape.rules must be an array");
                for (const auto& item : *rules) {
                    const auto* ruleObject = asObject(item);
                    if (!ruleObject)
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "escape rule items must be tables/objects");
                    const auto* sourceValue = find(*ruleObject, "source");
                    const auto* replacementValue = find(*ruleObject, "replacement");
                    const auto* replacement = replacementValue ? asArray(*replacementValue) : nullptr;
                    if (!sourceValue || !replacement)
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "escape rule requires source and replacement array");
                    const auto source = parseUnsignedValue(*sourceValue);
                    if (!source || *source > 0xFFu)
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "escape source must fit in one byte");
                    commcodec::EscapeRule rule;
                    rule.source = static_cast<commcodec::Byte>(*source);
                    for (const auto& replacementByte : *replacement) {
                        const auto byte = parseUnsignedValue(replacementByte);
                        if (!byte || *byte > 0xFFu)
                            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                                "escape replacement entries must fit in one byte");
                        rule.replacement.push_back(static_cast<commcodec::Byte>(*byte));
                    }
                    definition->frame.escape_rules.push_back(std::move(rule));
                }
            }
        }
    }

    if (const auto* fieldsValue = find(*rootObject, "header_fields")) {
        auto parsed = parseFields(*fieldsValue);
        if (!parsed) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(parsed.error());
        definition->header_fields = parsed.take();
    }

    if (const auto* prefixValue = find(*rootObject, "message_prefix")) {
        const auto* prefix = asArray(*prefixValue);
        if (!prefix)
            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                "message_prefix must be an array");
        for (const auto& item : *prefix) {
            const auto* prefixObject = asObject(item);
            if (!prefixObject)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "message_prefix items must be tables/objects");
            auto field = parseField(item);
            if (!field) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(field.error());
            protoengine::PrefixFieldDefinition prefixField;
            prefixField.field = field.take();
            if (const auto* role = find(*prefixObject, "role")) {
                if (!std::holds_alternative<std::string>(role->data))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "message_prefix.role must be a string");
                const auto roleName = stringValue(*role);
                if (roleName == "group") prefixField.role = protoengine::PrefixRole::CommandGroup;
                else if (roleName == "command") prefixField.role = protoengine::PrefixRole::CommandId;
                else if (roleName == "status") prefixField.role = protoengine::PrefixRole::Status;
                else return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "unknown message_prefix role: " + roleName);
            }
            if (find(*prefixObject, "request_default")) {
                const auto value = optionalNumber(*prefixObject, "request_default");
                if (!value) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "invalid message_prefix.request_default");
                prefixField.request_default = *value;
            } else {
                prefixField.request_default = 1;
            }
            if (find(*prefixObject, "response_default")) {
                const auto value = optionalNumber(*prefixObject, "response_default");
                if (!value) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "invalid message_prefix.response_default");
                prefixField.response_default = *value;
            }
            definition->prefix_fields.push_back(std::move(prefixField));
        }
    }

    if (const auto* checksumValue = find(*rootObject, "checksum")) {
        const auto* checksum = asObject(*checksumValue);
        if (!checksum)
            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                "checksum must be a table/object");
        if (const auto* modeField = find(*checksum, "mode_field")) {
            if (!std::holds_alternative<std::string>(modeField->data))
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "checksum.mode_field must be a string");
            definition->checksum_mode_field = stringValue(*modeField);
        }
        if (find(*checksum, "bytes")) {
            const auto bytes = optionalSize(*checksum, "bytes");
            if (!bytes)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "checksum.bytes must be an integer");
            definition->checksum_bytes = *bytes;
        }
        if (const auto* modesValue = find(*checksum, "modes")) {
            const auto* modes = asObject(*modesValue);
            if (!modes)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "checksum.modes must be a table/object");
            for (const auto& item : *modes) {
                commcodec::ChecksumSpec spec;
                spec.output_size = definition->checksum_bytes;
                spec.byte_order = commcodec::Endian::Little;
                std::string algorithm;
                bool hasInit = false;
                bool hasPolynomial = false;
                bool hasXorOut = false;
                if (const auto* modeObject = asObject(item.second)) {
                    if (const auto* value = find(*modeObject, "algorithm")) {
                        if (!std::holds_alternative<std::string>(value->data))
                            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                                "checksum mode algorithm must be a string");
                        algorithm = stringValue(*value);
                    }
                    if (find(*modeObject, "init")) {
                        const auto n = optionalNumber(*modeObject, "init");
                        if (!n || *n > UINT32_MAX) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "checksum init must fit uint32");
                        spec.init = static_cast<std::uint32_t>(*n); hasInit = true;
                    }
                    if (find(*modeObject, "polynomial")) {
                        const auto n = optionalNumber(*modeObject, "polynomial");
                        if (!n || *n > UINT32_MAX) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "checksum polynomial must fit uint32");
                        spec.polynomial = static_cast<std::uint32_t>(*n); hasPolynomial = true;
                    } else if (find(*modeObject, "poly")) {
                        const auto n = optionalNumber(*modeObject, "poly");
                        if (!n || *n > UINT32_MAX) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "checksum poly must fit uint32");
                        spec.polynomial = static_cast<std::uint32_t>(*n); hasPolynomial = true;
                    }
                    if (find(*modeObject, "xor_out")) {
                        const auto n = optionalNumber(*modeObject, "xor_out");
                        if (!n || *n > UINT32_MAX) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "checksum xor_out must fit uint32");
                        spec.xor_out = static_cast<std::uint32_t>(*n); hasXorOut = true;
                    }
                    if (const auto* order = find(*modeObject, "byte_order")) {
                        if (!std::holds_alternative<std::string>(order->data) ||
                            (stringValue(*order) != "little" && stringValue(*order) != "big"))
                            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                                "checksum byte_order must be little or big");
                        spec.byte_order = stringValue(*order) == "big" ? commcodec::Endian::Big : commcodec::Endian::Little;
                    }
                    if (const auto* reflected = find(*modeObject, "reflected")) {
                        bool value = false;
                        if (!boolValue(*reflected, value))
                            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                                "checksum reflected must be boolean");
                        spec.reflected = value;
                    }
                } else if (std::holds_alternative<std::string>(item.second.data)) {
                    algorithm = stringValue(item.second);
                } else {
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "checksum mode must be an algorithm string or table: " + item.first);
                }
                if (!parseChecksumAlgorithm(algorithm, spec.algorithm))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "unknown checksum algorithm: " + algorithm);
                if (algorithm == "crc16_ccitt") {
                    if (!hasInit) spec.init = 0xFFFFu;
                    if (!hasPolynomial) spec.polynomial = 0x1021u;
                    if (!hasXorOut) spec.xor_out = 0;
                    spec.reflected = false;
                } else if (spec.algorithm == commcodec::ChecksumAlgorithm::Crc32) {
                    if (!hasInit) spec.init = 0xFFFFFFFFu;
                    if (!hasPolynomial) spec.polynomial = 0xEDB88320u;
                    if (!hasXorOut) spec.xor_out = 0xFFFFFFFFu;
                }
                std::uint64_t modeId = 0;
                try {
                    std::size_t parsed = 0;
                    modeId = std::stoull(item.first, &parsed, 0);
                    if (parsed != item.first.size()) throw std::invalid_argument("trailing characters");
                } catch (...) {
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "checksum mode key must be an integer: " + item.first);
                }
                definition->checksum_modes.emplace(modeId, spec);
            }
        }
    }

    if (const auto* commandsValue = find(*rootObject, "commands")) {
        const auto* commands = asArray(*commandsValue);
        if (!commands)
            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                "commands must be an array");
        for (const auto& item : *commands) {
            const auto* commandObject = asObject(item);
            if (!commandObject)
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "command items must be tables/objects");
            protoengine::CommandDefinition command;
            if (const auto* name = find(*commandObject, "name")) {
                if (!std::holds_alternative<std::string>(name->data))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "command name must be a string");
                command.name = stringValue(*name);
            }
            auto group = requiredUnsigned(*commandObject, "group", "command " + command.name);
            if (!group) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(group.error());
            auto commandId = requiredUnsigned(*commandObject, "command", "command " + command.name);
            if (!commandId) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(commandId.error());
            command.group = group.value();
            command.command = commandId.value();

            if (const auto* direction = find(*commandObject, "direction")) {
                if (!std::holds_alternative<std::string>(direction->data) ||
                    !parseDirection(stringValue(*direction), command.direction))
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "invalid command direction: " + command.name);
            }
            if (const auto* fields = find(*commandObject, "fields")) {
                auto parsed = parseFields(*fields);
                if (!parsed) return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(parsed.error());
                command.fields = parsed.take();
            }
            if (const auto* responsesValue = find(*commandObject, "responses")) {
                const auto* responses = asArray(*responsesValue);
                if (!responses)
                    return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                        "command responses must be an array: " + command.name);
                for (const auto& response : *responses) {
                    if (!std::holds_alternative<std::string>(response.data))
                        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                            "command response names must be strings: " + command.name);
                    command.responses.push_back(stringValue(response));
                }
            }
            definition->commands.push_back(std::move(command));
        }
    }

    if (const auto* optionsValue = find(*rootObject, "options")) {
        const auto* options = asObject(*optionsValue);
        if (!options)
            return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                "options must be a table/object");
        if (const auto* unknown = find(*options, "allow_unknown_command")) {
            bool value = false;
            if (!boolValue(*unknown, value))
                return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(ErrorCode::InvalidConfiguration,
                    "options.allow_unknown_command must be boolean");
            definition->allow_unknown_command = value;
        }
    }

    const auto validation = protoengine::ProtocolValidator::validate(*definition);
    if (!validation)
        return Result<std::shared_ptr<const protoengine::ProtocolDefinition>>(validation.error());
    return std::shared_ptr<const protoengine::ProtocolDefinition>(std::move(definition));
}

} // namespace proto_config_detail
