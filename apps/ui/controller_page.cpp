// The controller: its information sheet (connection, firmware, serial number hidden until asked,
// battery, jack, stick calibration, paired host) from the daemon's status, Identify and Switch off,
// and pairing with this PC (also without a controller connected, to pair a new one).
#include <algorithm>
#include <cstdio>
#include <string>

#include "daemon_link.hpp"
#include "pages.hpp"
#include "pad2link/protocol/commands.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

const char* type_name(int type, const Strings& t) {
    switch (static_cast<protocol::ControllerType>(type)) {
        case protocol::ControllerType::JoyConLeft: return "Joy-Con (L)";
        case protocol::ControllerType::JoyConRight: return "Joy-Con (R)";
        case protocol::ControllerType::Pro: return "Pro Controller";
        case protocol::ControllerType::GameCube: return "GameCube";
    }
    return t.unknown;
}

// All but the last four characters hidden.
std::string dots(std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        out += "•";
    }
    return out;
}

std::string masked(const std::string& serial) {
    std::string out;
    for (std::size_t i = 0; i < serial.size(); ++i) {
        out += i + 4 < serial.size() ? "•" : std::string(1, serial[i]);
    }
    return out;
}

// Pairing with this PC: the state of a request, or the button with what it means.
void draw_pairing(PageContext& c, const StatusSnapshot& status) {
    const Strings& t = c.text;
    const float s = c.scale;
    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(t.pairing);
    if (status.link == "usb") {
        help_text(t.pairing_usb);
    } else if (status.pairing == "waiting") {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s", t.pairing_waiting);
        if (button(t.cancel)) {
            c.link.send("pair_cancel");
        }
        help_text(t.pairing_waiting_text);
    } else if (status.host == "this_pc") {
        help_text(t.pairing_this_pc);
    } else {
        if (status.pairing == "failed" || status.pairing == "expired") {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s",
                               status.pairing == "failed" ? t.pairing_failed : t.pairing_expired);
        }
        if (button(t.pair)) {
            c.link.send("pair");
        }
        help_text(status.host == "other" ? t.pairing_other : t.pairing_text);
    }
    ImGui::PopTextWrapPos();
}

// The fast link (7.5 ms) for a controller paired with this PC: its state and what to do.
void draw_fast_link(PageContext& c, const StatusSnapshot& status) {
    const Strings& t = c.text;
    const float s = c.scale;
    if (status.fast_link.empty()) {
        return;
    }
    ImGui::Dummy(ImVec2(0, 24 * s));
    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(t.fast_link);
    const std::string& state = status.fast_link;
    if (state == "working") {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s", t.fast_link_working);
    } else if (state == "active") {
        help_text(t.fast_link_active);
        if (button(t.fast_link_disable)) {
            c.link.send("fast_link_off");
        }
    } else if (state == "restart" || state == "removed" || state == "applying") {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s",
                           state == "restart" ? t.fast_link_restart : state == "removed" ? t.fast_link_removed
                                                                                          : t.fast_link_applying);
    } else {  // available, outdated
        const bool outdated = state == "outdated";
        if (outdated) {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s", t.fast_link_outdated);
        }
        if (button(outdated ? t.fast_link_update : t.fast_link_enable)) {
            c.link.send("fast_link");
        }
        if (!outdated) {
            help_text(t.fast_link_available);
        }
    }
    // The administrator step's outcome when it did not go through.
    if (state != "working" && status.fast_link_result == "cancelled") {
        help_text(t.fast_link_cancelled);
    } else if (state != "working" && status.fast_link_result.rfind("error", 0) == 0) {
        help_text((std::string(t.fast_link_failed) + status.fast_link_result).c_str());
    }
    ImGui::PopTextWrapPos();
}

}  // namespace

void draw_controller_page(PageContext& c) {
    const Strings& t = c.text;
    const float s = c.scale;
    const auto status = c.link.status();
    const bool connected = status.daemon && status.link != "none";

    page_title(c, t.controller);
    if (!status.daemon) {
        help_text(t.no_daemon);
        return;
    }
    if (!connected) {  // pairing a new controller stays possible
        help_text(t.waiting);
        ImGui::Dummy(ImVec2(0, 24 * s));
        draw_pairing(c, status);
        return;
    }
    ImGui::Dummy(ImVec2(0, 10 * s));

    // The information sheet: grey labels, values in the text colour.
    static bool show_serial = false;
    const auto row = [&](const char* label, const std::string& value) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", label);
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(value.empty() ? t.unknown : value.c_str());
    };
    if (ImGui::BeginTable("##sheet", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, 200 * s);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        row(t.info_link, status.link == "usb" ? t.usb : t.bluetooth);
        if (status.link == "bluetooth") {
            row(t.info_address, c.screenshot ? dots(12) : status.address);  // screenshots: hidden like the serial
            if (!status.host.empty()) {
                row(t.pairing, status.host == "this_pc" ? t.host_this_pc : status.host == "other" ? t.host_other : t.host_none);
            }
        }
        row(t.info_type, status.controller_type >= 0 ? type_name(status.controller_type, t) : "");
        row(t.info_firmware, status.firmware);
        if (!status.dsp.empty()) {
            row(t.info_dsp, status.dsp);
        }
        row(t.info_bt_patch, status.bt_patch);
        // The serial number, hidden until asked.
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", t.info_serial);
        ImGui::TableSetColumnIndex(1);
        if (status.serial.empty()) {
            ImGui::TextUnformatted(t.unknown);
        } else if (c.screenshot) {
            ImGui::TextUnformatted(dots(status.serial.size()).c_str());
        } else {
            ImGui::TextUnformatted(show_serial ? status.serial.c_str() : masked(status.serial).c_str());
            ImGui::SameLine(0, 14 * s);
            ImGui::PushStyleColor(ImGuiCol_TextLink, ImGui::ColorConvertU32ToFloat4(palette().lit));
            if (ImGui::TextLink(show_serial ? t.hide : t.show)) {
                show_serial = !show_serial;
            }
            ImGui::PopStyleColor();
        }
        if (status.battery) {
            char battery[48];
            std::snprintf(battery, sizeof(battery), "~%d %%%s", *status.battery, status.charging ? t.charging : "");
            row(t.info_battery, battery);
        }
        if (!status.jack.empty()) {
            row(t.info_jack, status.jack == "headset" ? t.jack_headset : status.jack == "headphones" ? t.jack_headphones : t.jack_none);
        }
        if (!status.left_stick_source.empty() || !status.right_stick_source.empty()) {
            const auto source = [&](const std::string& s_) { return s_ == "user" ? t.calibration_user : t.calibration_factory; };
            row(t.info_calibration, std::string(t.left) + " : " + source(status.left_stick_source) + ", " + t.right + " : " +
                                        source(status.right_stick_source));
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, 24 * s));

    // Identify, Switch off.
    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    if (button(t.identify, true)) {
        c.link.send("identify");
    }
    help_text(t.identify_text);
    ImGui::Dummy(ImVec2(0, 14 * s));
    const bool bluetooth = status.link == "bluetooth";
    if (button(t.power_off, bluetooth)) {
        c.link.send("power_off");
    }
    help_text(bluetooth ? t.power_off_text : t.power_off_usb);
    ImGui::PopTextWrapPos();
    // Already paired with this PC: the sheet says so and there is nothing to do.
    if (status.host != "this_pc" || status.pairing == "waiting" || status.link == "usb") {
        ImGui::Dummy(ImVec2(0, 24 * s));
        draw_pairing(c, status);
    }
    draw_fast_link(c, status);  // with its own space above
}

}  // namespace pad2link::ui
