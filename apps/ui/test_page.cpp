// Test the inputs, like Steam's test screen: the controller from the front (pressed buttons lit,
// stick caps moving), two wide buttons (rumble, copy), then a column of values per side: the
// buttons the front cannot show, the sticks, the motion.
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <deque>
#include <utility>
#include <vector>
#include <string>

#include "controller_view.hpp"
#include "daemon_link.hpp"
#include "pages.hpp"
#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/ui_host/window.hpp"
#include "pad2link/version.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

namespace proto = pad2link::protocol;

// With the controller's calibration (from the daemon), or a typical centre and travel without it.
float stick_value(std::uint16_t raw, const std::optional<proto::StickCalibration>& stick, bool y) {
    static const proto::AxisCalibration typical{2048, 1450, 1450};
    return proto::apply_axis_calibration(stick ? (y ? stick->y : stick->x) : typical, raw);
}

std::string decimal(std::string text, bool french) {
    if (french) {
        std::replace(text.begin(), text.end(), '.', ',');
    }
    return text;
}

double shown(float v, int decimals) {  // no "-0.00"
    return std::fabs(v) < 0.5 * std::pow(10.0, -decimals) ? 0.0 : static_cast<double>(v);
}

std::string stick_text(float x, float y, bool french) {
    char text[64];
    std::snprintf(text, sizeof(text), "x %+.2f   y %+.2f", shown(x, 2), shown(y, 2));
    return decimal(text, french);
}

// "x +12   y -3   z +0 °/s", or a dash while the daemon sends none.
std::string motion_text(const std::optional<std::array<float, 3>>& v, int decimals, const char* unit, bool french) {
    if (!v) {
        return "-";
    }
    char text[96];
    std::snprintf(text, sizeof(text), "x %+.*f   y %+.*f   z %+.*f %s", decimals, shown((*v)[0], decimals), decimals,
                  shown((*v)[1], decimals), decimals, shown((*v)[2], decimals), unit);
    return decimal(text, french);
}

// A row like Steam's lists: the name on the left, the value on the right, lit while pressed.
void row(ImDrawList* list, ImVec2 at, ImVec2 size, const char* name, const std::string& value, bool lit, float s) {
    list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), lit ? palette().lit : palette().hover, 4 * s);
    const float y = at.y + (size.y - ImGui::GetTextLineHeight()) / 2;
    list->AddText(ImVec2(at.x + 12 * s, y), lit ? palette().on_lit : palette().text, name);
    const float width = ImGui::CalcTextSize(value.c_str()).x;
    list->AddText(ImVec2(at.x + size.x - 12 * s - width, y), lit ? palette().on_lit : palette().text_dim, value.c_str());
}

}  // namespace

