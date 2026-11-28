#include "pad2link/update/version.hpp"

namespace pad2link::update {

std::optional<Version> parse_version(std::string_view text) noexcept {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
        if (!text.empty() && text.front() == '.') {
            text.remove_prefix(1);  // usbip-win2's style, "v.0.9.8.1"
        }
    }
    unsigned parts[3] = {};
    for (int i = 0; i < 3; ++i) {
        if (text.empty() || text.front() < '0' || text.front() > '9') {
            return std::nullopt;
        }
        unsigned value = 0;
        while (!text.empty() && text.front() >= '0' && text.front() <= '9') {
            value = value * 10 + static_cast<unsigned>(text.front() - '0');
            if (value > 99999) {
                return std::nullopt;
            }
            text.remove_prefix(1);
        }
        parts[i] = value;
        if (i < 2) {
            if (text.empty() || text.front() != '.') {
                return std::nullopt;
            }
            text.remove_prefix(1);
        }
    }
    if (!text.empty()) {
        return std::nullopt;
    }
    return Version{parts[0], parts[1], parts[2]};
}

bool is_newer(std::string_view candidate, std::string_view current) noexcept {
    const auto a = parse_version(candidate);
    const auto b = parse_version(current);
    return a && b && *a > *b;
}

}  // namespace pad2link::update
