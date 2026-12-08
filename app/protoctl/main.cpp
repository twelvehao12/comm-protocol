#ifdef PROTOCTL_HAS_JSON
#include "proto_config_json/json_config_loader.hpp"
#endif
#ifdef PROTOCTL_HAS_TOML
#include "proto_config_toml/toml_config_loader.hpp"
#endif
#include "protoengine/protocol_engine.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string_view>

using commcodec::Bytes;
using protoengine::FieldMap;
using protoengine::Value;

static void usage() {
    std::cout << "protoctl - configuration-driven protocol encoder/decoder\n\n"
                 "Usage:\n"
                 "  protoctl --config <protocol.json|protocol.toml> list\n"
                 "  protoctl --config <protocol.json|protocol.toml> info\n"
                 "  protoctl --config <protocol.json|protocol.toml> encode <command> [--data '<json-object>' "
                 "| --data-file file] [--header '<json-object>' | --header-file file] [--output file]\n"
                 "  protoctl --config <protocol.json|protocol.toml> decode --hex '<hex-bytes>'\n"
                 "  protoctl --config <protocol.json|protocol.toml> decode --file <binary-file>\n"
                 "\nByte fields accept a hex string such as \"50 30 30 30\" or an array of byte values.\n";
}
class JsonValueParser {
  public:
    explicit JsonValueParser(std::string_view input) : input_(input) {}

    bool parse(protoengine::Value &output, std::string &error) {
        skipWhitespace();
        if (!parseValue(output))
            return fail(error, "expected a JSON value");
        skipWhitespace();
        if (position_ != input_.size())
            return fail(error, "unexpected trailing characters");
        return true;
    }

  private:
    bool fail(std::string &error, const std::string &message) const {
        error = message + " at byte " + std::to_string(position_);
        return false;
    }

