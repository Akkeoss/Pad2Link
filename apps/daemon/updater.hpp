// Online updates from the project's releases on GitHub: the latest release (GitHub's public API,
// no account, a generic user agent, nothing about the user sent), then its setup downloaded and
// checked against the SHA-256 GitHub gives for it. The setup, run with --update, replaces Pad2Link
// for the current user without administrator rights. Calls block: run them on a worker thread,
// which they make a multi-threaded COM apartment.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace pad2link::daemon {

struct Release {
    std::string version;    // the tag, "v1.2.3"
    std::string notes;      // its description, as written on GitHub
    std::string page;       // its page on GitHub
    std::string setup_url;  // the asset whose name ends with "-setup.exe"
    std::uint64_t setup_size = 0;
    std::string sha256;     // hexadecimal, from the asset's digest; empty if GitHub gives none
};

// The latest published release of `repository` ("https://github.com/<owner>/<name>"), or nullopt
// with `error` (empty when the repository has no release yet: nothing failed). PAD2LINK_UPDATE_URL,
// when set, replaces GitHub's address (tests).
[[nodiscard]] std::optional<Release> fetch_latest_release(const std::string& repository, std::string& error);

// The release's setup into `file`; `progress` gets 0..1. False with `error` (the file removed) when
// the download fails or its SHA-256 differs.
bool download_setup(const Release& release, const std::filesystem::path& file, const std::function<void(double)>& progress,
                    std::string& error);

}  // namespace pad2link::daemon
