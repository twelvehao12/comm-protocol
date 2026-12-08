#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include <cstddef>

namespace commcodec {
class ByteReader {
public:
    explicit ByteReader(const Bytes& data) : data_(data) {}
    ByteReader(const Byte* data, std::size_t size) {
        if (data != nullptr && size != 0) data_.assign(data, data + size);
    }

    std::size_t position() const { return pos_; }
    std::size_t remaining() const { return data_.size() - pos_; }
    bool empty() const { return remaining() == 0; }
    const Bytes& data() const { return data_; }

    Result<std::uint8_t> readU8();
    Result<std::uint16_t> readU16(Endian endian = Endian::Little);
    Result<std::uint32_t> readU32(Endian endian = Endian::Little);
    Result<std::uint64_t> readU64(Endian endian = Endian::Little);
    Result<std::int8_t> readI8();
    Result<std::int16_t> readI16(Endian endian = Endian::Little);
    Result<std::int32_t> readI32(Endian endian = Endian::Little);
    Result<Bytes> readBytes(std::size_t length);
    Result<void> skip(std::size_t length);
    Result<void> seek(std::size_t position);
private:
    Bytes data_;
    std::size_t pos_{0};
};
}
