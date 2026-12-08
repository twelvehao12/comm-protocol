#pragma once
#include <cstdint>
#include <vector>
#include <string>

namespace commcodec {
using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;

enum class Endian { Little, Big };
}
