#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include <cstddef>
#include <utility>

namespace commcodec {
class ByteWriter {
public:
    explicit ByteWriter(std::size_t reserve = 0) { data_.reserve(reserve); }
    void writeU8(std::uint8_t value);
    void writeU16(std::uint16_t value, Endian endian = Endian::Little);
    void writeU32(std::uint32_t value, Endian endian = Endian::Little);
    void writeU64(std::uint64_t value, Endian endian = Endian::Little);
    void writeI8(std::int8_t value);
    void writeI16(std::int16_t value, Endian endian = Endian::Little);
    void writeI32(std::int32_t value, Endian endian = Endian::Little);
    void writeBytes(const Bytes& bytes);
    void writeBytes(const std::uint8_t* data, std::size_t length);
    void writeZeros(std::size_t count);
    const Bytes& data() const { return data_; }
    Bytes take() { return std::move(data_); }
    std::size_t size() const { return data_.size(); }
private:
    Bytes data_;
};
}
