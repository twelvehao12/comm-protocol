#include "protoengine/schema.hpp"
#include "commcodec/byte_reader.hpp"
#include "commcodec/byte_writer.hpp"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <limits>

namespace protoengine {
namespace {
using commcodec::ByteReader; using commcodec::ByteWriter; using commcodec::Result;

bool conditionMatches(const FieldDefinition& f, const FieldMap& ctx) {
    if (!f.when) return true;
    auto it=ctx.find(f.when->field); if(it==ctx.end()) return false;
    auto asUnsigned=[](const Value& v)->std::uint64_t {
        if(auto p=std::get_if<std::uint64_t>(&v.data)) return *p;
        if(auto p=std::get_if<std::int64_t>(&v.data)) return static_cast<std::uint64_t>(*p);
        if(auto p=std::get_if<bool>(&v.data)) return *p?1:0;
        return 0;
    };
    if(f.when->bit_set) return (asUnsigned(it->second) & *f.when->bit_set)!=0;
    if(f.when->equals) {
        if(auto p=std::get_if<std::int64_t>(&it->second.data)) return *p==*f.when->equals;
        if(auto p=std::get_if<std::uint64_t>(&it->second.data)) return *p==static_cast<std::uint64_t>(*f.when->equals);
        return false;
    }
    return false;
}

Result<std::uint64_t> asUnsigned(const Value& v, const std::string& name) {
    if(auto p=std::get_if<std::uint64_t>(&v.data)) return *p;
    if(auto p=std::get_if<std::int64_t>(&v.data)) { if(*p<0) return Result<std::uint64_t>::failure(commcodec::ErrorCode::OutOfRange,name+" must be non-negative"); return static_cast<std::uint64_t>(*p); }
    if(auto p=std::get_if<bool>(&v.data)) return *p?1u:0u;
    return Result<std::uint64_t>::failure(commcodec::ErrorCode::TypeMismatch,name+" must be an integer");
}
Result<std::int64_t> asSigned(const Value& v,const std::string& name) {
    if(auto p=std::get_if<std::int64_t>(&v.data)) return *p;
    if(auto p=std::get_if<std::uint64_t>(&v.data)) { if(*p>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return Result<std::int64_t>::failure(commcodec::ErrorCode::OutOfRange,name+" exceeds signed range"); return static_cast<std::int64_t>(*p); }
    return Result<std::int64_t>::failure(commcodec::ErrorCode::TypeMismatch,name+" must be an integer");
}
Result<commcodec::Bytes> asBytes(const Value& v,const std::string& name) {
    if(auto p=std::get_if<commcodec::Bytes>(&v.data)) return *p;
    if(auto p=std::get_if<std::string>(&v.data)) {
        const bool separated = p->find_first_of(" \t\r\n:-,") != std::string::npos;
        commcodec::Bytes out;
        if (separated) {
            std::string token;
            auto flush = [&]() -> bool {
                if (token.empty()) return true;
                if (token.rfind("0x",0)==0 || token.rfind("0X",0)==0) token.erase(0,2);
                if (token.size()!=2) return false;
                try { std::size_t parsed=0;auto value=std::stoul(token,&parsed,16);if(parsed!=token.size()||value>0xFFu)return false;out.push_back(static_cast<std::uint8_t>(value)); }
                catch (...) { return false; }
                token.clear();
                return true;
            };
            for (char c : *p) {
                if (std::isspace(static_cast<unsigned char>(c)) || c==':' || c=='-' || c==',') {
                    if (!flush()) return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidArgument,name+" contains invalid hex token");
                } else token.push_back(c);
            }
            if (!flush()) return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidArgument,name+" contains invalid hex token");
        } else {
            std::string compact=*p;
            if (compact.rfind("0x",0)==0 || compact.rfind("0X",0)==0) compact.erase(0,2);
            if (compact.size()%2) return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidArgument,name+" hex string must have even number of digits");
            out.reserve(compact.size()/2);
            for(std::size_t i=0;i<compact.size();i+=2){
                try { const auto token=compact.substr(i,2);std::size_t parsed=0;auto value=std::stoul(token,&parsed,16);if(parsed!=token.size()||value>0xFFu)return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidArgument,name+" contains invalid hex");out.push_back(static_cast<std::uint8_t>(value)); }
                catch (...) { return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::InvalidArgument,name+" contains invalid hex"); }
            }
        }
        return out;
    }
    if(auto p=std::get_if<Value::Array>(&v.data)) {
        commcodec::Bytes out;
        for(const auto& x:*p){auto n=asUnsigned(x,name);if(!n||n.value()>255)return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::OutOfRange,name+" byte array item out of range");out.push_back(static_cast<std::uint8_t>(n.value()));}
        return out;
    }
    return Result<commcodec::Bytes>::failure(commcodec::ErrorCode::TypeMismatch,name+" must be bytes, hex string, or integer array");
}
std::size_t resolveLength(const FieldDefinition& f,const FieldMap& ctx,std::size_t fallback=0) {
    if(f.length) return *f.length;
    if(!f.length_from.empty()){auto it=ctx.find(f.length_from);if(it!=ctx.end()){auto n=asUnsigned(it->second,f.length_from);if(n && n.value()<=static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))return static_cast<std::size_t>(n.value());return std::numeric_limits<std::size_t>::max();}}
    return fallback;
}

