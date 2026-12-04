// Audio: what is plugged into the jack and where Windows plays, a tone in the controller's headset
// with its Windows volume, and the microphone's level. The checks run in the window
// (AudioCheck) on the controller's own audio devices, the virtual one's over Bluetooth.
#include <algorithm>
#include <cmath>
#include <string>

#include "audio_check.hpp"
#include "daemon_link.hpp"
#include "pad2link/ui_host/window.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

// The microphone's peak as a bar, on a decibel scale (-60 to 0 dBFS).
void meter(float level, float scale) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size(300 * scale, 10 * scale);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), palette().track, 5 * scale);
    const float db = level > 0 ? 20.0f * std::log10(level) : -60.0f;
    const float fill = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    if (fill > 0) {
        list->AddRectFilled(at, ImVec2(at.x + std::max(size.y, size.x * fill), at.y + size.y), palette().lit, 5 * scale);
    }
    ImGui::Dummy(size);
}

}  // namespace

void draw_audio_page(PageContext& c, AudioCheck& audio) {
    const Strings& t = c.text;
    const float s = c.scale;
    const auto status = c.link.status();

    page_title(c, t.audio);
    if (!status.daemon || status.link == "none") {
        help_text(!status.daemon ? t.no_daemon : t.waiting);
        return;
    }
    audio.keep_alive();
    const auto a = audio.state();
    if (a.playing >= 0 || a.microphone_open) {
        ui_host::keep_drawing();  // the tone's side, the microphone's meter
    }
    ImGui::Dummy(ImVec2(0, 10 * s));

    // The jack and where Windows plays.
    if (ImGui::BeginTable("##audio", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, 200 * s);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        const auto row = [&](const char* label, const char* value) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", label);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(value);
        };
        row(t.info_jack, status.jack == "headset"      ? t.jack_headset
                         : status.jack == "headphones" ? t.jack_headphones
                         : status.jack == "none"       ? t.jack_none
                                                       : t.unknown);
        row(t.windows_output, status.audio_switched ? t.output_controller : t.output_user);
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, 24 * s));

    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    const bool plugged = status.jack != "none";  // unknown: let the user try

    // The headset: a tone, the volume.
    ImGui::TextUnformatted(t.headset);
    if (button(t.test_sound, plugged && a.headphones && a.playing < 0)) {
        audio.play_tone();
    }
    if (a.playing >= 0) {
        ImGui::SameLine(0, 14 * s);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().lit), "%s",
                           a.playing == 1 ? t.tone_left : a.playing == 2 ? t.tone_right : "…");
    }
    help_text(!plugged ? t.plug_headset : !a.headphones ? t.no_endpoint : t.test_sound_text);
    if (a.volume) {
        ImGui::Dummy(ImVec2(0, 6 * s));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", t.volume);
        ImGui::SameLine(0, 14 * s);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(palette().track));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::ColorConvertU32ToFloat4(palette().hover));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::ColorConvertU32ToFloat4(palette().hover));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImGui::ColorConvertU32ToFloat4(palette().lit));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImGui::ColorConvertU32ToFloat4(palette().lit));
        float percent = std::round(*a.volume * 100.0f);
        ImGui::SetNextItemWidth(240 * s);
        if (ImGui::SliderFloat("##volume", &percent, 0.0f, 100.0f, "%.0f %%")) {
            audio.set_volume(percent / 100.0f);
        }
        ImGui::PopStyleColor(5);
    }
    ImGui::Dummy(ImVec2(0, 22 * s));

    // The microphone's level.
    ImGui::TextUnformatted(t.microphone);
    const bool has_microphone = status.jack == "headset" || status.jack.empty();
    if (button(a.microphone_open ? t.stop_microphone : t.test_microphone,
               a.microphone_open || (has_microphone && a.microphone_device))) {
        audio.set_microphone(!a.microphone_open);
    }
    if (a.microphone_open) {
        ImGui::SameLine(0, 14 * s);
        const float h = ImGui::GetFrameHeight();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (h - 10 * s) / 2);
        meter(a.level, s);
    }
    help_text(!plugged ? t.plug_headset : !has_microphone ? t.no_microphone : !a.microphone_device ? t.no_endpoint
                                                                                                  : t.microphone_text);
    if (!a.error.empty()) {
        ImGui::Dummy(ImVec2(0, 10 * s));
        help_text(a.error.c_str());
    }
    ImGui::PopTextWrapPos();
}

}  // namespace pad2link::ui
