#include "controller_view.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include "nanosvg.h"
#include "pad2link/protocol/report.hpp"
#include "pad2link/ui_host/palette.hpp"

namespace pad2link::ui {

namespace {

namespace button = protocol::button;

constexpr int kDrawingResource = 200;  // drawing.rc
// The drawing's own colours (the dark theme's), turned into the current palette's when drawn.
constexpr ImU32 kSvgPage = IM_COL32(0x0D, 0x13, 0x1B, 0xFF);
constexpr ImU32 kSvgInk = IM_COL32(0xE2, 0xE6, 0xEA, 0xFF);
constexpr ImU32 kSvgLine = IM_COL32(0x67, 0x70, 0x7B, 0xFF);
constexpr ImU32 kLitGlyph = IM_COL32(0xF2, 0xF5, 0xF9, 0xFF);  // on the accent, in both themes

ImU32 themed(ImU32 c) {
    const ImU32 opaque = c | IM_COL32_A_MASK;
    const ImU32 to = opaque == kSvgPage ? palette().page : opaque == kSvgInk ? palette().ink : opaque == kSvgLine ? palette().line : c;
    return (to & ~IM_COL32_A_MASK) | (c & IM_COL32_A_MASK);
}

struct Lit {
    const char* id;
    std::uint32_t bit;
};
constexpr Lit kButtons[] = {
    {"btn_a", button::kA},         {"btn_b", button::kB},         {"btn_x", button::kX},
    {"btn_y", button::kY},         {"btn_minus", button::kMinus}, {"btn_plus", button::kPlus},
    {"btn_capture", button::kCapture}, {"btn_home", button::kHome}, {"btn_c", button::kC},
    {"btn_l", button::kL},         {"btn_r", button::kR},         {"dpad_up", button::kUp},
    {"dpad_down", button::kDown},  {"dpad_left", button::kLeft},  {"dpad_right", button::kRight},
    {"stick_l", button::kLeftStick}, {"stick_r", button::kRightStick},
};

// nanosvg colours are 0xAABBGGRR, like ImU32.
ImU32 colour(unsigned int c, float opacity) {
    const auto alpha = static_cast<unsigned int>(((c >> 24) & 0xFF) * opacity);
    return (c & 0x00FFFFFF) | (alpha << 24);
}

// One cubic Bezier segment into points (the start point is already there).
void flatten(std::vector<ImVec2>& out, const float* p) {
    const ImVec2 p0(p[0], p[1]), c1(p[2], p[3]), c2(p[4], p[5]), p1(p[6], p[7]);
    const float length = std::hypot(c1.x - p0.x, c1.y - p0.y) + std::hypot(c2.x - c1.x, c2.y - c1.y) +
                         std::hypot(p1.x - c2.x, p1.y - c2.y);
    const int steps = std::clamp(static_cast<int>(std::ceil(length / 1.5f)), 1, 48);
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps), u = 1 - t;
        const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        out.emplace_back(a * p0.x + b * c1.x + c * c2.x + d * p1.x, a * p0.y + b * c1.y + c * c2.y + d * p1.y);
    }
}

float signed_area(const std::vector<ImVec2>& points) {
    float area = 0;
    for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
        area += points[j].x * points[i].y - points[i].x * points[j].y;
    }
    return area / 2;
}

}  // namespace

