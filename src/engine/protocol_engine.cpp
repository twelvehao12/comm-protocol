#include "protoengine/protocol_engine.hpp"
#include "protoengine/schema.hpp"
#include "protoengine/protocol_validator.hpp"
#include "commcodec/checksum.hpp"
#include <algorithm>
#include <stdexcept>

namespace protoengine {
namespace {
std::uint64_t unsignedValue(const Value& v,std::uint64_t fallback=0){if(auto p=std::get_if<std::uint64_t>(&v.data))return *p;if(auto p=std::get_if<std::int64_t>(&v.data))return static_cast<std::uint64_t>(*p);if(auto p=std::get_if<bool>(&v.data))return *p?1:0;return fallback;}
const CommandDefinition* findByName(const ProtocolDefinition& d,const std::string& name){for(const auto& c:d.commands)if(c.name==name)return &c;return nullptr;}
commcodec::Bytes slice(const commcodec::Bytes& b,std::size_t begin,std::size_t end){return commcodec::Bytes(b.begin()+static_cast<std::ptrdiff_t>(begin),b.begin()+static_cast<std::ptrdiff_t>(end));}
}
ProtocolEngine::ProtocolEngine(std::shared_ptr<const ProtocolDefinition> definition,commcodec::Logger logger)
    : definition_(std::move(definition)), logger_(std::move(logger)),
      frame_codec_(definition_?definition_->frame:commcodec::FrameSpec{}),
      stream_decoder_(definition_?definition_->frame:commcodec::FrameSpec{},logger_) {
    if(!definition_) throw std::invalid_argument("ProtocolEngine requires a non-null definition");
    auto validation = ProtocolValidator::validate(*definition_);
    if(!validation) throw std::invalid_argument("invalid protocol definition: " + validation.error().message);
}

commcodec::Result<commcodec::Bytes> ProtocolEngine::encode(const std::string& command_name,const FieldMap& fields,const FieldMap& header_overrides) const {
    const auto* command=findByName(*definition_,command_name);
    if(!command)return commcodec::Result<commcodec::Bytes>::failure(commcodec::ErrorCode::UnknownCommand,"unknown command name: "+command_name);
    if(command->direction==MessageDirection::Response && fields.empty()) {
        // Empty response fields are valid; status defaults to zero.
    }
    FieldMap header_values=header_overrides;
    SchemaCodec schema;
    auto header_result=schema.encode(definition_->header_fields,header_values);
    if(!header_result)return commcodec::Result<commcodec::Bytes>(header_result.error());
    std::size_t header_effective_size=0;
    auto effective_header=schema.decode(definition_->header_fields,header_result.value(),header_effective_size);
    if(!effective_header)return commcodec::Result<commcodec::Bytes>(effective_header.error());

    FieldMap prefix_values=fields;
    for(const auto& pf:definition_->prefix_fields){
        if(pf.role==PrefixRole::CommandGroup)prefix_values[pf.field.name]=Value(command->group);
        else if(pf.role==PrefixRole::CommandId)prefix_values[pf.field.name]=Value(command->command);
        else if(pf.role==PrefixRole::Status){
            auto it=fields.find(pf.field.name);
            if(it==fields.end())prefix_values[pf.field.name]=Value(command->direction==MessageDirection::Response?pf.response_default:pf.request_default);
        }
    }
    auto prefix_result=schema.encode([&](){std::vector<FieldDefinition> v;for(const auto& p:definition_->prefix_fields)v.push_back(p.field);return v;}(),prefix_values);
    if(!prefix_result)return commcodec::Result<commcodec::Bytes>(prefix_result.error());
    auto payload_fields=schema.encode(command->fields,fields);
    if(!payload_fields)return commcodec::Result<commcodec::Bytes>(payload_fields.error());

    commcodec::Bytes protected_data=header_result.value();
    protected_data.insert(protected_data.end(),prefix_result.value().begin(),prefix_result.value().end());
    protected_data.insert(protected_data.end(),payload_fields.value().begin(),payload_fields.value().end());

    std::uint64_t mode=0;if(!definition_->checksum_mode_field.empty()){auto mode_it=effective_header.value().find(definition_->checksum_mode_field);if(mode_it!=effective_header.value().end())mode=unsignedValue(mode_it->second,0);}
    auto cs_it=definition_->checksum_modes.find(mode);if(cs_it==definition_->checksum_modes.end())return commcodec::Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidConfiguration,"no checksum mode configured for value "+std::to_string(mode));
    auto cs=cs_it->second;cs.output_size=definition_->checksum_bytes;
    auto checksum=commcodec::Checksum::calculate(protected_data,cs);if(!checksum)return commcodec::Result<commcodec::Bytes>(checksum.error());
    protected_data.insert(protected_data.end(),checksum.value().begin(),checksum.value().end());
    auto frame=frame_codec_.wrap(protected_data);
    if(frame)logger_.log(commcodec::LogLevel::Debug,"ProtocolEngine","encoded command "+command_name+" into "+std::to_string(frame.value().size())+" bytes");
    return frame;
}

