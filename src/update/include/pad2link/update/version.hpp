// A release's version, as its tag on GitHub gives it ("v1.2.3", also "1.2.3" or "v.1.2.3"),
// compared with the running one to tell an update. Portable.
#pragma once

#include <compare>
#include <optional>
#include <string_view>

namespace pad2link::update {

struct Version {
    unsigned major = 0, minor = 0, patch = 0;
    auto operator<=>(const Version&) const = default;
};

// nullopt for anything else (a pre-release suffix included: those are not offered).
[[nodiscard]] std::optional<Version> parse_version(std::string_view text) noexcept;

// `candidate` is a newer release than `current` (both parsed; false if either is not a version).
[[nodiscard]] bool is_newer(std::string_view candidate, std::string_view current) noexcept;

}  // namespace pad2link::update
