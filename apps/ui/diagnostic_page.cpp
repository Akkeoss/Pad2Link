// Diagnostic: what the daemon sees of the link (rate, Bluetooth interval, the input path's latency),
// the virtual controller and usbip-win2, the input report and Steam, the commands relayed for
// Steam, the headset and microphone streams; copied for a problem report, next to the log folder.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "daemon_link.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

// `pattern` with each "%s" replaced by the next value, "%%" by "%".
std::string fill(const char* pattern, std::initializer_list<std::string> values) {
    std::string out;
    auto value = values.begin();
    for (const char* p = pattern; *p != '\0'; ++p) {
        if (p[0] == '%' && p[1] == 's') {
            out += value != values.end() ? *value++ : std::string();
            ++p;
        } else if (p[0] == '%' && p[1] == '%') {
            out += '%';
            ++p;
        } else {
            out += *p;
        }
    }
    return out;
}

}  // namespace

void draw_diagnostic_page(PageContext& c) {
    const Strings& t = c.text;
    const float s = c.scale;
    const auto status = c.link.status();

    page_title(c, t.diagnostic);
    if (!status.daemon) {
        help_text(t.no_daemon);
        return;
    }
    c.link.want_diagnostic();
    const auto d = c.link.diagnostic();
    if (!d) {
        help_text("…");  // the first answer, within a second
        return;
    }
    const auto get = [&](const char* key) { return ipc::get(*d, key).value_or(""); };
    const auto decimal = [&](std::string text) {  // the daemon's numbers, with a decimal comma in French
        if (c.french) {
            std::replace(text.begin(), text.end(), '.', ',');
        }
        return text;
    };

    std::vector<std::pair<std::string, std::string>> rows;
    const std::string link = get("link");
    const bool bluetooth = link == "bluetooth";
    rows.emplace_back(t.info_link, link == "usb" ? t.usb : bluetooth ? t.bluetooth : t.not_connected);
    if (!get("input_hz").empty()) {
        rows.emplace_back(t.diag_rate, fill(t.diag_rate_value, {get("input_hz"), decimal(get("jitter_ms"))}));
    }
    if (bluetooth) {
        rows.emplace_back(t.diag_interval, decimal(get("interval_ms")) + " ms");
        if (!get("latency_median_ms").empty()) {
            rows.emplace_back(t.diag_latency, fill(t.diag_latency_value, {decimal(get("latency_median_ms")),
                                                                         decimal(get("latency_p99_ms")),
                                                                         decimal(get("latency_max_ms"))}));
        }
        rows.emplace_back(t.diag_virtual, get("attached") == "1" ? t.diag_attached : t.diag_detached);
    }
    rows.emplace_back("usbip-win2", get("usbip") == "missing" ? t.diag_usbip_missing : get("usbip"));
    if (link != "none") {
        const std::string report = get("report");
        rows.emplace_back(t.diag_report, report == "05"   ? "0x05 (Steam)"
                                         : !bluetooth     ? "0x" + report
                                         : get("vertical_axes") == "1" ? "0x09 (DirectInput)"
                                                                       : "0x09 (SDL)");
    }
    rows.emplace_back("Steam", get("steam") == "1" ? t.diag_steam_running : t.diag_steam_closed);
    if (bluetooth) {
        rows.emplace_back(t.diag_commands, fill(t.diag_commands_value, {get("commands_forwarded"), get("commands_cached"),
                                                                       get("commands_local"), get("commands_blocked"),
                                                                       get("commands_unanswered")}));
        rows.emplace_back(t.diag_headset, get("headset_stream") == "1" ? t.diag_on : t.diag_off);
        rows.emplace_back(t.microphone, get("microphone") == "1"
                                            ? fill(t.diag_microphone_value, {get("microphone_packets"),
                                                                             get("microphone_orphans")})
                                            : std::string(t.diag_off));
    }

    ImGui::Dummy(ImVec2(0, 10 * s));
    if (ImGui::BeginTable("##diagnostic", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, 200 * s);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        for (const auto& [label, value] : rows) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", label.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", value.c_str());
        }
        ImGui::EndTable();
    }
    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    if (bluetooth && !get("latency_median_ms").empty()) {
        ImGui::Dummy(ImVec2(0, 6 * s));
        help_text(t.diag_latency_text);
    }
    ImGui::Dummy(ImVec2(0, 22 * s));

    // For a problem report.
    static std::chrono::steady_clock::time_point copied_at{};
    const bool copied = std::chrono::steady_clock::now() - copied_at < std::chrono::milliseconds(1500);
    if (button(copied ? t.copied : t.copy_diagnostic)) {
        const std::string colon = c.french ? " : " : ": ";
        std::string text = "Pad2Link " + get("version") + "\n";
        for (const auto& [label, value] : rows) {
            text += label + colon + value + "\n";
        }
        ImGui::SetClipboardText(text.c_str());
        copied_at = std::chrono::steady_clock::now();
    }
    ImGui::SameLine(0, 14 * s);
    if (button(t.logs_button)) {
        open_log_folder();
    }
    help_text(t.diag_text);
    ImGui::PopTextWrapPos();
}

}  // namespace pad2link::ui