commcodec::Result<DecodedMessage> ProtocolEngine::decode(const commcodec::Bytes& frame) const {
    auto body=frame_codec_.unwrap(frame);if(!body)return commcodec::Result<DecodedMessage>(body.error());return decodeBodyInternal(body.value());
}
commcodec::Result<DecodedMessage> ProtocolEngine::decodeBody(const commcodec::Bytes& body) const {return decodeBodyInternal(body);}

commcodec::Result<DecodedMessage> ProtocolEngine::decodeBodyInternal(const commcodec::Bytes& body) const {
    if(body.size()>definition_->frame.max_frame_size)return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::LengthMismatch,"PHY1 body exceeds max_frame_size");
    if(body.size()<definition_->checksum_bytes)return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::InvalidFrame,"PHY1 body shorter than checksum field");
    auto protected_data=slice(body,0,body.size()-definition_->checksum_bytes);
    auto checksum_bytes=slice(body,body.size()-definition_->checksum_bytes,body.size());
    SchemaCodec schema;std::size_t header_consumed=0;
    auto header=schema.decode(definition_->header_fields,protected_data,header_consumed);
    if(!header)return commcodec::Result<DecodedMessage>(header.error());
    if(header_consumed>protected_data.size())return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::InvalidFrame,"header length exceeds packet length");
    std::uint64_t mode=0;if(!definition_->checksum_mode_field.empty()){auto mode_it=header.value().find(definition_->checksum_mode_field);if(mode_it==header.value().end())return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::InvalidConfiguration,"checksum mode field not present in decoded header");mode=unsignedValue(mode_it->second,0);}auto cs_it=definition_->checksum_modes.find(mode);if(cs_it==definition_->checksum_modes.end())return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::InvalidConfiguration,"unknown checksum mode: "+std::to_string(mode));
    auto cs=cs_it->second;cs.output_size=definition_->checksum_bytes;
    auto valid=commcodec::Checksum::verify(protected_data,checksum_bytes,cs);if(!valid)return commcodec::Result<DecodedMessage>(valid.error());
    if(!valid.value())return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::ChecksumMismatch,"packet checksum mismatch");

    auto payload=slice(protected_data,header_consumed,protected_data.size());
    std::vector<FieldDefinition> prefix_schema;for(const auto& p:definition_->prefix_fields)prefix_schema.push_back(p.field);
    std::size_t prefix_consumed=0;auto prefix=schema.decode(prefix_schema,payload,prefix_consumed);if(!prefix)return commcodec::Result<DecodedMessage>(prefix.error());
    std::uint64_t group=0,cmd=0,status=0;
    for(const auto& pf:definition_->prefix_fields){auto it=prefix.value().find(pf.field.name);if(it==prefix.value().end())continue;auto v=unsignedValue(it->second);if(pf.role==PrefixRole::CommandGroup)group=v;else if(pf.role==PrefixRole::CommandId)cmd=v;else if(pf.role==PrefixRole::Status)status=v;}
    auto data_payload=slice(payload,prefix_consumed,payload.size());
    std::vector<const CommandDefinition*> candidates;for(const auto& c:definition_->commands)if(c.group==group&&c.command==cmd)candidates.push_back(&c);
    DecodedMessage message;message.protocol_id=definition_->id;message.group=group;message.command=cmd;message.status=status;message.header=header.value();message.raw_payload=payload;message.checksum_valid=true;
    if(candidates.empty()){
        if(!definition_->allow_unknown_command)return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::UnknownCommand,"unknown command group/id");
        message.command_name="unknown";message.known_command=false;message.fields["raw_data"]=Value(data_payload);return message;
    }
    const CommandDefinition* selected=nullptr;FieldMap selected_fields;
    for(const auto* candidate:candidates){std::size_t used=0;auto decoded=schema.decode(candidate->fields,data_payload,used);if(decoded && used==data_payload.size()){
        if(selected){return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::InvalidConfiguration,"ambiguous command schema for group/id");}
        selected=candidate;selected_fields=decoded.take();
    }}
    if(!selected){
        if(!definition_->allow_unknown_command)return commcodec::Result<DecodedMessage>::failure(commcodec::ErrorCode::UnknownCommand,"command schema did not match payload");
        message.command_name="unknown";message.known_command=false;message.fields["raw_data"]=Value(data_payload);return message;
    }
    message.command_name=selected->name;message.direction=selected->direction;message.fields=std::move(selected_fields);message.known_command=true;
    logger_.log(commcodec::LogLevel::Debug,"ProtocolEngine","decoded command "+message.command_name);
    return message;
}

commcodec::Result<void> ProtocolEngine::feed(const commcodec::Bytes& chunk){
    auto r=stream_decoder_.feed(chunk);if(!r)return r;commcodec::Bytes body;while(stream_decoder_.popFrame(body)){auto decoded=decodeBodyInternal(body);if(!decoded){logger_.log(commcodec::LogLevel::Warning,"ProtocolEngine","discarding invalid stream frame: "+decoded.error().message);continue;}decoded_queue_.push_back(decoded.take());}return {};
}
bool ProtocolEngine::popDecoded(DecodedMessage& message){if(decoded_queue_.empty())return false;message=std::move(decoded_queue_.front());decoded_queue_.pop_front();return true;}
void ProtocolEngine::resetStream(){stream_decoder_.reset();decoded_queue_.clear();}
}
