#pragma once
#include "commcodec/logger.hpp"
#include "commcodec/stream_decoder.hpp"
#include "protoengine/decoded_message.hpp"
#include "protoengine/protocol_definition.hpp"
#include <memory>
#include <deque>
#include <string>
#include <vector>

namespace protoengine {
class ProtocolEngine {
public:
    explicit ProtocolEngine(std::shared_ptr<const ProtocolDefinition> definition,
                            commcodec::Logger logger = {});
    commcodec::Result<commcodec::Bytes> encode(
        const std::string& command_name,
        const FieldMap& fields = {},
        const FieldMap& header_overrides = {}) const;
    commcodec::Result<DecodedMessage> decode(const commcodec::Bytes& frame) const;
    commcodec::Result<DecodedMessage> decodeBody(const commcodec::Bytes& unescaped_body) const;
    commcodec::Result<void> feed(const commcodec::Bytes& chunk);
    bool popDecoded(DecodedMessage& message);
    void resetStream();
    const ProtocolDefinition& definition() const { return *definition_; }
private:
    commcodec::Result<DecodedMessage> decodeBodyInternal(const commcodec::Bytes& body) const;
    std::shared_ptr<const ProtocolDefinition> definition_;
    commcodec::Logger logger_;
    commcodec::FrameCodec frame_codec_;
    commcodec::StreamDecoder stream_decoder_;
    std::deque<DecodedMessage> decoded_queue_;
};
}
