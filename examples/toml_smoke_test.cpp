#include "proto_config_toml/toml_config_loader.hpp"
#include "protoengine/protocol_engine.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char **argv) {
    const std::string configPath = argc > 1 ? argv[1] : "configs/bx5_6k/protocol.toml";
    auto definition = proto_config_toml::TomlConfigLoader::loadFile(configPath);
    if (!definition) {
        std::cerr << "TOML config error: " << definition.error().message << '\n';
        return 1;
    }

    protoengine::ProtocolEngine engine(definition.value());
    std::cout << "Protocol: " << engine.definition().name << '\n';
    std::cout << "Commands: " << engine.definition().commands.size() << '\n';

    const bool hasPing =
        std::any_of(engine.definition().commands.begin(), engine.definition().commands.end(),
                    [](const protoengine::CommandDefinition &command) { return command.name == "ping"; });
    if (!hasPing) {
        std::cout << "No ping command in this protocol; TOML load and validation succeeded.\n";
        return 0;
    }

    auto frame = engine.encode("ping");
    if (!frame) {
        std::cerr << "encode error: " << frame.error().message << '\n';
        return 1;
    }

    std::cout << "PING frame: ";
    for (const auto byte : frame.value()) {
        std::cout << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
                  << static_cast<unsigned>(byte) << ' ';
    }
    std::cout << std::dec << '\n';

    auto decoded = engine.decode(frame.value());
    if (!decoded) {
        std::cerr << "decode error: " << decoded.error().message << '\n';
        return 1;
    }
    std::cout << "Decoded command: " << decoded.value().command_name << '\n';
    return 0;
}