Result<void> encodeFields(const std::vector<FieldDefinition>& schema,const FieldMap& values,FieldMap& context,ByteWriter& w);
Result<void> encodeOne(const FieldDefinition& f,const Value& value,FieldMap& context,ByteWriter& w) {
    auto checkRange=[&](double n)->Result<void>{if(f.min_value && n<*f.min_value)return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" below minimum");if(f.max_value&&n>*f.max_value)return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" above maximum");return {};};
    switch(f.type){
    case FieldType::U8: case FieldType::U16: case FieldType::U32: case FieldType::U64: {
        auto n=asUnsigned(value,f.name);if(!n)return Result<void>(n.error());
        unsigned bits=f.type==FieldType::U8?8:f.type==FieldType::U16?16:f.type==FieldType::U32?32:64;
        if(bits<64 && n.value()>((std::uint64_t(1)<<bits)-1))return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" exceeds field width");
        auto r=checkRange(static_cast<double>(n.value()));if(!r)return r;
        if(bits==8)w.writeU8(static_cast<std::uint8_t>(n.value()));else if(bits==16)w.writeU16(static_cast<std::uint16_t>(n.value()),f.endian);else if(bits==32)w.writeU32(static_cast<std::uint32_t>(n.value()),f.endian);else w.writeU64(n.value(),f.endian);break;
    }
    case FieldType::I8: case FieldType::I16: case FieldType::I32: case FieldType::I64: {
        auto n=asSigned(value,f.name);if(!n)return Result<void>(n.error());unsigned bits=f.type==FieldType::I8?8:f.type==FieldType::I16?16:f.type==FieldType::I32?32:64;
        if(bits<64){auto lo=-(std::int64_t(1)<<(bits-1));auto hi=(std::int64_t(1)<<(bits-1))-1;if(n.value()<lo||n.value()>hi)return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" exceeds field width");}
        auto r=checkRange(static_cast<double>(n.value()));if(!r)return r;
        if(bits==8)w.writeI8(static_cast<std::int8_t>(n.value()));else if(bits==16)w.writeI16(static_cast<std::int16_t>(n.value()),f.endian);else if(bits==32)w.writeI32(static_cast<std::int32_t>(n.value()),f.endian);else w.writeU64(static_cast<std::uint64_t>(n.value()),f.endian);break;
    }
    case FieldType::F32: case FieldType::F64: {
        double d=0;if(auto p=std::get_if<double>(&value.data))d=*p;else if(auto p=std::get_if<std::int64_t>(&value.data))d=static_cast<double>(*p);else if(auto p=std::get_if<std::uint64_t>(&value.data))d=static_cast<double>(*p);else return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" must be numeric");
        auto r=checkRange(d);if(!r)return r;
        if(f.type==FieldType::F32){float x=static_cast<float>(d);std::uint32_t u;std::memcpy(&u,&x,4);w.writeU32(u,f.endian);}else{std::uint64_t u;std::memcpy(&u,&d,8);w.writeU64(u,f.endian);}break;
    }
    case FieldType::Bytes: case FieldType::Remaining: {
        auto b=asBytes(value,f.name);if(!b)return Result<void>(b.error());
        if(f.length && b.value().size()!=*f.length)return Result<void>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" has unexpected byte length");
        if(!f.length_from.empty()){
            if(context.find(f.length_from)==context.end())return Result<void>::failure(commcodec::ErrorCode::MissingField,f.name+" length field missing: "+f.length_from);
            auto expected=resolveLength(f,context);if(b.value().size()!=expected)return Result<void>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" length does not match "+f.length_from);
        }
        w.writeBytes(b.value());break;
    }
    case FieldType::String: {
        auto p=std::get_if<std::string>(&value.data);if(!p)return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" must be a string");
        std::size_t target=f.length.value_or(p->size());if(!f.length_from.empty()){
            if(context.find(f.length_from)==context.end())return Result<void>::failure(commcodec::ErrorCode::MissingField,f.name+" length field missing: "+f.length_from);
            target=resolveLength(f,context);
            if(target==std::numeric_limits<std::size_t>::max())return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" dynamic string length is out of range");
        }
        if(p->size()>target)return Result<void>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" exceeds configured string length");
        w.writeBytes(reinterpret_cast<const std::uint8_t*>(p->data()),p->size());if(target>p->size())w.writeZeros(target-p->size());break;
    }
    case FieldType::Bcd: {
        auto n=asUnsigned(value,f.name);if(!n)return Result<void>(n.error());if(n.value()>99)return Result<void>::failure(commcodec::ErrorCode::OutOfRange,f.name+" BCD value must be 0..99");
        std::uint8_t b=static_cast<std::uint8_t>(((n.value()/10)<<4)|(n.value()%10));w.writeU8(b);break;
    }
    case FieldType::Enum: {
        std::uint64_t n=0;if(auto p=std::get_if<std::string>(&value.data)){auto it=f.enum_values.find(*p);if(it==f.enum_values.end())return Result<void>::failure(commcodec::ErrorCode::InvalidArgument,f.name+" has unknown enum name");n=static_cast<std::uint64_t>(it->second);}else{auto r=asUnsigned(value,f.name);if(!r)return Result<void>(r.error());n=r.value();}
        FieldDefinition base=f;base.type=f.enum_base_type;auto it=f.enum_values.empty()?f.enum_values.end():std::find_if(f.enum_values.begin(),f.enum_values.end(),[&](const auto& p){return p.second==static_cast<std::int64_t>(n);});
        if(!f.enum_values.empty() && it==f.enum_values.end())return Result<void>::failure(commcodec::ErrorCode::InvalidArgument,f.name+" enum numeric value is not defined");
        return encodeOne(base,Value(n),context,w);
    }
    case FieldType::Bitfield: {
        auto obj=value.object();if(!obj)return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" bitfield must be an object");
        std::size_t n=f.length.value_or(1);if(n==0||n>8)return Result<void>::failure(commcodec::ErrorCode::InvalidConfiguration,f.name+" bitfield width must be 1..8 bytes");
        std::uint64_t bits=0;for(const auto& kv:f.bit_positions){auto it=obj->find(kv.first);if(it!=obj->end()){auto p=std::get_if<bool>(&it->second.data);if(!p)return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" bit "+kv.first+" must be bool");if(*p)bits|=(std::uint64_t(1)<<kv.second);}}
        for(std::size_t i=0;i<n;++i){std::size_t idx=f.endian==commcodec::Endian::Little?i:n-1-i;w.writeU8(static_cast<std::uint8_t>((bits>>(idx*8))&0xff));}break;
    }
    case FieldType::Struct: {
        auto obj=value.object();if(!obj)return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" struct must be an object");
        auto r=encodeFields(f.children,*obj,context,w);if(!r)return r;break;
    }
    case FieldType::Array: {
        auto arr=std::get_if<Value::Array>(&value.data);if(!arr)return Result<void>::failure(commcodec::ErrorCode::TypeMismatch,f.name+" array must be an array");
        std::size_t count=f.length.value_or(arr->size());if(!f.count_from.empty()){auto it=context.find(f.count_from);if(it==context.end())return Result<void>::failure(commcodec::ErrorCode::MissingField,f.name+" count field missing");auto n=asUnsigned(it->second,f.count_from);if(!n)return Result<void>(n.error());if(n.value()>65536)return Result<void>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" array count too large");count=static_cast<std::size_t>(n.value());}
        if(arr->size()!=count)return Result<void>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" item count mismatch");
        FieldDefinition elem;elem.name=f.name+"[]";elem.type=f.element_type;elem.endian=f.endian;elem.length=f.element_length;for(const auto& item:*arr){auto r=encodeOne(elem,item,context,w);if(!r)return r;}break;
    }
    }
    return {};
}
Result<void> encodeFields(const std::vector<FieldDefinition>& schema,const FieldMap& values,FieldMap& context,ByteWriter& w){
    for(const auto& f:schema){if(!conditionMatches(f,context))continue;
        auto it=values.find(f.name);const Value* value=nullptr;
        if(f.const_value){if(it!=values.end() && it->second!=*f.const_value)return Result<void>::failure(commcodec::ErrorCode::InvalidArgument,f.name+" differs from configured const value");value=&*f.const_value;}else if(it!=values.end())value=&it->second;else if(f.default_value)value=&*f.default_value;
        if(!value)return Result<void>::failure(commcodec::ErrorCode::MissingField,"missing required field: "+f.name);
        auto r=encodeOne(f,*value,context,w);if(!r)return r;context[f.name]=*value;
    }return {};
}

