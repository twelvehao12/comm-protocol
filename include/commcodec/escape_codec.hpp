#pragma once
#include "commcodec/types.hpp"
#include "commcodec/result.hpp"
#include <vector>
#include <utility>
namespace commcodec {
struct EscapeRule { Byte source{}; Bytes replacement; };
class EscapeCodec {
public:
    explicit EscapeCodec(std::vector<EscapeRule> rules = {}) : rules_(std::move(rules)) {}
    Result<Bytes> encode(const Bytes& input) const;
    Result<Bytes> decode(const Bytes& input) const;
    const std::vector<EscapeRule>& rules() const { return rules_; }
private:
    std::vector<EscapeRule> rules_;
};
}
