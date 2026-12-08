#include "commcodec/byte_writer.hpp"
namespace commcodec {
void ByteWriter::writeU8(std::uint8_t v){data_.push_back(v);}
void ByteWriter::writeU16(std::uint16_t v, Endian e){if(e==Endian::Little){data_.push_back(v&0xff);data_.push_back((v>>8)&0xff);}else{data_.push_back((v>>8)&0xff);data_.push_back(v&0xff);}}
void ByteWriter::writeU32(std::uint32_t v, Endian e){for(int i=0;i<4;++i){int shift=(e==Endian::Little?i:3-i)*8;data_.push_back((v>>shift)&0xff);}}
void ByteWriter::writeU64(std::uint64_t v, Endian e){for(int i=0;i<8;++i){int shift=(e==Endian::Little?i:7-i)*8;data_.push_back((v>>shift)&0xff);}}
void ByteWriter::writeI8(std::int8_t v){writeU8(static_cast<std::uint8_t>(v));}
void ByteWriter::writeI16(std::int16_t v, Endian e){writeU16(static_cast<std::uint16_t>(v),e);}
void ByteWriter::writeI32(std::int32_t v, Endian e){writeU32(static_cast<std::uint32_t>(v),e);}
void ByteWriter::writeBytes(const Bytes& b){data_.insert(data_.end(),b.begin(),b.end());}
void ByteWriter::writeBytes(const std::uint8_t* p,std::size_t n){if(n==0)return;if(p!=nullptr)data_.insert(data_.end(),p,p+n);}
void ByteWriter::writeZeros(std::size_t n){data_.insert(data_.end(),n,0);}
}
