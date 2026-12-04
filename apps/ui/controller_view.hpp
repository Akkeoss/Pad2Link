// The controller drawing (assets/controller/s2pro_front.svg, embedded as a resource), drawn with
// ImGui's draw list: lines as anti-aliased polylines, the pressed buttons filled, the stick caps
// moved by the sticks. Shapes are found by their SVG ids (see tools/controller/build_controller_svg.py).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "imgui.h"

namespace pad2link::ui {

struct ControllerInput {
    std::uint32_t buttons = 0;  // protocol::button bits
    float lx = 0, ly = 0, rx = 0, ry = 0;  // -1..1, up positive
};

class ControllerView {
public:
    // Parses the embedded drawing. False (and `error`) when it is missing or unreadable.
    bool load(std::string& error);

    // Natural size (pixels at 96 dpi): the drawing keeps this aspect ratio.
    [[nodiscard]] ImVec2 size() const { return size_; }

    // Draws the controller scaled into `width` pixels from `origin` (top-left).
    void draw(ImDrawList* list, ImVec2 origin, float width, const ControllerInput& input) const;
    // A stick's recent positions (1 left, 2 right; -1..1, up positive, oldest first) as a line that
    // fades with age, across its well (full deflection on the outer ring), over draw()'s drawing.
    void draw_trail(ImDrawList* list, ImVec2 origin, float width, int stick, const std::vector<ImVec2>& positions) const;

private:
    struct Path {
        std::vector<ImVec2> points;  // flattened, natural units
        bool closed = false;
        float area = 0;  // signed, for even-odd holes
    };
    struct Shape {
        std::string base;  // the id before '.', e.g. "btn_a"
        std::string part;  // after it, e.g. "glyph"
        std::vector<Path> paths;
        bool fill = false;
        ImU32 fill_colour = 0;
        bool background_fill = false;  // filled with the page colour: only drawn when lit
        bool even_odd = false;
        ImU32 stroke_colour = 0;
        float stroke_width = 0;  // natural units, 0 = no stroke
        std::uint32_t button = 0;  // the protocol::button bit this shape lights for, or 0
        int stick = 0;             // 1 left, 2 right: moves with that stick
    };

    std::vector<Shape> shapes_;
    ImVec2 size_{};
    float stick_travel_ = 0;  // natural units, full deflection
    ImVec2 well_centres_[2]{};  // the sticks' wells, natural units
    float well_radius_ = 0;
};

}  // namespace pad2link::ui