    void skipWhitespace() {
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                ++position_;
            else
                break;
        }
    }

    bool consume(char expected) {
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    bool parseValue(Value &output) {
        skipWhitespace();
        if (position_ >= input_.size())
            return false;
        switch (input_[position_]) {
        case '{':
            return parseObjectValue(output);
        case '[':
            return parseArrayValue(output);
        case '"': {
            std::string text;
            if (!parseString(text))
                return false;
            output = Value(std::move(text));
            return true;
        }
        case 't':
            return parseLiteral("true", Value(true), output);
        case 'f':
            return parseLiteral("false", Value(false), output);
        case 'n':
            return parseLiteral("null", Value(), output);
        default:
            return parseNumber(output);
        }
    }

    bool parseLiteral(std::string_view literal, Value value, Value &output) {
        if (input_.substr(position_, literal.size()) != literal)
            return false;
        position_ += literal.size();
        output = std::move(value);
        return true;
    }

    bool parseObjectValue(Value &output) {
        if (!consume('{'))
            return false;
        skipWhitespace();
        Value::Object object;
        if (consume('}')) {
            output = Value(std::move(object));
            return true;
        }
        while (position_ < input_.size()) {
            skipWhitespace();
            std::string key;
            if (!parseString(key))
                return false;
            skipWhitespace();
            if (!consume(':'))
                return false;
            Value value;
            if (!parseValue(value))
                return false;
            if (!object.emplace(std::move(key), std::move(value)).second)
                return false;
            skipWhitespace();
            if (consume('}')) {
                output = Value(std::move(object));
                return true;
            }
            if (!consume(','))
                return false;
        }
        return false;
    }

    bool parseArrayValue(Value &output) {
        if (!consume('['))
            return false;
        skipWhitespace();
        Value::Array array;
        if (consume(']')) {
            output = Value(std::move(array));
            return true;
        }
        while (position_ < input_.size()) {
            Value value;
            if (!parseValue(value))
                return false;
            array.push_back(std::move(value));
            skipWhitespace();
            if (consume(']')) {
                output = Value(std::move(array));
                return true;
            }
            if (!consume(','))
                return false;
        }
        return false;
    }

    static void appendUtf8(std::uint32_t codepoint, std::string &output) {
        if (codepoint <= 0x7Fu) {
            output.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FFu) {
            output.push_back(static_cast<char>(0xC0u | (codepoint >> 6)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else if (codepoint <= 0xFFFFu) {
            output.push_back(static_cast<char>(0xE0u | (codepoint >> 12)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else {
            output.push_back(static_cast<char>(0xF0u | (codepoint >> 18)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 12) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        }
    }

    bool parseHex4(std::uint32_t &value) {
        if (position_ + 4 > input_.size())
            return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = input_[position_++];
            value <<= 4;
            if (c >= '0' && c <= '9')
                value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }

    bool parseString(std::string &output) {
        if (!consume('"'))
            return false;
        output.clear();
        while (position_ < input_.size()) {
            const unsigned char c = static_cast<unsigned char>(input_[position_++]);
            if (c == '"')
                return true;
            if (c < 0x20u)
                return false;
            if (c != '\\') {
                output.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= input_.size())
                return false;
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"':
                output.push_back('"');
                break;
            case '\\':
                output.push_back('\\');
                break;
            case '/':
                output.push_back('/');
                break;
            case 'b':
                output.push_back('\b');
                break;
            case 'f':
                output.push_back('\f');
                break;
            case 'n':
                output.push_back('\n');
                break;
            case 'r':
                output.push_back('\r');
                break;
            case 't':
                output.push_back('\t');
                break;
            case 'u': {
                std::uint32_t codepoint = 0;
                if (!parseHex4(codepoint))
                    return false;
                if (codepoint >= 0xD800u && codepoint <= 0xDBFFu) {
                    if (position_ + 2 > input_.size() || input_[position_] != '\\' ||
                        input_[position_ + 1] != 'u')
                        return false;
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!parseHex4(low) || low < 0xDC00u || low > 0xDFFFu)
                        return false;
                    codepoint = 0x10000u + ((codepoint - 0xD800u) << 10) + (low - 0xDC00u);
                } else if (codepoint >= 0xDC00u && codepoint <= 0xDFFFu) {
                    return false;
                }
                appendUtf8(codepoint, output);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parseNumber(Value &output) {
        const std::size_t start = position_;
        const bool negative = consume('-');
        if (position_ >= input_.size())
            return false;
        if (input_[position_] == '0') {
            ++position_;
            if (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9')
                return false;
        } else {
            if (input_[position_] < '1' || input_[position_] > '9')
                return false;
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9')
                ++position_;
        }
        bool floating = false;
        if (consume('.')) {
            floating = true;
            const auto fractionStart = position_;
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9')
                ++position_;
            if (fractionStart == position_)
                return false;
        }
        if (position_ < input_.size() && (input_[position_] == 'e' || input_[position_] == 'E')) {
            floating = true;
            ++position_;
            if (position_ < input_.size() && (input_[position_] == '+' || input_[position_] == '-'))
                ++position_;
            const auto exponentStart = position_;
            while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9')
                ++position_;
            if (exponentStart == position_)
                return false;
        }
        const std::string token(input_.substr(start, position_ - start));
        try {
            if (floating) {
                char *end = nullptr;
                const double number = std::strtod(token.c_str(), &end);
                if (end != token.c_str() + token.size() || !std::isfinite(number))
                    return false;
                output = Value(number);
            } else if (negative) {
                std::size_t parsed = 0;
                const auto number = std::stoll(token, &parsed, 10);
                if (parsed != token.size())
                    return false;
                output = Value(static_cast<std::int64_t>(number));
            } else {
                std::size_t parsed = 0;
                const auto number = std::stoull(token, &parsed, 10);
                if (parsed != token.size())
                    return false;
                output = Value(static_cast<std::uint64_t>(number));
            }
        } catch (...) {
            return false;
        }
        return true;
    }

    std::string_view input_;
    std::size_t position_{0};
};

static bool parseObject(const std::string &text, FieldMap &out, std::string &error) {
    Value root;
    JsonValueParser parser(text);
    if (!parser.parse(root, error))
        return false;
    const auto *object = root.object();
    if (!object) {
        error = "JSON input must be an object";
        return false;
    }
    out = *object;
    return true;
}

static bool parseHex(const std::string &s, Bytes &out) {
    const bool separated = s.find_first_of(" \t\r\n:-,") != std::string::npos;
    auto parseByte = [&](std::string token) -> bool {
        if (token.rfind("0x", 0) == 0 || token.rfind("0X", 0) == 0)
            token.erase(0, 2);
        if (token.size() != 2)
            return false;
        try {
            std::size_t parsed = 0;
            auto value = std::stoul(token, &parsed, 16);
            if (parsed != token.size() || value > 0xFFu)
                return false;
            out.push_back(static_cast<std::uint8_t>(value));
            return true;
        } catch (...) {
            return false;
        }
    };
    if (separated) {
        std::string token;
        for (char c : s) {
            if (std::isspace(static_cast<unsigned char>(c)) || c == ':' || c == '-' || c == ',') {
                if (!token.empty()) {
                    if (!parseByte(token))
                        return false;
                    token.clear();
                }
            } else
                token.push_back(c);
        }
        if (!token.empty() && !parseByte(token))
            return false;
    } else {
        std::string compact = s;
        if (compact.rfind("0x", 0) == 0 || compact.rfind("0X", 0) == 0)
            compact.erase(0, 2);
        if (compact.empty() || compact.size() % 2)
            return false;
        for (std::size_t i = 0; i < compact.size(); i += 2)
            if (!parseByte(compact.substr(i, 2)))
                return false;
    }
    return !out.empty();
}
static bool readTextFile(const std::string &path, std::string &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}
static bool readFile(const std::string &path, Bytes &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
static std::string hex(const Bytes &b) {
    static const char *d = "0123456789ABCDEF";
    std::string s;
    for (auto x : b) {
        if (!s.empty())
            s += ' ';
        s += d[x >> 4];
        s += d[x & 15];
    }
    return s;
}
static std::string jsonQuote(const std::string &value) {
    static const char *hexDigits = "0123456789ABCDEF";
    std::string output = "\"";
    for (const unsigned char c : value) {
        switch (c) {
        case '"':
            output += "\\\"";
            break;
        case '\\':
            output += "\\\\";
            break;
        case '\b':
            output += "\\b";
            break;
        case '\f':
            output += "\\f";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        default:
            if (c < 0x20u) {
                output += "\\u00";
                output.push_back(hexDigits[c >> 4]);
                output.push_back(hexDigits[c & 0x0Fu]);
            } else {
                output.push_back(static_cast<char>(c));
            }
        }
    }
    output.push_back('"');
    return output;
}

static std::string jsonValue(const Value &v) {
    if (std::holds_alternative<std::monostate>(v.data))
        return "null";
    if (const auto *p = std::get_if<bool>(&v.data))
        return *p ? "true" : "false";
    if (const auto *p = std::get_if<std::int64_t>(&v.data))
        return std::to_string(*p);
    if (const auto *p = std::get_if<std::uint64_t>(&v.data))
        return std::to_string(*p);
    if (const auto *p = std::get_if<double>(&v.data)) {
        std::ostringstream stream;
        stream << std::setprecision(17) << *p;
        return stream.str();
    }
    if (const auto *p = std::get_if<std::string>(&v.data))
        return jsonQuote(*p);
    if (const auto *p = std::get_if<Bytes>(&v.data))
        return jsonQuote(hex(*p));
    if (const auto *p = std::get_if<Value::Array>(&v.data)) {
        std::string output = "[";
        for (std::size_t i = 0; i < p->size(); ++i) {
            if (i)
                output += ',';
            output += jsonValue((*p)[i]);
        }
        output += ']';
        return output;
    }
    if (const auto *p = std::get_if<Value::Object>(&v.data)) {
        std::string output = "{";
        bool first = true;
        for (const auto &item : *p) {
            if (!first)
                output += ',';
            first = false;
            output += jsonQuote(item.first) + ':' + jsonValue(item.second);
        }
        output += '}';
        return output;
    }
    return "null";
}

static commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>
loadProtocolConfig(const std::string &path) {
    const auto dot = path.find_last_of('.');
    const auto separator = path.find_last_of("/\\");
    const bool hasExtension = dot != std::string::npos && (separator == std::string::npos || dot > separator);
    std::string extension = hasExtension ? path.substr(dot) : std::string{};
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

#ifdef PROTOCTL_HAS_JSON
    if (extension == ".json")
        return proto_config_json::JsonConfigLoader::loadFile(path);
#else
    if (extension == ".json")
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::Unsupported,
            "JSON support was disabled at build time (PROTO_BUILD_JSON=OFF)");
#endif
#ifdef PROTOCTL_HAS_TOML
    if (extension == ".toml")
        return proto_config_toml::TomlConfigLoader::loadFile(path);
#else
    if (extension == ".toml")
        return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
            commcodec::ErrorCode::Unsupported,
            "TOML support was disabled at build time (PROTO_BUILD_TOML=OFF)");
#endif
    return commcodec::Result<std::shared_ptr<const protoengine::ProtocolDefinition>>::failure(
        commcodec::ErrorCode::InvalidArgument, "unsupported config extension; expected .json or .toml");
}

static std::string levelName(commcodec::LogLevel l) {
    switch (l) {
    case commcodec::LogLevel::Debug:
        return "DEBUG";
    case commcodec::LogLevel::Info:
        return "INFO";
    case commcodec::LogLevel::Warning:
        return "WARN";
    case commcodec::LogLevel::Error:
        return "ERROR";
    default:
        return "OFF";
    }
}
int main(int argc, char **argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    std::string config, action;
    int i = 1;
    while (i < argc) {
        std::string a = argv[i];
        if (a == "--config" && i + 1 < argc) {
            config = argv[i + 1];
            i += 2;
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            action = a;
            ++i;
            break;
        }
    }
    if (config.empty() || action.empty()) {
        usage();
        return 2;
    }
    auto loaded = loadProtocolConfig(config);
    if (!loaded) {
        std::cerr << "config error: " << loaded.error().message << "\n";
        return 1;
    }
    commcodec::Logger logger(
        [](const commcodec::LogRecord &r) {
            std::cerr << "[" << levelName(r.level) << "] " << r.component << ": " << r.message << "\n";
        },
        commcodec::LogLevel::Warning);
    protoengine::ProtocolEngine engine(loaded.value(), logger);
    if (action == "list") {
        for (const auto &c : engine.definition().commands)
            std::cout << c.name << "  " << std::hex << std::uppercase << c.group << ":" << c.command
                      << std::dec << "  "
                      << (c.direction == protoengine::MessageDirection::Response ? "response" : "request")
                      << "\n";
        return 0;
    }
    if (action == "info") {
        const auto &d = engine.definition();
        std::cout << "Protocol: " << d.name << "\nID: " << d.id << "\nVersion: " << d.version
                  << "\nDescription: " << d.description << "\nCommands: " << d.commands.size() << "\n";
        return 0;
    }
    if (action == "encode") {
        if (i >= argc) {
            usage();
            return 2;
        }
        std::string command = argv[i++], dataText, headerText, output;
        while (i < argc) {
            std::string a = argv[i++];
            if ((a == "--data" || a == "--header" || a == "--output" || a == "--data-file" ||
                 a == "--header-file") &&
                i < argc) {
                std::string v = argv[i++];
                if (a == "--data")
                    dataText = v;
                else if (a == "--header")
                    headerText = v;
                else if (a == "--output")
                    output = v;
                else if (a == "--data-file") {
                    if (!readTextFile(v, dataText)) {
                        std::cerr << "cannot read data file\n";
                        return 1;
                    }
                } else if (a == "--header-file") {
                    if (!readTextFile(v, headerText)) {
                        std::cerr << "cannot read header file\n";
                        return 1;
                    }
                }
            } else {
                std::cerr << "unknown option: " << a << "\n";
                return 2;
            }
        }
        FieldMap fields, header;
        std::string err;
        if (!dataText.empty() && !parseObject(dataText, fields, err)) {
            std::cerr << "data JSON error: " << err << "\n";
            return 2;
        }
        if (!headerText.empty() && !parseObject(headerText, header, err)) {
            std::cerr << "header JSON error: " << err << "\n";
            return 2;
        }
        auto result = engine.encode(command, fields, header);
        if (!result) {
            std::cerr << "encode error: " << result.error().message << "\n";
            return 1;
        }
        std::cout << hex(result.value()) << "\n";
        if (!output.empty()) {
            std::ofstream f(output, std::ios::binary);
            if (!f) {
                std::cerr << "cannot write output file\n";
                return 1;
            }
            f.write(reinterpret_cast<const char *>(result.value().data()),
                    static_cast<std::streamsize>(result.value().size()));
        }
        return 0;
    }
    if (action == "decode") {
        Bytes input;
        while (i < argc) {
            std::string a = argv[i++];
            if (a == "--hex" && i < argc) {
                if (!parseHex(argv[i++], input)) {
                    std::cerr << "invalid hex input\n";
                    return 2;
                }
            } else if (a == "--file" && i < argc) {
                if (!readFile(argv[i++], input)) {
                    std::cerr << "cannot read input file\n";
                    return 1;
                }
            } else {
                std::cerr << "unknown option: " << a << "\n";
                return 2;
            }
        }
        if (input.empty()) {
            std::cerr << "decode requires --hex or --file\n";
            return 2;
        }
        auto result = engine.decode(input);
        if (!result) {
            std::cerr << "decode error: " << result.error().message << "\n";
            return 1;
        }
        const auto &m = result.value();
        std::cout << "protocol: " << m.protocol_id << "\ncommand: " << m.command_name << "\ngroup: 0x"
                  << std::hex << std::uppercase << m.group << "\ncommand_id: 0x" << m.command << std::dec
                  << "\nstatus: " << m.status << "\nchecksum_valid: " << (m.checksum_valid ? "true" : "false")
                  << "\nknown_command: " << (m.known_command ? "true" : "false")
                  << "\nheader: " << jsonValue(Value(m.header)) << "\nfields: " << jsonValue(Value(m.fields))
                  << "\n";
        return 0;
    }
    usage();
    return 2;
}