bool ControllerView::load(std::string& error) {
    HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(kDrawingResource), MAKEINTRESOURCEW(10));  // RT_RCDATA
    HGLOBAL loaded = found != nullptr ? LoadResource(nullptr, found) : nullptr;
    const void* data = loaded != nullptr ? LockResource(loaded) : nullptr;
    if (data == nullptr) {
        error = "the controller drawing is missing from the program";
        return false;
    }
    std::string text(static_cast<const char*>(data), SizeofResource(nullptr, found));  // nanosvg writes into it
    std::unique_ptr<NSVGimage, decltype(&nsvgDelete)> image(nsvgParse(text.data(), "px", 96.0f), nsvgDelete);
    if (!image || image->width <= 0) {
        error = "the controller drawing cannot be read";
        return false;
    }
    size_ = ImVec2(image->width, image->height);
    shapes_.clear();
    float cap_radius = 0, well_radius = 0;
    for (NSVGshape* s = image->shapes; s != nullptr; s = s->next) {
        if ((s->flags & NSVG_FLAGS_VISIBLE) == 0) {
            continue;
        }
        Shape shape;
        const std::string id = s->id;
        const auto dot = id.find('.');
        shape.base = id.substr(0, dot);
        shape.part = dot == std::string::npos ? "" : id.substr(dot + 1);
        if (s->fill.type == NSVG_PAINT_COLOR) {
            shape.fill = true;
            shape.fill_colour = colour(s->fill.color, s->opacity);
            shape.background_fill = (shape.fill_colour | IM_COL32_A_MASK) == kSvgPage;
        }
        if (s->stroke.type == NSVG_PAINT_COLOR && s->strokeWidth > 0) {
            shape.stroke_colour = colour(s->stroke.color, s->opacity);
            shape.stroke_width = s->strokeWidth;
        }
        shape.even_odd = s->fillRule == NSVG_FILLRULE_EVENODD;
        for (const auto& lit : kButtons) {
            if (shape.base == lit.id) {
                shape.button = lit.bit;
            }
        }
        if (shape.base == "stick_l" || shape.base == "stick_r") {
            const float radius = (s->bounds[2] - s->bounds[0]) / 2;
            if (shape.part.empty()) {
                shape.stick = shape.base == "stick_l" ? 1 : 2;
                cap_radius = radius;
            } else if (shape.part == "glyph") {
                shape.stick = shape.base == "stick_l" ? 1 : 2;
            } else if (shape.part == "well") {
                well_radius = radius;
                well_centres_[shape.base == "stick_l" ? 0 : 1] =
                    ImVec2((s->bounds[0] + s->bounds[2]) / 2, (s->bounds[1] + s->bounds[3]) / 2);
            }
        }
        for (NSVGpath* p = s->paths; p != nullptr; p = p->next) {
            Path path;
            path.closed = p->closed != 0;
            path.points.emplace_back(p->pts[0], p->pts[1]);
            for (int i = 0; i + 3 < p->npts; i += 3) {
                flatten(path.points, &p->pts[i * 2]);
            }
            // No zero-length segments (nanosvg closes a path with one): a thick line would draw a
            // spike there. A closed path does not repeat its first point either.
            const auto same = [](ImVec2 a, ImVec2 b) { return std::fabs(a.x - b.x) < 0.02f && std::fabs(a.y - b.y) < 0.02f; };
            std::vector<ImVec2> points;
            for (const auto& point : path.points) {
                if (points.empty() || !same(points.back(), point)) {
                    points.push_back(point);
                }
            }
            while (path.closed && points.size() > 2 && same(points.front(), points.back())) {
                points.pop_back();
            }
            path.points = std::move(points);
            path.area = signed_area(path.points);
            shape.paths.push_back(std::move(path));
        }
        shapes_.push_back(std::move(shape));
    }
    // The cap travels inside its well, like the real stick.
    stick_travel_ = std::max(0.0f, well_radius - cap_radius * 0.55f);
    well_radius_ = well_radius;
    return true;
}