Result<Value> decodeOne(const FieldDefinition& f,ByteReader& r,FieldMap& context);
Result<FieldMap> decodeFieldsInternal(const std::vector<FieldDefinition>& schema,ByteReader& r,FieldMap& context){
    FieldMap out;
    for(const auto& f:schema){if(!conditionMatches(f,context))continue;auto v=decodeOne(f,r,context);if(!v)return Result<FieldMap>(v.error());
        double numeric=0;bool is_numeric=true;
        if(auto p=std::get_if<std::uint64_t>(&v.value().data))numeric=static_cast<double>(*p);
        else if(auto p=std::get_if<std::int64_t>(&v.value().data))numeric=static_cast<double>(*p);
        else if(auto p=std::get_if<double>(&v.value().data))numeric=*p;
        else is_numeric=false;
        if(is_numeric&&f.min_value&&numeric<*f.min_value)return Result<FieldMap>::failure(commcodec::ErrorCode::OutOfRange,f.name+" decoded value below minimum");
        if(is_numeric&&f.max_value&&numeric>*f.max_value)return Result<FieldMap>::failure(commcodec::ErrorCode::OutOfRange,f.name+" decoded value above maximum");
        if(f.const_value && v.value()!=*f.const_value)return Result<FieldMap>::failure(commcodec::ErrorCode::InvalidArgument,f.name+" does not match configured const value");
        out[f.name]=v.value();context[f.name]=v.value();}
    return out;
}
Result<Value> decodeOne(const FieldDefinition& f,ByteReader& r,FieldMap& context){
    switch(f.type){
    case FieldType::U8:{auto x=r.readU8();if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::U16:{auto x=r.readU16(f.endian);if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::U32:{auto x=r.readU32(f.endian);if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::U64:{auto x=r.readU64(f.endian);if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::I8:{auto x=r.readI8();if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::I16:{auto x=r.readI16(f.endian);if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::I32:{auto x=r.readI32(f.endian);if(!x)return Result<Value>(x.error());return Value(x.value());}
    case FieldType::I64:{auto x=r.readU64(f.endian);if(!x)return Result<Value>(x.error());return Value(static_cast<std::int64_t>(x.value()));}
    case FieldType::F32:{auto x=r.readU32(f.endian);if(!x)return Result<Value>(x.error());float v;auto u=x.value();std::memcpy(&v,&u,4);return Value(static_cast<double>(v));}
    case FieldType::F64:{auto x=r.readU64(f.endian);if(!x)return Result<Value>(x.error());double v;auto u=x.value();std::memcpy(&v,&u,8);return Value(v);}
    case FieldType::Bytes: case FieldType::Remaining:{if(f.type==FieldType::Bytes && !f.length && f.length_from.empty())return Result<Value>::failure(commcodec::ErrorCode::InvalidConfiguration,f.name+" requires length or length_from");if(!f.length_from.empty() && context.find(f.length_from)==context.end())return Result<Value>::failure(commcodec::ErrorCode::MissingField,f.name+" length field missing: "+f.length_from);std::size_t n=f.type==FieldType::Remaining?r.remaining():resolveLength(f,context,f.length.value_or(0));auto b=r.readBytes(n);if(!b)return Result<Value>(b.error());return Value(b.take());}
    case FieldType::String:{if(!f.length && f.length_from.empty())return Result<Value>::failure(commcodec::ErrorCode::InvalidConfiguration,f.name+" string requires length");if(!f.length_from.empty() && context.find(f.length_from)==context.end())return Result<Value>::failure(commcodec::ErrorCode::MissingField,f.name+" length field missing: "+f.length_from);std::size_t n=resolveLength(f,context);auto b=r.readBytes(n);if(!b)return Result<Value>(b.error());std::string s(b.value().begin(),b.value().end());while(!s.empty()&&s.back()=='\0')s.pop_back();return Value(std::move(s));}
    case FieldType::Bcd:{auto x=r.readU8();if(!x)return Result<Value>(x.error());auto hi=(x.value()>>4)&0xf,lo=x.value()&0xf;if(hi>9||lo>9)return Result<Value>::failure(commcodec::ErrorCode::InvalidArgument,f.name+" contains invalid BCD digit");return Value(static_cast<std::uint64_t>(hi*10+lo));}
    case FieldType::Enum:{FieldDefinition base=f;base.type=f.enum_base_type;auto x=decodeOne(base,r,context);if(!x)return x;auto n=asUnsigned(x.value(),f.name);if(!n)return Result<Value>(n.error());for(const auto& kv:f.enum_values)if(kv.second==static_cast<std::int64_t>(n.value()))return Value(kv.first);return x;}
    case FieldType::Bitfield:{std::size_t n=f.length.value_or(1);if(n==0||n>8)return Result<Value>::failure(commcodec::ErrorCode::InvalidConfiguration,f.name+" bitfield width must be 1..8");std::uint64_t bits=0;for(std::size_t i=0;i<n;++i){auto x=r.readU8();if(!x)return Result<Value>(x.error());std::size_t idx=f.endian==commcodec::Endian::Little?i:n-1-i;bits|=(std::uint64_t(x.value())<<(idx*8));}Value::Object obj;for(const auto& kv:f.bit_positions)obj[kv.first]=Value((bits&(std::uint64_t(1)<<kv.second))!=0);return Value(std::move(obj));}
    case FieldType::Struct:{auto obj=decodeFieldsInternal(f.children,r,context);if(!obj)return Result<Value>(obj.error());return Value(obj.take());}
    case FieldType::Array:{std::size_t count=f.length.value_or(0);if(!f.count_from.empty()){auto it=context.find(f.count_from);if(it==context.end())return Result<Value>::failure(commcodec::ErrorCode::MissingField,f.name+" count field missing");auto n=asUnsigned(it->second,f.count_from);if(!n)return Result<Value>(n.error());if(n.value()>65536)return Result<Value>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" array count too large");count=static_cast<std::size_t>(n.value());}if(count>65536)return Result<Value>::failure(commcodec::ErrorCode::LengthMismatch,f.name+" array count too large");Value::Array arr;FieldDefinition elem;elem.name=f.name+"[]";elem.type=f.element_type;elem.endian=f.endian;elem.length=f.element_length;for(std::size_t i=0;i<count;++i){auto x=decodeOne(elem,r,context);if(!x)return Result<Value>(x.error());arr.push_back(x.take());}return Value(std::move(arr));}
    }
    return Result<Value>::failure(commcodec::ErrorCode::Unsupported,"unsupported field type");
}
}

commcodec::Result<commcodec::Bytes> SchemaCodec::encode(const std::vector<FieldDefinition>& schema,const FieldMap& values) const {
    ByteWriter writer;FieldMap context=values;auto r=encodeFields(schema,values,context,writer);if(!r)return commcodec::Result<commcodec::Bytes>(r.error());return writer.take();
}
commcodec::Result<FieldMap> SchemaCodec::decode(const std::vector<FieldDefinition>& schema,const commcodec::Bytes& bytes,std::size_t& consumed) const {
    ByteReader reader(bytes);FieldMap context;auto r=decodeFieldsInternal(schema,reader,context);if(!r)return r;consumed=reader.position();return r;
}
}
