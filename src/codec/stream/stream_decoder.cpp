#include "commcodec/stream_decoder.hpp"
#include <algorithm>

namespace commcodec {
StreamDecoder::StreamDecoder(FrameSpec spec, Logger logger)
    : spec_(std::move(spec)), logger_(std::move(logger)) {
    current_.reserve(256);
    pending_escape_.reserve(8);
}

void StreamDecoder::reset() {
    state_ = State::Sync;
    sync_count_ = 0;
    current_.clear();
    pending_escape_.clear();
    frames_.clear();
}

bool StreamDecoder::popFrame(Bytes& body) {
    if (frames_.empty()) return false;
    body = std::move(frames_.front());
    frames_.pop_front();
    return true;
}

void StreamDecoder::append(Byte b) {
    current_.push_back(b);
    if (current_.size() > spec_.max_frame_size) {
        logger_.log(LogLevel::Warning, "StreamDecoder", "frame exceeded max_frame_size; resynchronizing");
        current_.clear();
        pending_escape_.clear();
        state_ = State::Sync;
        sync_count_ = 0;
    }
}

void StreamDecoder::resync(Byte current) {
    current_.clear();
    pending_escape_.clear();
    state_ = State::Sync;
    sync_count_ = (!spec_.sync.empty() && current == spec_.sync.front()) ? 1 : 0;
}

bool StreamDecoder::isEscapePrefix(Byte b) const {
    for (const auto& rule : spec_.escape_rules) {
        if (!rule.replacement.empty() && rule.replacement.front() == b) return true;
    }
    return false;
}

bool StreamDecoder::consumeEscapeByte(Byte b) {
    pending_escape_.push_back(b);
    const EscapeRule* exact = nullptr;
    bool has_longer_prefix = false;
    for (const auto& rule : spec_.escape_rules) {
        if (pending_escape_.size() > rule.replacement.size()) continue;
        if (std::equal(pending_escape_.begin(), pending_escape_.end(), rule.replacement.begin())) {
            if (pending_escape_.size() == rule.replacement.size()) exact = &rule;
            else has_longer_prefix = true;
        }
    }
    if (exact && !has_longer_prefix) {
        append(exact->source);
        pending_escape_.clear();
        if (state_ != State::Sync) state_ = State::Body;
        return true;
    }
    if (has_longer_prefix) return true; // Wait for more bytes; a chunk may end mid-escape.
    logger_.log(LogLevel::Warning, "StreamDecoder", "invalid escape sequence; dropping partial frame");
    resync(b);
    return false;
}

Result<void> StreamDecoder::feed(const Byte* data, std::size_t length) {
    if (length && data == nullptr)
        return Result<void>::failure(ErrorCode::InvalidArgument, "feed data is null");
    if (spec_.sync.empty())
        return Result<void>::failure(ErrorCode::InvalidConfiguration, "stream decoder sync sequence is empty");

    const bool repeated_sync = std::all_of(spec_.sync.begin(), spec_.sync.end(),
        [&](Byte b) { return b == spec_.sync.front(); });

    auto consumeBody = [&](Byte b) {
        if (b == spec_.terminator) {
            frames_.push_back(std::move(current_));
            current_.clear();
            pending_escape_.clear();
            state_ = State::Sync;
            sync_count_ = 0;
        } else if (spec_.escape_enabled && isEscapePrefix(b)) {
            pending_escape_.clear();
            pending_escape_.push_back(b);
            const EscapeRule* exact = nullptr;
            bool longer = false;
            for (const auto& rule : spec_.escape_rules) {
                if (rule.replacement.size() == 1 && rule.replacement.front() == b) exact = &rule;
                else if (rule.replacement.size() > 1 && rule.replacement.front() == b) longer = true;
            }
            if (exact && !longer) {
                append(exact->source);
                pending_escape_.clear();
                if (state_ != State::Sync) state_ = State::Body;
            } else {
                state_ = State::Escape;
            }
        } else if (b == spec_.sync.front()) {
            logger_.log(LogLevel::Warning, "StreamDecoder", "unexpected sync inside frame; resynchronizing");
            resync(b);
        } else {
            append(b);
        }
    };

    for (std::size_t i = 0; i < length; ++i) {
        const Byte b = data[i];
        switch (state_) {
        case State::Sync:
            if (repeated_sync) {
                if (b == spec_.sync.front()) {
                    ++sync_count_;
                    continue;
                }
                if (sync_count_ > 0 && (spec_.allow_short_sync || sync_count_ >= spec_.sync.size())) {
                    state_ = State::Body;
                    current_.clear();
                    sync_count_ = 0;
                    consumeBody(b);
                } else {
                    sync_count_ = 0;
                }
            } else {
                if (sync_count_ == 0) {
                    if (b == spec_.sync.front()) sync_count_ = 1;
                } else if (sync_count_ < spec_.sync.size() && b == spec_.sync[sync_count_]) {
                    ++sync_count_;
                    if (sync_count_ == spec_.sync.size()) {
                        state_ = State::Body;
                        current_.clear();
                        sync_count_ = 0;
                    }
                } else {
                    sync_count_ = (b == spec_.sync.front()) ? 1 : 0;
                }
            }
            break;
        case State::Body:
            consumeBody(b);
            break;
        case State::Escape:
            consumeEscapeByte(b);
            break;
        }
    }
    return {};
}
}
