#include "commcodec/escape_codec.hpp"
#include <algorithm>
namespace commcodec {
Result<Bytes> EscapeCodec::encode(const Bytes& input) const {
    Bytes out; out.reserve(input.size());
    for(Byte b:input){ bool found=false; for(const auto& r:rules_) if(r.source==b){out.insert(out.end(),r.replacement.begin(),r.replacement.end());found=true;break;} if(!found) out.push_back(b); }
    return out;
}
Result<Bytes> EscapeCodec::decode(const Bytes& input) const {
    Bytes out; out.reserve(input.size());
    for(std::size_t i=0;i<input.size();){
        bool found=false;
        for(const auto& r:rules_){
            if(!r.replacement.empty() && i+r.replacement.size()<=input.size() &&
               std::equal(r.replacement.begin(),r.replacement.end(),input.begin()+static_cast<std::ptrdiff_t>(i))){
                out.push_back(r.source); i+=r.replacement.size(); found=true; break;
            }
        }
        if(!found){
            bool reserved_prefix=false;
            for(const auto& r:rules_){
                if(!r.replacement.empty() && r.replacement.front()==input[i]){
                    reserved_prefix=true;
                    if(i+r.replacement.size()>input.size() &&
                       std::equal(input.begin()+static_cast<std::ptrdiff_t>(i),input.end(),r.replacement.begin()))
                        return Result<Bytes>::failure(ErrorCode::InvalidEscape,"truncated escape sequence");
                }
            }
            if(reserved_prefix)return Result<Bytes>::failure(ErrorCode::InvalidEscape,"unknown escape sequence");
            out.push_back(input[i++]);
        }
    }
    return out;
}
}
