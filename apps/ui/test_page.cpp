// Test the inputs: the controller from the front (pressed buttons lit, stick caps moving), the
// buttons it cannot show as chips below (like Steam's lists), the sticks' values and the motion.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>

#include "controller_view.hpp"
#include "daemon_link.hpp"
#include "pages.hpp"
#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/report.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

namespace proto = pad2link::protocol;

// With the controller's calibration (from the daemon), or a typical centre and travel without it.
float stick_value(std::uint16_t raw, const std::optional<proto::StickCalibration>& stick, bool y) {
    static const proto::AxisCalibration typical{2048, 1450, 1450};
    return proto::apply_axis_calibration(stick ? (y ? stick->y : stick->x) : typical, raw);
}

std::string axis_text(const char* name, float x, float y, bool french) {
    const auto shown = [](float v) { return std::fabs(v) < 0.005f ? 0.0f : v; };  // no "-0.00"
    char text[96];
    std::snprintf(text, sizeof(text), "%s    x %+.2f    y %+.2f", name, static_cast<double>(shown(x)),
                  static_cast<double>(shown(y)));
    std::string s = text;
    if (french) {
        std::replace(s.begin(), s.end(), '.', ',');
    }
    return s;
}

// "Gyroscope   x +12   y -3   z +0 °/s", or a dash while the daemon sends none.
std::string motion_text(const char* name, const std::optional<std::array<float, 3>>& v, int decimals, const char* unit,
                        bool french) {
    char text[128];
    if (!v) {
        std::snprintf(text, sizeof(text), "%s    -", name);
        return text;
    }
    const double zero = 0.5 * std::pow(10.0, -decimals);
    const auto shown = [zero](float x) { return std::fabs(x) < zero ? 0.0 : static_cast<double>(x); };  // no "-0"
    std::snprintf(text, sizeof(text), "%s    x %+.*f   y %+.*f   z %+.*f %s", name, decimals, shown((*v)[0]), decimals,
                  shown((*v)[1]), decimals, shown((*v)[2]), unit);
    std::string s = text;
    if (french) {
        std::replace(s.begin(), s.end(), '.', ',');
    }
    return s;
}

}  // namespace