void ControllerView::draw(ImDrawList* list, ImVec2 origin, float width, const ControllerInput& input) const {
    if (size_.x <= 0) {
        return;
    }
    const float scale = width / size_.x;
    std::vector<ImVec2> points;
    for (const auto& shape : shapes_) {
        ImVec2 offset(0, 0);
        if (shape.stick == 1) {
            offset = ImVec2(input.lx * stick_travel_, -input.ly * stick_travel_);
        } else if (shape.stick == 2) {
            offset = ImVec2(input.rx * stick_travel_, -input.ry * stick_travel_);
        }
        const bool lit = shape.button != 0 && (input.buttons & shape.button) != 0;
        const auto place = [&](const Path& path) {
            points.resize(path.points.size());
            for (std::size_t i = 0; i < path.points.size(); ++i) {
                points[i] = ImVec2(origin.x + (path.points[i].x + offset.x) * scale,
                                   origin.y + (path.points[i].y + offset.y) * scale);
            }
        };
        // ImGui fills clockwise shapes only (on screen, y down): a mirrored shape such as L is
        // counter-clockwise and its triangulation spills out.
        const auto place_clockwise = [&](const Path& path) {
            place(path);
            if (path.area < 0) {
                std::reverse(points.begin(), points.end());
            }
        };
        // Fill: a button in the page colour only shows when lit (its details, like HOME's door, always);
        // even-odd holes are painted back.
        const bool detail = !shape.part.empty() && shape.part != "glyph";
        if (shape.fill && (!shape.background_fill || lit || detail) && shape.part != "glyph") {
            const ImU32 fill = lit ? palette().lit : themed(shape.fill_colour);
            float largest = 0;
            for (const auto& path : shape.paths) {
                if (std::fabs(path.area) > std::fabs(largest)) {
                    largest = path.area;
                }
            }
            for (int pass = 0; pass < 2; ++pass) {  // outer contours, then holes
                for (const auto& path : shape.paths) {
                    const bool hole = shape.even_odd && (path.area > 0) != (largest > 0);
                    if (path.points.size() < 3 || hole != (pass == 1)) {
                        continue;
                    }
                    place_clockwise(path);
                    list->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), hole ? palette().page : fill);
                }
            }
        }
        if (shape.fill && shape.part == "glyph") {  // solid symbols (D-pad arrows, the house)
            for (const auto& path : shape.paths) {
                if (path.points.size() >= 3) {
                    place_clockwise(path);
                    list->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()),
                                               lit ? kLitGlyph : themed(shape.fill_colour));
                }
            }
        }
        if (shape.stroke_width > 0) {
            const ImU32 stroke = lit && shape.part == "glyph" ? kLitGlyph : themed(shape.stroke_colour);
            for (const auto& path : shape.paths) {
                if (path.points.size() < 2) {
                    continue;
                }
                place(path);
                list->AddPolyline(points.data(), static_cast<int>(points.size()), stroke,
                                  path.closed ? ImDrawFlags_Closed : ImDrawFlags_None,
                                  std::max(1.0f, shape.stroke_width * scale));
            }
        }
    }
}

void ControllerView::draw_trail(ImDrawList* list, ImVec2 origin, float width, int stick,
                                const std::vector<ImVec2>& positions) const {
    if (size_.x <= 0 || positions.size() < 2 || (stick != 1 && stick != 2)) {
        return;
    }
    const float scale = width / size_.x;
    const ImVec2 centre = well_centres_[stick - 1];
    const float reach = well_radius_ * 0.92f;  // inside the ring's line
    const auto at = [&](ImVec2 p) {
        return ImVec2(origin.x + (centre.x + p.x * reach) * scale, origin.y + (centre.y - p.y * reach) * scale);
    };
    const ImVec4 lit = ImGui::ColorConvertU32ToFloat4(palette().lit);
    for (std::size_t i = 1; i < positions.size(); ++i) {
        const float age = static_cast<float>(i) / static_cast<float>(positions.size() - 1);  // 0 oldest, 1 newest
        list->AddLine(at(positions[i - 1]), at(positions[i]),
                      ImGui::ColorConvertFloat4ToU32(ImVec4(lit.x, lit.y, lit.z, 0.85f * age)), std::max(1.5f, 2.2f * scale));
    }
}

}  // namespace pad2link::ui