void draw_test_page(PageContext& c, const ControllerView& view) {
    ui_host::keep_drawing();  // live inputs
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
                  ImVec2(at.x + size.x + 2 * pad.x, at.y + shift + size.y + pad.y + 2 * s), palette().line, 5 * s, 0, 1.5f * s);
    list->AddText(ImVec2(at.x + pad.x, at.y + shift + 2 * s), palette().text_dim, badge);
    ImGui::Dummy(ImVec2(size.x + 2 * pad.x, size.y));
    if (status.battery && status.link != "none") {
        char battery[64];
        std::snprintf(battery, sizeof(battery), "%s%d %%%s", t.battery, *status.battery, status.charging ? t.charging : "");
        ImGui::SameLine(0, 18 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", battery);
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
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", text.c_str());
    }
    const char* hint = !status.daemon ? t.no_daemon : status.link == "none" ? t.waiting : !input.fresh ? t.no_input : nullptr;
    if (hint != nullptr) {
        ImGui::SameLine(0, 18 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", hint);
    }
    ImGui::Dummy(ImVec2(0, 22 * s));  // the drawing keeps clear of the header

    // The drawing, as large as the window allows above the buttons and the rows.
    constexpr int kRows = 4;
    const float row_height = 32 * s, row_gap = 6 * s, button_height = 40 * s;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float rows_height = kRows * (row_height + row_gap) - row_gap;
    // Everything under the drawing, ImGui's spacing after the drawing and the buttons included:
    // a pixel short and the page scrolls whatever the window's size.
    const float below = 12 * s + button_height + 16 * s + rows_height + 2 * ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 natural = view.size();
    const float width = std::max(100.0f, std::min(avail.x, (avail.y - below) * natural.x / natural.y));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ControllerInput state;
    if (input.fresh) {
        state.buttons = input.buttons;
        state.lx = stick_value(input.lx, status.left_stick, false);
        state.ly = stick_value(input.ly, status.left_stick, true);
        state.rx = stick_value(input.rx, status.right_stick, false);
        state.ry = stick_value(input.ry, status.right_stick, true);
    }
    const ImVec2 drawing(origin.x + (avail.x - width) / 2, origin.y);
    view.draw(list, drawing, width, state);
    // The sticks' trails: their positions over the last second.
    static std::deque<std::pair<double, std::array<ImVec2, 2>>> history;
    const double now = ImGui::GetTime();
    if (input.fresh) {
        history.push_back({now, {ImVec2(state.lx, state.ly), ImVec2(state.rx, state.ry)}});
    }
    while (!history.empty() && now - history.front().first > 1.0) {
        history.pop_front();
    }
    for (int stick = 0; stick < 2; ++stick) {
        std::vector<ImVec2> positions;
        for (const auto& entry : history) {
            positions.push_back(entry.second[static_cast<std::size_t>(stick)]);
        }
        view.draw_trail(list, drawing, width, stick + 1, positions);
    }
    ImGui::Dummy(ImVec2(avail.x, width * natural.y / natural.x + 12 * s));

    // Two columns, one per side of the controller.
    const float total = std::min(avail.x, 760 * s);
    const float gap = 24 * s;
    const float column = (total - gap) / 2;
    const float left = origin.x + (avail.x - total) / 2;
    const float right = left + column + gap;

    // Rumble and copy, as wide as the columns.
    const std::string gyro = motion_text(input.gyro, 0, "°/s", c.french);
    const std::string accel = motion_text(input.accel, 2, "g", c.french);
    const std::string left_stick = stick_text(state.lx, state.ly, c.french);
    const std::string right_stick = stick_text(state.rx, state.ry, c.french);
    ImGui::SetCursorScreenPos(ImVec2(left, ImGui::GetCursorScreenPos().y));
    if (button(t.test_rumble, input.fresh, ImVec2(column, button_height))) {
        c.link.send("rumble_test");
    }
    ImGui::SetItemTooltip("%s", t.test_rumble_text);
    ImGui::SameLine(0, gap);
    static std::chrono::steady_clock::time_point copied_at{};
    const bool copied = std::chrono::steady_clock::now() - copied_at < std::chrono::milliseconds(1500);
    if (button(copied ? t.copied : t.copy_inputs, input.fresh, ImVec2(column, button_height))) {
        std::string pressed;
        for (std::uint32_t bit = 1; bit <= proto::button::kC; bit <<= 1) {
            if ((input.buttons & bit) != 0) {
                pressed += std::string(pressed.empty() ? "" : ", ") + proto::button_name(bit);
            }
        }
        char rate[64];
        std::snprintf(rate, sizeof(rate), "~%.0f Hz, %s %.1f ms", static_cast<double>(input.hz), t.jitter,
                      static_cast<double>(input.jitter_ms));
        const std::string colon = c.french ? " : " : ": ";  // French puts a space before the colon
        const std::string text = std::string("Pad2Link ") + kVersion + ", " + (status.link == "usb" ? t.usb : t.bluetooth) +
                                 ", " + decimal(rate, c.french) + "\n" + t.buttons + colon + (pressed.empty() ? t.none : pressed) +
                                 "\n" + t.left_stick + colon + left_stick + "\n" + t.right_stick + colon + right_stick + "\n" +
                                 t.gyro + colon + gyro + "\n" + t.accel + colon + accel + "\n";
        ImGui::SetClipboardText(text.c_str());
        copied_at = std::chrono::steady_clock::now();
    }
    ImGui::Dummy(ImVec2(0, 16 * s - ImGui::GetStyle().ItemSpacing.y));

    // The rows: the buttons the front cannot show (L and R light up on the drawing), the sticks,
    // the motion.
    const auto lit = [&](std::uint32_t bit) { return input.fresh && (input.buttons & bit) != 0; };
    const auto pressed_text = [&](std::uint32_t bit) { return std::string(lit(bit) ? t.pressed : "-"); };
    struct Row {
        const char* name;
        std::string value;
        bool lit;
    };
    const Row rows[2][kRows] = {
        {{"ZL", pressed_text(proto::button::kZL), lit(proto::button::kZL)},
         {t.left_stick, left_stick, false},
         {"GL", pressed_text(proto::button::kGL), lit(proto::button::kGL)},
         {t.gyro, gyro, false}},
        {{"ZR", pressed_text(proto::button::kZR), lit(proto::button::kZR)},
         {t.right_stick, right_stick, false},
         {"GR", pressed_text(proto::button::kGR), lit(proto::button::kGR)},
         {t.accel, accel, false}},
    };
    const float top = ImGui::GetCursorScreenPos().y;
    for (int side = 0; side < 2; ++side) {
        for (int i = 0; i < kRows; ++i) {
            const Row& r = rows[side][i];
            row(list, ImVec2(side == 0 ? left : right, top + static_cast<float>(i) * (row_height + row_gap)),
                ImVec2(column, row_height), r.name, r.value, r.lit, s);
        }
    }
    ImGui::Dummy(ImVec2(avail.x, rows_height));
}

}  // namespace pad2link::ui
