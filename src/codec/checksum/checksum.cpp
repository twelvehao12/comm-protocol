#include "commcodec/checksum.hpp"
namespace commcodec {
Result<Bytes> Checksum::calculate(const Bytes& data, const ChecksumSpec& s) {
    if (s.output_size > 4) return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"checksum output_size must be 0..4");
    if ((s.algorithm == ChecksumAlgorithm::Crc16Modbus || s.algorithm == ChecksumAlgorithm::Sum16) && s.output_size != 2)
        return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"CRC16/SUM16 checksum output_size must be 2");
    if (s.algorithm == ChecksumAlgorithm::Crc32 && s.output_size != 4)
        return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"CRC32 checksum output_size must be 4");
    if (s.algorithm == ChecksumAlgorithm::Xor8 && s.output_size != 1)
        return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"XOR8 checksum output_size must be 1");
    if (s.algorithm == ChecksumAlgorithm::None) return Bytes(s.output_size, 0);
    if (s.algorithm == ChecksumAlgorithm::Xor8) {
        std::uint8_t x=0; for(auto b:data) x ^= b; return Bytes{x};
    }
    std::uint32_t value=s.init;
    if (s.algorithm == ChecksumAlgorithm::Sum16) {
        std::uint32_t sum=0; for(auto b:data) sum += b;
        value=sum & 0xffffu;
    } else if (s.algorithm == ChecksumAlgorithm::Crc16Modbus) {
        value &= 0xffffu;
        for (auto b:data) {
            if (s.reflected) {
                value ^= b;
                for(int i=0;i<8;++i) value = (value & 1u) ? ((value>>1)^s.polynomial) : (value>>1);
            } else {
                value ^= (std::uint32_t(b) << 8);
                for(int i=0;i<8;++i) value = (value & 0x8000u) ? ((value<<1)^s.polynomial) : (value<<1);
                value &= 0xffffu;
            }
        }
        value = (value ^ s.xor_out) & 0xffffu;
    } else if (s.algorithm == ChecksumAlgorithm::Crc32) {
        for (auto b:data) {
            if (s.reflected) {
                value ^= b;
                for(int i=0;i<8;++i) value = (value & 1u) ? ((value>>1)^s.polynomial) : (value>>1);
            } else {
                value ^= (std::uint32_t(b) << 24);
                for(int i=0;i<8;++i) value = (value & 0x80000000u) ? ((value<<1)^s.polynomial) : (value<<1);
            }
        }
        value ^= s.xor_out;
    } else return Result<Bytes>::failure(ErrorCode::Unsupported,"unsupported checksum algorithm");
    Bytes out;
    for(std::size_t i=0;i<s.output_size;++i){std::size_t idx=s.byte_order==Endian::Little?i:(s.output_size-1-i);out.push_back(static_cast<Byte>((value>>(idx*8))&0xff));}
    return out;
}
Result<bool> Checksum::verify(const Bytes& data,const Bytes& expected,const ChecksumSpec& s) {
    if(expected.size()!=s.output_size) return Result<bool>::failure(ErrorCode::LengthMismatch,"checksum field length mismatch");
    if(s.algorithm==ChecksumAlgorithm::None) return true;
    auto actual=calculate(data,s); if(!actual) return Result<bool>(actual.error());
    return actual.value()==expected;
}
}
