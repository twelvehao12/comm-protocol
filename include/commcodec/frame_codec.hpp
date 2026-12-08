#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include "commcodec/escape_codec.hpp"
#include <cstddef>
#include <utility>
namespace commcodec {
struct FrameSpec {
    Bytes sync{0xA5,0xA5,0xA5,0xA5,0xA5,0xA5,0xA5,0xA5};
    Byte terminator{0x5A};
    std::vector<EscapeRule> escape_rules;
    std::size_t max_frame_size{65536};
    bool escape_enabled{true};
    bool allow_short_sync{false};
};
class FrameCodec {
public:
    explicit FrameCodec(FrameSpec spec) : spec_(std::move(spec)), escape_(spec_.escape_rules) {}
    Result<Bytes> wrap(const Bytes& unescaped_body) const;
    Result<Bytes> unwrap(const Bytes& complete_frame) const;
    const FrameSpec& spec() const { return spec_; }
private:
    FrameSpec spec_;
    EscapeCodec escape_;
};
}
