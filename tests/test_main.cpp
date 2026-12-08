#include "commcodec/byte_reader.hpp"
#include "commcodec/byte_writer.hpp"
#include "commcodec/checksum.hpp"
#include "commcodec/escape_codec.hpp"
#include "commcodec/frame_codec.hpp"
#include "commcodec/stream_decoder.hpp"
#include "proto_config_json/json_config_loader.hpp"
#ifdef PROTO_BUILD_TOML_TESTS
#include "proto_config_toml/toml_config_loader.hpp"
#endif
#include "protoengine/protocol_engine.hpp"
#include "protoengine/protocol_validator.hpp"
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

using namespace commcodec;
using namespace protoengine;
static int failures = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << " " << #x << "\n";                        \
            ++failures;                                                                                      \
        }                                                                                                    \
    } while (0)
static Bytes fromHex(const std::string &s) {
    Bytes out;
    std::string t;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c)))
            continue;
        t.push_back(c);
    }
    for (std::size_t i = 0; i + 1 < t.size(); i += 2)
        out.push_back(static_cast<Byte>(std::stoul(t.substr(i, 2), nullptr, 16)));
    return out;
}
static std::string toHex(const Bytes &b) {
    static const char *h = "0123456789ABCDEF";
    std::string s;
    for (auto x : b) {
        s += h[x >> 4];
        s += h[x & 15];
    }
    return s;
}
#ifdef PROTO_BUILD_TOML_TESTS
static bool sameField(const FieldDefinition &a, const FieldDefinition &b) {
    if (a.name != b.name || a.type != b.type || a.endian != b.endian || a.length != b.length ||
        a.length_from != b.length_from || a.count_from != b.count_from ||
        a.default_value != b.default_value || a.const_value != b.const_value || a.min_value != b.min_value ||
        a.max_value != b.max_value || a.element_type != b.element_type ||
        a.enum_base_type != b.enum_base_type || a.element_length != b.element_length ||
        a.enum_values != b.enum_values || a.bit_positions != b.bit_positions ||
        a.children.size() != b.children.size() || a.when.has_value() != b.when.has_value())
        return false;
    if (a.when && (a.when->field != b.when->field || a.when->bit_set != b.when->bit_set ||
                   a.when->equals != b.when->equals))
        return false;
    for (std::size_t i = 0; i < a.children.size(); ++i)
        if (!sameField(a.children[i], b.children[i]))
            return false;
    return true;
}
static bool sameFields(const std::vector<FieldDefinition> &a, const std::vector<FieldDefinition> &b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!sameField(a[i], b[i]))
            return false;
    return true;
}
static bool sameChecksum(const ChecksumSpec &a, const ChecksumSpec &b) {
    return a.algorithm == b.algorithm && a.init == b.init && a.polynomial == b.polynomial &&
           a.xor_out == b.xor_out && a.byte_order == b.byte_order && a.reflected == b.reflected &&
           a.output_size == b.output_size;
}
static bool sameDefinition(const ProtocolDefinition &a, const ProtocolDefinition &b) {
    if (a.id != b.id || a.name != b.name || a.version != b.version || a.description != b.description ||
        a.frame.sync != b.frame.sync || a.frame.terminator != b.frame.terminator ||
        a.frame.max_frame_size != b.frame.max_frame_size ||
        a.frame.escape_enabled != b.frame.escape_enabled ||
        a.frame.allow_short_sync != b.frame.allow_short_sync ||
        a.frame.escape_rules.size() != b.frame.escape_rules.size() ||
        !sameFields(a.header_fields, b.header_fields) || a.prefix_fields.size() != b.prefix_fields.size() ||
        a.checksum_mode_field != b.checksum_mode_field || a.checksum_bytes != b.checksum_bytes ||
        a.checksum_modes.size() != b.checksum_modes.size() || a.commands.size() != b.commands.size() ||
        a.allow_unknown_command != b.allow_unknown_command)
        return false;
    for (std::size_t i = 0; i < a.frame.escape_rules.size(); ++i) {
        if (a.frame.escape_rules[i].source != b.frame.escape_rules[i].source ||
            a.frame.escape_rules[i].replacement != b.frame.escape_rules[i].replacement)
            return false;
    }
    for (std::size_t i = 0; i < a.prefix_fields.size(); ++i) {
        const auto &x = a.prefix_fields[i];
        const auto &y = b.prefix_fields[i];
        if (!sameField(x.field, y.field) || x.role != y.role || x.request_default != y.request_default ||
            x.response_default != y.response_default)
            return false;
    }
    auto x = a.checksum_modes.begin();
    auto y = b.checksum_modes.begin();
    for (; x != a.checksum_modes.end(); ++x, ++y)
        if (x->first != y->first || !sameChecksum(x->second, y->second))
            return false;
    for (std::size_t i = 0; i < a.commands.size(); ++i) {
        const auto &xcmd = a.commands[i];
        const auto &ycmd = b.commands[i];
        if (xcmd.name != ycmd.name || xcmd.group != ycmd.group || xcmd.command != ycmd.command ||
            xcmd.direction != ycmd.direction || xcmd.responses != ycmd.responses ||
            !sameFields(xcmd.fields, ycmd.fields))
            return false;
    }
    return true;
}
#endif
int main() {
    {
        ByteWriter w;
        w.writeU16(0x1234, Endian::Little);
        w.writeU32(0x12345678, Endian::Big);
        ByteReader r(w.data());
        auto a = r.readU16(Endian::Little);
        auto b = r.readU32(Endian::Big);
        CHECK(a && a.value() == 0x1234);
        CHECK(b && b.value() == 0x12345678);
        CHECK(r.remaining() == 0);
    }
    {
        ChecksumSpec s;
        s.algorithm = ChecksumAlgorithm::Crc16Modbus;
        s.output_size = 2;
        auto data = fromHex("01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00");
        auto crc = Checksum::calculate(data, s);
        CHECK(crc);
        CHECK(toHex(crc.value()) == "68F8");
    }
    {
        ChecksumSpec s;
        s.algorithm = ChecksumAlgorithm::Crc32;
        s.output_size = 4;
        s.init = 0xFFFFFFFFu;
        s.polynomial = 0xEDB88320u;
        s.xor_out = 0xFFFFFFFFu;
        Bytes data{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
        auto crc = Checksum::calculate(data, s);
        CHECK(crc);
        CHECK(toHex(crc.value()) == "2639F4CB");
    }
    {
        std::vector<EscapeRule> rules{
            {0xA5, {0xA6, 0x02}}, {0xA6, {0xA6, 0x01}}, {0x5A, {0x5B, 0x02}}, {0x5B, {0x5B, 0x01}}};
        EscapeCodec e(rules);
        Bytes in{0x00, 0xA5, 0xA6, 0x5A, 0x5B, 0xFF};
        auto enc = e.encode(in);
        CHECK(enc);
        auto dec = e.decode(enc.value());
        CHECK(dec && dec.value() == in);
        auto invalid = e.decode(Bytes{0xA6, 0x99});
        CHECK(!invalid && invalid.error().code == ErrorCode::InvalidEscape);
    }
    auto loaded = proto_config_json::JsonConfigLoader::loadFile(BX5_CONFIG_PATH);
    CHECK(loaded);
#ifdef PROTO_BUILD_TOML_TESTS
    {
        auto bx5Toml = proto_config_toml::TomlConfigLoader::loadFile(BX5_TOML_CONFIG_PATH);
        CHECK(bx5Toml);
        if (loaded && bx5Toml) {
            CHECK(sameDefinition(*loaded.value(), *bx5Toml.value()));
            ProtocolEngine jsonEngine(loaded.value());
            ProtocolEngine tomlEngine(bx5Toml.value());
            FieldMap header;
            header["device_type"] = Value(std::uint64_t(0xFE));
            header["data_len"] = Value(std::uint64_t(5));
            auto jsonFrame = jsonEngine.encode("ping", {}, header);
            auto tomlFrame = tomlEngine.encode("ping", {}, header);
            CHECK(jsonFrame && tomlFrame && jsonFrame.value() == tomlFrame.value());
            CHECK(tomlFrame &&
                  toHex(tomlFrame.value()) == "A5A5A5A5A5A5A5A501000080000000000000FE020500A20001000068F85A");
        }

        auto customJson = proto_config_json::JsonConfigLoader::loadFile(CUSTOM_CONFIG_PATH);
        auto customToml = proto_config_toml::TomlConfigLoader::loadFile(CUSTOM_TOML_CONFIG_PATH);
        CHECK(customJson && customToml);
        if (customJson && customToml) {
            CHECK(sameDefinition(*customJson.value(), *customToml.value()));
            ProtocolEngine jsonEngine(customJson.value());
            ProtocolEngine tomlEngine(customToml.value());
            FieldMap header;
            header["flags"] = Value(std::uint64_t(1));
            header["session_id"] = Value(std::uint64_t(0x1234));
            FieldMap fields;
            fields["register_address"] = Value(std::uint64_t(0x20));
            Value::Object meta;
            meta["version"] = Value(std::uint64_t(1));
            Value::Object bits;
            bits["volatile"] = Value(true);
            bits["persist"] = Value(true);
            meta["flags"] = Value(std::move(bits));
            fields["meta"] = Value(std::move(meta));
            fields["count"] = Value(std::uint64_t(2));
            Value::Array values;
            values.emplace_back(std::uint64_t(0x7E7F));
            values.emplace_back(std::uint64_t(0x7D7E));
            fields["values"] = Value(std::move(values));
            auto jsonFrame = jsonEngine.encode("write_registers", fields, header);
            auto tomlFrame = tomlEngine.encode("write_registers", fields, header);
            CHECK(jsonFrame && tomlFrame && jsonFrame.value() == tomlFrame.value());
        }

        auto badSyntax = proto_config_toml::TomlConfigLoader::loadText("[protocol\nid = 'broken'\n");
        CHECK(!badSyntax && badSyntax.error().code == ErrorCode::ParseError);
        auto badSchema = proto_config_toml::TomlConfigLoader::loadText(
            "[protocol]\nid = 'broken'\n[framing]\nsync = []\n");
        CHECK(!badSchema && badSchema.error().code == ErrorCode::InvalidConfiguration);
    }
#endif
    if (loaded) {
        auto def = loaded.value();
        ProtocolEngine engine(def);
        ProtocolDefinition invalidDefinition = *def;
        FieldDefinition invalidField;
        invalidField.name = "bad_payload";
        invalidField.type = FieldType::Bytes;
        invalidField.length_from = "missing_length";
        invalidDefinition.header_fields.push_back(invalidField);
        auto validation = ProtocolValidator::validate(invalidDefinition);
        CHECK(!validation && validation.error().code == ErrorCode::InvalidConfiguration);
        {
            FieldMap header;
            header["device_type"] = Value(std::uint64_t(0xFE));
            header["data_len"] = Value(std::uint64_t(5));
            auto frame = engine.encode("ping", {}, header);
            CHECK(frame);
            const auto expected = fromHex(
                "A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00 68 F8 5A");
            CHECK(frame && frame.value() == expected);
            if (frame) {
                auto decoded = engine.decode(frame.value());
                CHECK(decoded);
                if (decoded) {
                    CHECK(decoded.value().command_name == "ping");
                    CHECK(decoded.value().group == 0xA2);
                    CHECK(decoded.value().command == 0x00);
                    CHECK(decoded.value().checksum_valid);
                }
                Bytes short_sync(frame.value().begin() + 7, frame.value().end());
                auto short_decoded = engine.decode(short_sync);
                CHECK(short_decoded && short_decoded.value().command_name == "ping");
            }
        }
        {
            FieldMap header;
            header["device_type"] = Value(std::uint64_t(0xFE));
            header["data_len"] = Value(std::uint64_t(5));
            auto frame = engine.encode("format", {}, header);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "format");
            }
        }
        {
            FieldMap fields;
            fields["screen_id"] = Value(std::uint64_t(1234));
            FieldMap header;
            header["dst_addr"] = Value(std::uint64_t(0xFFFE));
            auto frame = engine.encode("set_screen_id", fields, header);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "set_screen_id");
                if (d) {
                    auto it = d.value().fields.find("screen_id");
                    CHECK(it != d.value().fields.end());
                    if (it != d.value().fields.end())
                        CHECK(std::get<std::uint64_t>(it->second.data) == 1234);
                }
            }
            fields["screen_id"] = Value(std::uint64_t(32768));
            auto invalid = engine.encode("set_screen_id", fields, header);
            CHECK(!invalid && invalid.error().code == ErrorCode::OutOfRange);
        }
        {
            FieldMap fields;
            fields["overwrite"] = Value(std::uint64_t(1));
            fields["file_name"] = Value(std::string("50 30 30 30"));
            fields["file_length"] = Value(std::uint64_t(1024));
            auto frame = engine.encode("start_write_file", fields);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "start_write_file");
            }
        }
        {
            FieldMap request_header;
            request_header["dst_addr"] = Value(std::uint64_t(0xFFFE));
            auto request = engine.encode("read_screen_id", {}, request_header);
            CHECK(request);
            if (request) {
                auto d = engine.decode(request.value());
                CHECK(d && d.value().command_name == "read_screen_id");
            }
            FieldMap response;
            response["screen_id"] = Value(std::uint64_t(0x1234));
            auto reply = engine.encode("read_screen_id_response", response);
            CHECK(reply);
            if (reply) {
                auto d = engine.decode(reply.value());
                CHECK(d && d.value().command_name == "read_screen_id_response");
            }
        }
        {
            FieldMap header;
            header["option"] = Value(std::uint64_t(1));
            header["barcode"] = Value(std::string("00112233445566778899AABBCCDDEEFF"));
            auto frame = engine.encode("ping", {}, header);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "ping");
            }
        }
        {
            FieldMap fields;
            fields["reserved"] = Value(std::string("0800"));
            fields["year_low"] = Value(std::uint64_t(13));
            fields["year_high"] = Value(std::uint64_t(20));
            fields["month"] = Value(std::uint64_t(1));
            fields["day"] = Value(std::uint64_t(25));
            fields["hour"] = Value(std::uint64_t(11));
            fields["minute"] = Value(std::uint64_t(17));
            fields["second"] = Value(std::uint64_t(26));
            fields["weekday"] = Value(std::uint64_t(5));
            FieldMap header;
            header["device_type"] = Value(std::uint64_t(0xFE));
            header["data_len"] = Value(std::uint64_t(13));
            auto frame = engine.encode("set_time", fields, header);
            CHECK(frame);
            const auto expected = fromHex("A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 0D 00 "
                                          "A2 03 01 08 00 13 20 01 25 11 17 26 05 B0 3F 5A");
            CHECK(frame && frame.value() == expected);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "set_time");
                if (d)
                    CHECK(std::get<std::uint64_t>(d.value().fields.at("month").data) == 1);
            }
        }
        {
            auto frame = engine.encode("ping");
            CHECK(frame);
            if (frame) {
                StreamDecoder decoder(def->frame);
                Bytes a(frame.value().begin(), frame.value().begin() + 3);
                Bytes b(frame.value().begin() + 3, frame.value().begin() + 17);
                Bytes c(frame.value().begin() + 17, frame.value().end());
                CHECK(decoder.feed(a));
                CHECK(decoder.feed(b));
                CHECK(decoder.feed(c));
                CHECK(decoder.hasFrame());
                Bytes body;
                CHECK(decoder.popFrame(body));
                auto d = engine.decodeBody(body);
                CHECK(d && d.value().command_name == "ping");
            }
        }
        {
            auto frame = engine.encode("ping");
            CHECK(frame);
            if (frame) {
                auto bad = frame.value();
                bad[bad.size() - 3] ^= 0x01;
                auto d = engine.decode(bad);
                CHECK(!d && d.error().code == ErrorCode::ChecksumMismatch);
            }
        }
        {
            FieldMap header;
            header["check_mode"] = Value(std::uint64_t(1));
            auto frame = engine.encode("ping", {}, header);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "ping");
            }
            header["check_mode"] = Value(std::uint64_t(2));
            auto no_check = engine.encode("ping", {}, header);
            CHECK(no_check);
            if (no_check) {
                auto raw = no_check.value();
                raw[raw.size() - 3] = 0x12;
                raw[raw.size() - 2] = 0x34;
                auto d = engine.decode(raw);
                CHECK(d && d.value().command_name == "ping");
            }
        }
        {
            FieldMap fields;
            fields["on_off"] = Value("on");
            fields["brightness"] = Value(std::uint64_t(75));
            fields["year_low"] = Value(std::uint64_t(13));
            fields["year_high"] = Value(std::uint64_t(20));
            fields["month"] = Value(std::uint64_t(1));
            fields["day"] = Value(std::uint64_t(25));
            fields["weekday"] = Value(std::uint64_t(5));
            fields["hour"] = Value(std::uint64_t(11));
            fields["minute"] = Value(std::uint64_t(17));
            fields["second"] = Value(std::uint64_t(26));
            fields["program_num"] = Value(std::uint64_t(1));
            fields["file_name"] = Value(std::string("50303031"));
            fields["special_dyna_area"] = Value(std::uint64_t(0));
            fields["page_num"] = Value(std::uint64_t(0));
            fields["dyna_area_num"] = Value(std::uint64_t(2));
            Value::Array ids;
            ids.emplace_back(std::uint64_t(1));
            ids.emplace_back(std::uint64_t(3));
            fields["dyna_area_ids"] = Value(std::move(ids));
            fields["barcode"] = Value(std::string("00112233445566778899AABBCCDDEEFF"));
            fields["custom_id"] = Value(std::string("000000000000000000000000"));
            auto frame = engine.encode("query_controller_status_response", fields);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "query_controller_status_response");
                if (d) {
                    CHECK(std::get<std::uint64_t>(d.value().fields.at("dyna_area_num").data) == 2);
                }
            }
        }
        {
            auto one = engine.encode("ping");
            auto two = engine.encode("format");
            CHECK(one && two);
            if (one && two) {
                Bytes joined = one.value();
                joined.insert(joined.end(), two.value().begin(), two.value().end());
                auto fed = engine.feed(joined);
                CHECK(fed);
                DecodedMessage a, b;
                CHECK(engine.popDecoded(a));
                CHECK(engine.popDecoded(b));
                CHECK(a.command_name == "ping");
                CHECK(b.command_name == "format");
                engine.resetStream();
            }
        }
        {
            FieldMap fields;
            fields["file_number"] = Value(std::uint64_t(2));
            Value::Array names;
            names.emplace_back(std::string("30303031"));
            names.emplace_back(std::string("30303032"));
            fields["file_names"] = Value(std::move(names));
            auto frame = engine.encode("delete_file", fields);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "delete_file");
                if (d) {
                    auto arr = std::get_if<Value::Array>(&d.value().fields.at("file_names").data);
                    CHECK(arr && arr->size() == 2);
                }
            }
        }
        {
            FieldMap fields;
            fields["file_name"] = Value(std::string("50303030"));
            fields["last_block_flag"] = Value(std::uint64_t(1));
            fields["block_num"] = Value(std::uint64_t(0));
            fields["block_len"] = Value(std::uint64_t(3));
            fields["block_addr"] = Value(std::uint64_t(0));
            fields["data"] = Value(std::string("A5 5A A6"));
            auto frame = engine.encode("write_file", fields);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "write_file");
            }
            fields["block_len"] = Value(std::uint64_t(4));
            auto mismatch = engine.encode("write_file", fields);
            CHECK(!mismatch && mismatch.error().code == ErrorCode::LengthMismatch);
        }
    }
    {
        auto custom = proto_config_json::JsonConfigLoader::loadFile(CUSTOM_CONFIG_PATH);
        CHECK(custom);
        if (custom) {
            ProtocolEngine engine(custom.value());
            FieldMap header;
            header["flags"] = Value(std::uint64_t(1));
            header["session_id"] = Value(std::uint64_t(0x1234));
            FieldMap fields;
            fields["register_address"] = Value(std::uint64_t(0x20));
            Value::Object meta;
            meta["version"] = Value(std::uint64_t(1));
            Value::Object bits;
            bits["volatile"] = Value(true);
            bits["persist"] = Value(true);
            meta["flags"] = Value(std::move(bits));
            fields["meta"] = Value(std::move(meta));
            fields["count"] = Value(std::uint64_t(2));
            Value::Array values;
            values.emplace_back(std::uint64_t(0x7E7F));
            values.emplace_back(std::uint64_t(0x7D7E));
            fields["values"] = Value(std::move(values));
            auto frame = engine.encode("write_registers", fields, header);
            CHECK(frame);
            if (frame) {
                auto d = engine.decode(frame.value());
                CHECK(d && d.value().command_name == "write_registers");
                if (d) {
                    CHECK(d.value().header.find("session_id") != d.value().header.end());
                    auto m = std::get_if<Value::Object>(&d.value().fields.at("meta").data);
                    CHECK(m && m->find("version") != m->end());
                }
            }
            FieldMap read_request;
            read_request["register_address"] = Value(std::uint64_t(0x20));
            read_request["count"] = Value(std::uint64_t(2));
            auto request_frame = engine.encode("read_register", read_request);
            CHECK(request_frame);
            if (request_frame) {
                auto request_decoded = engine.decode(request_frame.value());
                CHECK(request_decoded && request_decoded.value().command_name == "read_register");
            }
            FieldMap response;
            response["count"] = Value(std::uint64_t(2));
            Value::Array rv;
            rv.emplace_back(std::uint64_t(11));
            rv.emplace_back(std::uint64_t(22));
            response["values"] = Value(std::move(rv));
            auto reply = engine.encode("read_register_response", response);
            CHECK(reply);
            if (reply) {
                auto d = engine.decode(reply.value());
                CHECK(d && d.value().command_name == "read_register_response");
            }
            auto write_stream = engine.encode("write_registers", fields, header);
            CHECK(write_stream);
            if (write_stream) {
                ProtocolEngine stream_engine(custom.value());
                for (auto byte : write_stream.value()) {
                    Bytes one{byte};
                    CHECK(stream_engine.feed(one));
                }
                DecodedMessage streamed;
                CHECK(stream_engine.popDecoded(streamed));
                CHECK(streamed.command_name == "write_registers");
            }
        }
    }
    {
        int logs = 0;
        Logger logger([&](const LogRecord &) { ++logs; }, LogLevel::Debug);
        logger.log(LogLevel::Info, "test", "callback");
        CHECK(logs == 1);
        Logger silent;
        silent.log(LogLevel::Error, "test", "no callback");
        CHECK(logs == 1);
    }
    if (failures) {
        std::cerr << failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All comm-protocol V1.0 tests passed.\n";
    return EXIT_SUCCESS;
}
