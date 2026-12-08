#include "proto_config_json/json_config_loader.hpp"
#include "protoengine/protocol_engine.hpp"
#include <iostream>

int main(int argc,char** argv){
    if(argc<2){std::cerr<<"usage: integration_example <protocol.json>\n";return 2;}
    auto config=proto_config_json::JsonConfigLoader::loadFile(argv[1]);
    if(!config){std::cerr<<config.error().message<<"\n";return 1;}
    commcodec::Logger logger([](const commcodec::LogRecord& r){std::clog<<"["<<static_cast<int>(r.level)<<"] "<<r.component<<": "<<r.message<<"\n";},commcodec::LogLevel::Debug);
    protoengine::ProtocolEngine engine(config.value(),logger);
    auto frame=engine.encode("ping");if(!frame){std::cerr<<frame.error().message<<"\n";return 1;}
    for (auto byte : frame.value()) {
        std::printf("%02X ", byte);
    }
    std::printf("\n");
    auto decoded=engine.decode(frame.value());if(!decoded){std::cerr<<decoded.error().message<<"\n";return 1;}
    std::cout<<"decoded command: "<<decoded.value().command_name<<"\n";
    return 0;
}
