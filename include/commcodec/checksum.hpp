#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include <cstdint>

namespace commcodec {
enum class ChecksumAlgorithm { None, Crc16Modbus, Crc32, Sum16, Xor8 };
struct ChecksumSpec {
    ChecksumAlgorithm algorithm{ChecksumAlgorithm::Crc16Modbus};
    std::uint32_t init{0};
    std::uint32_t polynomial{0xA001};
    std::uint32_t xor_out{0};
    Endian byte_order{Endian::Little};
    bool reflected{true};
    std::size_t output_size{2};
};
class Checksum {
public:
    static Result<Bytes> calculate(const Bytes& data, const ChecksumSpec& spec);
    static Result<bool> verify(const Bytes& data, const Bytes& expected, const ChecksumSpec& spec);
};
}
