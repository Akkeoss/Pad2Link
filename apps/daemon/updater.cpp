#include "updater.hpp"

// clang-format off
#include <windows.h>
#include <bcrypt.h>
// clang-format on

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Web.Http.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace pad2link::daemon {

namespace {

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;
using winrt::Windows::Foundation::Uri;
using winrt::Windows::Web::Http::HttpClient;
using winrt::Windows::Web::Http::HttpStatusCode;

void ensure_apartment() {
    thread_local bool done = false;
    if (!done) {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (const winrt::hresult_error&) {
            // Already initialised on this thread: fine.
        }
        done = true;
    }
}

std::string narrow(const winrt::hstring& text) { return winrt::to_string(text); }

HttpClient client() {
    HttpClient http;
    http.DefaultRequestHeaders().UserAgent().TryParseAdd(L"Pad2Link-updater");  // nothing about the user
    http.DefaultRequestHeaders().Accept().TryParseAdd(L"application/vnd.github+json");
    return http;
}

std::string text_of(const JsonObject& object, const wchar_t* name) {
    if (!object.HasKey(name) || object.GetNamedValue(name).ValueType() != JsonValueType::String) {
        return {};
    }
    return narrow(object.GetNamedString(name));
}

// "https://github.com/<owner>/<name>" -> its latest release in GitHub's API.
std::string api_url(const std::string& repository) {
    wchar_t override_url[512] = {};
    if (GetEnvironmentVariableW(L"PAD2LINK_UPDATE_URL", override_url, 512) > 0) {
        return winrt::to_string(override_url);
    }
    const std::string host = "github.com/";
    const auto at = repository.find(host);
    if (at == std::string::npos) {
        return {};
    }
    std::string path = repository.substr(at + host.size());
    while (!path.empty() && path.back() == '/') {
        path.pop_back();
    }
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".git") == 0) {
        path.resize(path.size() - 4);
    }
    return path.find('/') == std::string::npos ? std::string() : "https://api.github.com/repos/" + path + "/releases/latest";
}

std::string sha256_hex(const std::uint8_t* data, std::size_t size) {
    std::array<std::uint8_t, 32> hash{};
    if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data),
                                   static_cast<ULONG>(size), hash.data(), static_cast<ULONG>(hash.size())))) {
        return {};
    }
    std::string hex;
    for (const auto byte : hash) {
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02x", byte);
        hex += pair;
    }
    return hex;
}

}  // namespace

std::optional<Release> fetch_latest_release(const std::string& repository, std::string& error) {
    ensure_apartment();
    const std::string url = api_url(repository);
    if (url.empty()) {
        error = "no GitHub repository set";
        return std::nullopt;
    }
    try {
        const auto response = client().GetAsync(Uri(winrt::to_hstring(url))).get();
        if (response.StatusCode() == HttpStatusCode::NotFound) {  // the repository has no release yet
            error.clear();
            return std::nullopt;
        }
        if (!response.IsSuccessStatusCode()) {
            error = "GitHub answered " + std::to_string(static_cast<int>(response.StatusCode()));
            return std::nullopt;
        }
        const auto text = response.Content().ReadAsStringAsync().get();
        JsonObject root;
        if (!JsonObject::TryParse(text, root)) {
            error = "GitHub's answer is not JSON";
            return std::nullopt;
        }
        Release release;
        release.version = text_of(root, L"tag_name");
        release.notes = text_of(root, L"body");
        release.page = text_of(root, L"html_url");
        if (root.HasKey(L"assets") && root.GetNamedValue(L"assets").ValueType() == JsonValueType::Array) {
            for (const auto& value : root.GetNamedArray(L"assets")) {
                if (value.ValueType() != JsonValueType::Object) {
                    continue;
                }
                const auto asset = value.GetObject();
                const std::string name = text_of(asset, L"name");
                const std::string suffix = "-setup.exe";
                if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
                    continue;
                }
                release.setup_url = text_of(asset, L"browser_download_url");
                if (asset.HasKey(L"size") && asset.GetNamedValue(L"size").ValueType() == JsonValueType::Number) {
                    release.setup_size = static_cast<std::uint64_t>(asset.GetNamedNumber(L"size"));
                }
                const std::string digest = text_of(asset, L"digest");  // "sha256:<hex>"
                if (digest.rfind("sha256:", 0) == 0) {
                    release.sha256 = digest.substr(7);
                }
                break;
            }
        }
        if (release.version.empty()) {
            error = "no release published";
            return std::nullopt;
        }
        return release;
    } catch (const winrt::hresult_error& e) {
        error = "GitHub not reachable (" + narrow(e.message()) + ")";
        return std::nullopt;
    }
}

bool download_setup(const Release& release, const std::filesystem::path& file, const std::function<void(double)>& progress,
                    std::string& error) {
    ensure_apartment();
    if (release.setup_url.empty()) {
        error = "the release has no setup";
        return false;
    }
    try {
        auto operation = client().GetBufferAsync(Uri(winrt::to_hstring(release.setup_url)));
        operation.Progress([&progress, total = release.setup_size](const auto&, const winrt::Windows::Web::Http::HttpProgress& p) {
            const auto expected = p.TotalBytesToReceive ? p.TotalBytesToReceive.Value() : total;
            if (progress && expected > 0) {
                progress(static_cast<double>(p.BytesReceived) / static_cast<double>(expected));
            }
        });
        const auto buffer = operation.get();
        if (!release.sha256.empty() && sha256_hex(buffer.data(), buffer.Length()) != release.sha256) {
            error = "the setup's SHA-256 is not the one GitHub gives";
            return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(buffer.Length()));
        if (!out) {
            out.close();
            std::filesystem::remove(file, ec);
            error = "cannot write the setup";
            return false;
        }
        return true;
    } catch (const winrt::hresult_error& e) {
        error = "download failed (" + narrow(e.message()) + ")";
        return false;
    }
}

}  // namespace pad2link::daemon
