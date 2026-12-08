#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include "protoengine/value.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace protoengine {
enum class FieldType { U8,U16,U32,U64,I8,I16,I32,I64,F32,F64,Bytes,String,Bcd,Enum,Bitfield,Struct,Array,Remaining };
struct FieldCondition {
    std::string field;
    std::optional<std::uint64_t> bit_set;
    std::optional<std::int64_t> equals;
};
struct FieldDefinition {
    std::string name;
    FieldType type{FieldType::U8};
    commcodec::Endian endian{commcodec::Endian::Little};
    std::optional<std::size_t> length;
    std::string length_from;
    std::string count_from;
    std::optional<Value> default_value;
    std::optional<Value> const_value;
    std::optional<double> min_value;
    std::optional<double> max_value;
    std::optional<FieldCondition> when;
    FieldType element_type{FieldType::U8};
    FieldType enum_base_type{FieldType::U8};
    std::optional<std::size_t> element_length;
    std::vector<FieldDefinition> children;
    std::map<std::string,std::int64_t> enum_values;
    std::map<std::string,unsigned> bit_positions;
};

class SchemaCodec {
public:
    commcodec::Result<commcodec::Bytes> encode(
        const std::vector<FieldDefinition>& schema,
        const FieldMap& values) const;
    commcodec::Result<FieldMap> decode(
        const std::vector<FieldDefinition>& schema,
        const commcodec::Bytes& bytes,
        std::size_t& consumed) const;
};
}
