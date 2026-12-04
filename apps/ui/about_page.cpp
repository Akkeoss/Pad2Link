// About: Pad2Link's pictogram, name and version, the project's links (once its repository is
// published), a report to copy for an issue (never the serial number), credits and notices.
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

#include "daemon_link.hpp"
#include "pad2link/version.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

// Windows' real version: GetVersionEx lies to programs without a manifest, ntdll does not.
std::string windows_version() {
    using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto get = ntdll != nullptr
                         ? reinterpret_cast<RtlGetVersion>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")))
                         : nullptr;
    if (get == nullptr || get(&info) != 0) {
        return "?";
    }
    return std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion) + "." +
           std::to_string(info.dwBuildNumber);
}

// The app icon's pictogram (assets/branding/pad2link-mono.svg): a D-pad and four buttons.
void pictogram(ImDrawList* list, ImVec2 at, float size, ImU32 colour) {
    const float k = size / 200.0f;  // the icon's 200-unit box, from (28, 28)
    const auto p = [&](float x, float y) { return ImVec2(at.x + (x - 28) * k, at.y + (y - 28) * k); };
    list->AddRectFilled(p(75, 110), p(109, 218), colour, 8 * k);
    list->AddRectFilled(p(38, 147), p(146, 181), colour, 8 * k);
    for (const auto& [x, y] : {std::pair{170.0f, 56.0f}, {138.0f, 88.0f}, {202.0f, 88.0f}, {170.0f, 120.0f}}) {
        list->AddCircleFilled(p(x, y), 18 * k, colour);
    }
}

void link(const char* label, const std::string& url) {
    ImGui::PushStyleColor(ImGuiCol_TextLink, ImGui::ColorConvertU32ToFloat4(palette().lit));
    if (ImGui::TextLink(label)) {
        const std::wstring wide(url.begin(), url.end());  // ASCII
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::PopStyleColor();
}

std::string report(const PageContext& c) {
    const Strings& t = c.text;
    const auto status = c.link.status();
    const auto input = c.link.input();
    std::string text = std::string("Pad2Link ") + kVersion + "\nWindows " + windows_version() + "\n";
    if (!status.firmware.empty()) {
        text += std::string(t.report_controller) + " : firmware " + status.firmware;
        if (!status.dsp.empty()) {
            text += ", DSP " + status.dsp;
        }
        text += ", Bluetooth " + status.bt_patch + "\n";
    }
    char line[96];
    if (status.link == "bluetooth" || status.link == "usb") {
        std::snprintf(line, sizeof(line), "%s : %s", t.report_link, status.link == "usb" ? "USB" : "Bluetooth");
        text += line;
        if (input.fresh && input.hz > 0) {
            std::snprintf(line, sizeof(line), ", %.0f Hz, %s %.1f ms", static_cast<double>(input.hz), t.jitter,
                          static_cast<double>(input.jitter_ms));
            text += line;
        }
        text += "\n";
    } else {
        text += std::string(t.report_link) + " : " + t.not_connected + "\n";
    }
    if (!status.left_stick_source.empty()) {
        text += std::string(t.report_calibration) + " : " + status.left_stick_source + " / " + status.right_stick_source + "\n";
    }
    return text;
}

}  // namespace

void draw_about_page(PageContext& c) {
    const Strings& t = c.text;
    const float s = c.scale;
    ImDrawList* list = ImGui::GetWindowDrawList();

    // Pictogram, name, version.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float icon = 52 * s;
    pictogram(list, at, icon, palette().text);
    ImGui::SetCursorScreenPos(ImVec2(at.x + icon + 18 * s, at.y + 2 * s));
    ImGui::BeginGroup();
    page_title(c, "Pad2Link");
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "Version %s", kVersion);
    ImGui::EndGroup();
    // Online updates: what the daemon knows, and a check on request.
    if (kRepositoryUrl[0] != '\0') {
        const auto status = c.link.status();
        ImGui::SetCursorScreenPos(ImVec2(at.x + icon + 18 * s, ImGui::GetCursorScreenPos().y + 2 * s));
        ImGui::PushStyleColor(ImGuiCol_TextLink, ImGui::ColorConvertU32ToFloat4(palette().lit));
        if (status.update == "available" || status.update == "failed") {
            const std::string version = !status.update_version.empty() && status.update_version[0] == 'v'
                                            ? status.update_version.substr(1)
                                            : status.update_version;
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text), "%s%s%s.", t.update_title, version.c_str(),
                               t.update_title_end);
            ImGui::SameLine(0, 12 * s);
            if (ImGui::TextLink(t.update_now)) {
                c.link.send("update_install");
            }
        } else if (status.update == "downloading" || status.update == "ready") {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s%d %%", t.update_downloading, status.update_progress);
        } else if (status.update == "checking") {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", t.checking_updates);
        } else {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", t.up_to_date);
            ImGui::SameLine(0, 12 * s);
            if (ImGui::TextLink(t.check_updates)) {
                c.link.send("update_check");
            }
        }
        ImGui::PopStyleColor();
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, std::max(ImGui::GetCursorScreenPos().y, at.y + icon) + 14 * s));

    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextWrapped("%s", t.about_tagline);
    ImGui::Dummy(ImVec2(0, 14 * s));

    // The project's links, once its repository exists.
    const std::string repository = kRepositoryUrl;
    if (repository.empty()) {
        help_text(t.links_later);
    } else {
        link(t.link_project, repository);
        ImGui::SameLine(0, 22 * s);
        link(t.link_issues, repository + "/issues");
        ImGui::SameLine(0, 22 * s);
        link(t.link_releases, repository + "/releases");
    }
    ImGui::Dummy(ImVec2(0, 16 * s));

    // A report to paste into an issue.
    static std::chrono::steady_clock::time_point copied_at{};
    if (button(t.copy_report)) {
        ImGui::SetClipboardText(report(c).c_str());
        copied_at = std::chrono::steady_clock::now();
    }
    if (std::chrono::steady_clock::now() - copied_at < std::chrono::seconds(2)) {
        ImGui::SameLine(0, 14 * s);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s", t.copied);
    }
    help_text(t.copy_report_text);
    ImGui::Dummy(ImVec2(0, 22 * s));

    // Credits and notices.
    ImGui::TextUnformatted(t.credits_title);
    help_text(t.credits_research);
    help_text(t.credits_software);
    ImGui::Dummy(ImVec2(0, 18 * s));
    help_text(t.license);
    help_text(t.trademark);
    ImGui::PopTextWrapPos();
}

}  // namespace pad2link::ui
