#pragma once
#include "commcodec/types.hpp"
#include "commcodec/frame_codec.hpp"
#include "commcodec/logger.hpp"
#include "commcodec/result.hpp"
#include <deque>

namespace commcodec {
class StreamDecoder {
public:
    explicit StreamDecoder(FrameSpec spec, Logger logger = {});
    Result<void> feed(const Byte* data, std::size_t length);
    Result<void> feed(const Bytes& data) { return feed(data.data(), data.size()); }
    bool hasFrame() const { return !frames_.empty(); }
    bool popFrame(Bytes& body);
    std::size_t queuedFrames() const { return frames_.size(); }
    void reset();
private:
    enum class State { Sync, Body, Escape };
    void append(Byte b);
    void resync(Byte current);
    bool isEscapePrefix(Byte b) const;
    bool consumeEscapeByte(Byte b);
    FrameSpec spec_;
    Logger logger_;
    State state_{State::Sync};
    std::size_t sync_count_{0};
    Bytes current_;
    Bytes pending_escape_;
    std::deque<Bytes> frames_;
};
}