void draw_test_page(PageContext& c, const ControllerView& view) {
    const Strings& t = c.text;
    const auto status = c.link.status();
    const auto input = c.link.input();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float s = c.scale;
    c.link.want_motion();

    // Header: the controller's name, how it is connected, its battery.
    page_title(c, t.controller);
    const char* badge = status.link == "usb" ? t.usb : status.link == "bluetooth" ? t.bluetooth : t.not_connected;
    ImGui::SameLine(0, 14 * s);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::CalcTextSize(badge);
    const ImVec2 pad(9 * s, 3 * s);
    const float shift = (ImGui::GetTextLineHeightWithSpacing() - size.y) / 2;
    list->AddRect(ImVec2(at.x, at.y + shift - pad.y + 2 * s),
                  ImVec2(at.x + size.x + 2 * pad.x, at.y + shift + size.y + pad.y + 2 * s), kLine, 5 * s, 0, 1.5f * s);
    list->AddText(ImVec2(at.x + pad.x, at.y + shift + 2 * s), kTextDim, badge);
    ImGui::Dummy(ImVec2(size.x + 2 * pad.x, size.y));
    if (status.battery && status.link != "none") {
        char battery[64];
        std::snprintf(battery, sizeof(battery), "%s%d %%%s", t.battery, *status.battery, status.charging ? t.charging : "");
        ImGui::SameLine(0, 18 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", battery);
    }
    if (input.fresh && input.hz > 0) {  // the reports' rate and regularity
        char rate[64];
        std::snprintf(rate, sizeof(rate), "%s ~%.0f Hz, %s %.1f ms", t.rate, static_cast<double>(input.hz), t.jitter,
                      static_cast<double>(input.jitter_ms));
        std::string text = rate;
        if (c.french) {
            std::replace(text.begin(), text.end(), '.', ',');
        }
        ImGui::SameLine(0, 18 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", text.c_str());
    }
    ImGui::Dummy(ImVec2(0, 22 * s));  // the drawing keeps clear of the header

    // The drawing, as large as the window allows above the chips and values.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float below = 224 * s;  // the chips, the values, the rumble button
    const ImVec2 natural = view.size();
    const float width = std::max(100.0f, std::min(avail.x, (avail.y - below) * natural.x / natural.y));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float left = origin.x + (avail.x - width) / 2;
    ControllerInput state;
    if (input.fresh) {
        state.buttons = input.buttons;
        state.lx = stick_value(input.lx, status.left_stick, false);
        state.ly = stick_value(input.ly, status.left_stick, true);
        state.rx = stick_value(input.rx, status.right_stick, false);
        state.ry = stick_value(input.ry, status.right_stick, true);
    }
    view.draw(list, ImVec2(left, origin.y), width, state);
    ImGui::Dummy(ImVec2(avail.x, width * natural.y / natural.x + 10 * s));

    // The buttons the front cannot show, like Steam's lists.
    const ImVec2 chip_size(64 * s, 34 * s);
    const float gap = 12 * s;
    struct Chip {
        const char* name;
        std::uint32_t bit;
    };
    static constexpr Chip kTop[] = {{"L", proto::button::kL}, {"ZL", proto::button::kZL}, {"R", proto::button::kR},
                                    {"ZR", proto::button::kZR}};
    static constexpr Chip kBack[] = {{"GL", proto::button::kGL}, {"GR", proto::button::kGR}};
    struct Group {
        const char* title;
        std::span<const Chip> chips;
    };
    const Group groups[] = {{t.top, kTop}, {t.back, kBack}};
    const float groups_width = 6 * chip_size.x + 4 * gap + 48 * s;
    const float groups_left = left + std::max(0.0f, (width - groups_width) / 2);
    float x = groups_left;
    const float y = ImGui::GetCursorScreenPos().y;
    for (const auto& group : groups) {
        list->AddText(ImVec2(x, y), kTextDim, group.title);
        float cx = x;
        for (const auto& chip_ : group.chips) {
            chip(list, ImVec2(cx, y + ImGui::GetTextLineHeightWithSpacing() + 4 * s), chip_size, chip_.name,
                 input.fresh && (input.buttons & chip_.bit) != 0, s);
            cx += chip_size.x + gap;
        }
        x = cx + 48 * s - gap;
    }
    ImGui::Dummy(ImVec2(avail.x, ImGui::GetTextLineHeightWithSpacing() + chip_size.y + 18 * s));

    // The sticks' values, grey, and what is missing when nothing moves.
    ImGui::SetCursorScreenPos(ImVec2(groups_left, ImGui::GetCursorScreenPos().y));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kLine));
    ImGui::TextUnformatted(axis_text(t.left_stick, state.lx, state.ly, c.french).c_str());
    ImGui::SameLine(groups_left + groups_width / 2 + 24 * s - ImGui::GetWindowPos().x);
    ImGui::TextUnformatted(axis_text(t.right_stick, state.rx, state.ry, c.french).c_str());
    if (input.fresh) {
        ImGui::SetCursorScreenPos(ImVec2(groups_left, ImGui::GetCursorScreenPos().y));
        ImGui::TextUnformatted(motion_text(t.gyro, input.gyro, 0, "°/s", c.french).c_str());
        ImGui::SameLine(groups_left + groups_width / 2 + 24 * s - ImGui::GetWindowPos().x);
        ImGui::TextUnformatted(motion_text(t.accel, input.accel, 2, "g", c.french).c_str());
    }
    ImGui::PopStyleColor();
    const char* hint = !status.daemon ? t.no_daemon : status.link == "none" ? t.waiting : !input.fresh ? t.no_input : nullptr;
    if (hint != nullptr) {
        ImGui::Spacing();
        ImGui::SetCursorScreenPos(ImVec2(groups_left, ImGui::GetCursorScreenPos().y));
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", hint);
        return;
    }

    // Test the rumble: each motor in turn.
    ImGui::Dummy(ImVec2(0, 10 * s));
    ImGui::SetCursorScreenPos(ImVec2(groups_left, ImGui::GetCursorScreenPos().y));
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kTrack));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(kLit));
    if (ImGui::Button(t.test_rumble)) {
        c.link.send("rumble_test");
    }
    ImGui::PopStyleColor(3);
    ImGui::SameLine(0, 14 * s);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", t.test_rumble_text);
}

}  // namespace pad2link::ui
