#include "commcodec/byte_reader.hpp"

namespace commcodec {
Result<std::uint8_t> ByteReader::readU8() {
    if (remaining() < 1) return Result<std::uint8_t>::failure(ErrorCode::BufferTooSmall, "readU8: no data");
    return data_[pos_++];
}
Result<std::uint16_t> ByteReader::readU16(Endian e) {
    if (remaining() < 2) return Result<std::uint16_t>::failure(ErrorCode::BufferTooSmall, "readU16: insufficient data");
    std::uint16_t v = e == Endian::Little ? std::uint16_t(data_[pos_]) | (std::uint16_t(data_[pos_+1]) << 8)
                                          : (std::uint16_t(data_[pos_]) << 8) | data_[pos_+1];
    pos_ += 2; return v;
}
Result<std::uint32_t> ByteReader::readU32(Endian e) {
    if (remaining() < 4) return Result<std::uint32_t>::failure(ErrorCode::BufferTooSmall, "readU32: insufficient data");
    std::uint32_t v = 0;
    if (e == Endian::Little) for (int i=3;i>=0;--i) v=(v<<8)|data_[pos_+i];
    else for (int i=0;i<4;++i) v=(v<<8)|data_[pos_+i];
    pos_ += 4; return v;
}
Result<std::uint64_t> ByteReader::readU64(Endian e) {
    if (remaining() < 8) return Result<std::uint64_t>::failure(ErrorCode::BufferTooSmall, "readU64: insufficient data");
    std::uint64_t v = 0;
    if (e == Endian::Little) for (int i=7;i>=0;--i) v=(v<<8)|data_[pos_+i];
    else for (int i=0;i<8;++i) v=(v<<8)|data_[pos_+i];
    pos_ += 8; return v;
}
Result<std::int8_t> ByteReader::readI8() { auto r=readU8(); if(!r) return Result<std::int8_t>(r.error()); return static_cast<std::int8_t>(r.value()); }
Result<std::int16_t> ByteReader::readI16(Endian e) { auto r=readU16(e); if(!r) return Result<std::int16_t>(r.error()); return static_cast<std::int16_t>(r.value()); }
Result<std::int32_t> ByteReader::readI32(Endian e) { auto r=readU32(e); if(!r) return Result<std::int32_t>(r.error()); return static_cast<std::int32_t>(r.value()); }
Result<Bytes> ByteReader::readBytes(std::size_t n) {
    if (remaining() < n) return Result<Bytes>::failure(ErrorCode::BufferTooSmall, "readBytes: insufficient data");
    Bytes out(data_.begin()+static_cast<std::ptrdiff_t>(pos_), data_.begin()+static_cast<std::ptrdiff_t>(pos_+n));
    pos_ += n; return out;
}
Result<void> ByteReader::skip(std::size_t n) { if(remaining()<n) return Result<void>::failure(ErrorCode::BufferTooSmall,"skip: insufficient data"); pos_+=n; return {}; }
Result<void> ByteReader::seek(std::size_t p) { if(p>data_.size()) return Result<void>::failure(ErrorCode::OutOfRange,"seek: position out of range"); pos_=p; return {}; }
}
