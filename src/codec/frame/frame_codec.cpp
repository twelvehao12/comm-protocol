#include "commcodec/frame_codec.hpp"
#include <algorithm>
namespace commcodec {
Result<Bytes> FrameCodec::wrap(const Bytes& body) const {
    if(spec_.sync.empty()) return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"frame sync sequence is empty");
    if(body.size()>spec_.max_frame_size) return Result<Bytes>::failure(ErrorCode::LengthMismatch,"frame body exceeds max_frame_size");
    auto escaped=spec_.escape_enabled?escape_.encode(body):Result<Bytes>(body);
    if(!escaped) return Result<Bytes>(escaped.error());
    for(Byte b:escaped.value()){
        if(b==spec_.terminator || b==spec_.sync.front())
            return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"escape rules do not protect frame control byte(s)");
    }
    Bytes out=spec_.sync; out.insert(out.end(),escaped.value().begin(),escaped.value().end()); out.push_back(spec_.terminator);
    return out;
}
Result<Bytes> FrameCodec::unwrap(const Bytes& frame) const {
    if(spec_.sync.empty()) return Result<Bytes>::failure(ErrorCode::InvalidConfiguration,"frame sync sequence is empty");
    if(frame.size()<2) return Result<Bytes>::failure(ErrorCode::InvalidFrame,"frame is too short");
    if(frame.back()!=spec_.terminator) return Result<Bytes>::failure(ErrorCode::InvalidFrame,"frame terminator missing");
    std::size_t sync_length=spec_.sync.size();
    const bool repeated_sync=std::all_of(spec_.sync.begin(),spec_.sync.end(),[&](Byte b){return b==spec_.sync.front();});
    if(repeated_sync && spec_.allow_short_sync){
        sync_length=0;while(sync_length<frame.size()-1 && frame[sync_length]==spec_.sync.front())++sync_length;
        if(sync_length==0)return Result<Bytes>::failure(ErrorCode::InvalidFrame,"sync byte missing");
    }else{
        if(frame.size()<spec_.sync.size()+1)return Result<Bytes>::failure(ErrorCode::InvalidFrame,"frame is shorter than sync and terminator");
        if(!std::equal(spec_.sync.begin(),spec_.sync.end(),frame.begin()))return Result<Bytes>::failure(ErrorCode::InvalidFrame,"sync bytes do not match");
    }
    if(sync_length>=frame.size())return Result<Bytes>::failure(ErrorCode::InvalidFrame,"frame has no terminator after sync");
    Bytes encoded(frame.begin()+static_cast<std::ptrdiff_t>(sync_length),frame.end()-1);
    for(Byte b:encoded){
        if(b==spec_.terminator || b==spec_.sync.front())
            return Result<Bytes>::failure(ErrorCode::InvalidFrame,"unescaped frame control byte found inside body");
    }
    auto decoded=spec_.escape_enabled?escape_.decode(encoded):Result<Bytes>(encoded);
    if(!decoded)return Result<Bytes>(decoded.error());
    if(decoded.value().size()>spec_.max_frame_size)return Result<Bytes>::failure(ErrorCode::LengthMismatch,"decoded frame exceeds max_frame_size");
    return decoded;
}
}
