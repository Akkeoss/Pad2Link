// pad2link-ui: the settings and test window (Dear ImGui on Direct3D 11). It talks to the daemon
// over its pipe (src/ipc): status, and the input states it pushes for the test page. Step 9 of
// docs/PLAN.md; first page: test the inputs (the controller from the front, the buttons it cannot
// show as chips below, the sticks' values).
#include <windows.h>
#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>

#include "controller_view.hpp"
#include "daemon_link.hpp"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/report.hpp"
#include "strings.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

namespace {

namespace ui = pad2link::ui;
namespace proto = pad2link::protocol;

// The palette of the controller drawing (Steam's controller screen).
constexpr ImU32 kPage = IM_COL32(0x0D, 0x13, 0x1B, 0xFF);
constexpr ImU32 kLine = IM_COL32(0x67, 0x70, 0x7B, 0xFF);
constexpr ImU32 kLit = IM_COL32(0x3A, 0x7B, 0xD5, 0xFF);
constexpr ImU32 kText = IM_COL32(0xDC, 0xE1, 0xE8, 0xFF);
constexpr ImU32 kTextDim = IM_COL32(0x9A, 0xA3, 0xAE, 0xFF);
constexpr ImU32 kTextLit = IM_COL32(0xF2, 0xF5, 0xF9, 0xFF);

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap_chain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resize_width = 0, g_resize_height = 0;
bool g_occluded = false;
float g_dpi_scale = 1.0f;

void create_target() {
    ID3D11Texture2D* back = nullptr;
    g_swap_chain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (back != nullptr) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

void release_target() {
    if (g_target != nullptr) {
        g_target->Release();
        g_target = nullptr;
    }
}

bool create_device(HWND window) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferDesc.RefreshRate = {60, 1};
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                               &desc, &g_swap_chain, &g_device, &level, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED) {  // no GPU driver: software rendering
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc,
                                           &g_swap_chain, &g_device, &level, &g_context);
    }
    if (FAILED(hr)) {
        return false;
    }
    create_target();
    return true;
}

void release_device() {
    release_target();
    for (IUnknown** object : {reinterpret_cast<IUnknown**>(&g_swap_chain), reinterpret_cast<IUnknown**>(&g_context),
                              reinterpret_cast<IUnknown**>(&g_device)}) {
        if (*object != nullptr) {
            (*object)->Release();
            *object = nullptr;
        }
    }
}

// Colours and sizes for the current monitor's scale (rebuilt when the window changes monitor).
void apply_style(float scale) {
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.Colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(kPage);
    style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(kText);
    style.WindowPadding = ImVec2(28, 22);
    style.WindowBorderSize = 0;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetStyle() = style;
}

// With the controller's calibration (from the daemon), or a typical centre and travel without it.
float stick_value(std::uint16_t raw, const std::optional<proto::StickCalibration>& stick, bool y) {
    static const proto::AxisCalibration typical{2048, 1450, 1450};
    return proto::apply_axis_calibration(stick ? (y ? stick->y : stick->x) : typical, raw);
}

struct Fonts {
    ImFont* body = nullptr;
    ImFont* title = nullptr;
};

void chip(ImDrawList* list, ImVec2 at, ImVec2 size, const char* label, bool lit) {
    const float r = 6.0f * g_dpi_scale;
    if (lit) {
        list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), kLit, r);
    }
    list->AddRect(at, ImVec2(at.x + size.x, at.y + size.y), kLine, r, 0, 1.5f * g_dpi_scale);
    const ImVec2 text = ImGui::CalcTextSize(label);
    list->AddText(ImVec2(at.x + (size.x - text.x) / 2, at.y + (size.y - text.y) / 2), lit ? kTextLit : kTextDim, label);
}

std::string axis_text(const char* name, float x, float y, bool french) {
    const auto shown = [](float v) { return std::fabs(v) < 0.005f ? 0.0f : v; };  // no "-0.00"
    x = shown(x);
    y = shown(y);
    char text[96];
    std::snprintf(text, sizeof(text), "%s    x %+.2f    y %+.2f", name, static_cast<double>(x), static_cast<double>(y));
    std::string s = text;
    if (french) {
        std::replace(s.begin(), s.end(), '.', ',');
    }
    return s;
}

void draw_test_page(const ui::Strings& t, bool french, const ui::ControllerView& view, const ui::DaemonLink& link,
                    const Fonts& fonts) {
    const auto status = link.status();
    const auto input = link.input();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float s = g_dpi_scale;

    // Header: the controller's name, how it is connected, its battery.
    ImGui::PushFont(fonts.title, 22.0f);
    ImGui::TextUnformatted(t.controller);
    ImGui::PopFont();
    const char* badge = status.link == "usb" ? t.usb : status.link == "bluetooth" ? t.bluetooth : t.not_connected;
    ImGui::SameLine(0, 14 * s);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::CalcTextSize(badge);
    const ImVec2 pad(9 * s, 3 * s);
    const float shift = (ImGui::GetTextLineHeightWithSpacing() - size.y) / 2;
    list->AddRect(ImVec2(at.x, at.y + shift - pad.y + 2 * s), ImVec2(at.x + size.x + 2 * pad.x, at.y + shift + size.y + pad.y + 2 * s),
                  kLine, 5 * s, 0, 1.5f * s);
    list->AddText(ImVec2(at.x + pad.x, at.y + shift + 2 * s), kTextDim, badge);
    ImGui::Dummy(ImVec2(size.x + 2 * pad.x, size.y));
    if (status.battery && status.link != "none") {
        char battery[64];
        std::snprintf(battery, sizeof(battery), "%s%d %%%s", t.battery, *status.battery, status.charging ? t.charging : "");
        ImGui::SameLine(0, 18 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", battery);
    }
    ImGui::Spacing();

    // The drawing, as large as the window allows above the chips and values.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float below = 150 * s;
    const ImVec2 natural = view.size();
    const float width = std::max(100.0f, std::min(avail.x, (avail.y - below) * natural.x / natural.y));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float left = origin.x + (avail.x - width) / 2;
    ui::ControllerInput state;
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
    float x = left + std::max(0.0f, (width - groups_width) / 2);
    const float y = ImGui::GetCursorScreenPos().y;
    for (const auto& group : groups) {
        list->AddText(ImVec2(x, y), kTextDim, group.title);
        float cx = x;
        for (const auto& c : group.chips) {
            chip(list, ImVec2(cx, y + ImGui::GetTextLineHeightWithSpacing() + 4 * s), chip_size, c.name,
                 input.fresh && (input.buttons & c.bit) != 0);
            cx += chip_size.x + gap;
        }
        x = cx + 48 * s - gap;
    }
    ImGui::Dummy(ImVec2(avail.x, ImGui::GetTextLineHeightWithSpacing() + chip_size.y + 18 * s));

    // The sticks' values, grey, and what is missing when nothing moves.
    const float values_x = left + std::max(0.0f, (width - groups_width) / 2);
    ImGui::SetCursorScreenPos(ImVec2(values_x, ImGui::GetCursorScreenPos().y));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kLine));
    ImGui::TextUnformatted(axis_text(t.left_stick, state.lx, state.ly, french).c_str());
    ImGui::SameLine(values_x + groups_width / 2 + 24 * s - ImGui::GetWindowPos().x);
    ImGui::TextUnformatted(axis_text(t.right_stick, state.rx, state.ry, french).c_str());
    ImGui::PopStyleColor();
    const char* hint = !status.daemon ? t.no_daemon : status.link == "none" ? t.waiting : !input.fresh ? t.no_input : nullptr;
    if (hint != nullptr) {
        ImGui::Spacing();
        ImGui::SetCursorScreenPos(ImVec2(values_x, ImGui::GetCursorScreenPos().y));
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTextDim), "%s", hint);
    }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) {
        return TRUE;
    }
    switch (message) {
        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED) {
                g_resize_width = LOWORD(lparam);
                g_resize_height = HIWORD(lparam);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize = POINT{static_cast<LONG>(640 * g_dpi_scale), static_cast<LONG>(560 * g_dpi_scale)};
            return 0;
        }
        case WM_DPICHANGED: {
            g_dpi_scale = static_cast<float>(HIWORD(wparam)) / 96.0f;
            apply_style(g_dpi_scale);
            const auto* rect = reinterpret_cast<const RECT*>(lparam);
            SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wparam & 0xFFF0) == SC_KEYMENU) {  // no menu bar: Alt does nothing
                return 0;
            }
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    const bool french = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
    const ui::Strings& text = french ? ui::kFrench : ui::kEnglish;
    ImGui_ImplWin32_EnableDpiAwareness();
    POINT cursor{};
    GetCursorPos(&cursor);
    g_dpi_scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = L"Pad2Link.Window";
    RegisterClassExW(&window_class);
    HWND window = CreateWindowExW(0, window_class.lpszClassName, L"Pad2Link", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                  static_cast<int>(1000 * g_dpi_scale), static_cast<int>(800 * g_dpi_scale), nullptr,
                                  nullptr, instance, nullptr);
    if (window == nullptr || !create_device(window)) {
        release_device();
        MessageBoxW(nullptr, L"Direct3D 11 is not available.", L"Pad2Link", MB_OK | MB_ICONERROR);
        return 1;
    }
    ShowWindow(window, show);
    UpdateWindow(window);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // nothing to remember yet
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    apply_style(g_dpi_scale);
    Fonts fonts;
    char windows[MAX_PATH] = {};
    GetWindowsDirectoryA(windows, MAX_PATH);
    const std::string font_dir = std::string(windows) + "\\Fonts\\";
    fonts.body = io.Fonts->AddFontFromFileTTF((font_dir + "segoeui.ttf").c_str(), 16.0f);
    fonts.title = io.Fonts->AddFontFromFileTTF((font_dir + "segoeuib.ttf").c_str(), 22.0f);
    if (fonts.body == nullptr) {
        fonts.body = io.Fonts->AddFontDefault();
    }
    if (fonts.title == nullptr) {
        fonts.title = fonts.body;
    }
    io.FontDefault = fonts.body;
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);

    ui::ControllerView view;
    std::string error;
    if (!view.load(error)) {
        MessageBoxA(window, error.c_str(), "Pad2Link", MB_OK | MB_ICONERROR);
    }
    ui::DaemonLink link;
    link.start();

    bool running = true;
    while (running) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) {
                running = false;
            }
        }
        if (!running) {
            break;
        }
        if (g_occluded && g_swap_chain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            Sleep(50);  // minimised or hidden: nothing to draw
            continue;
        }
        g_occluded = false;
        if (g_resize_width != 0 && g_resize_height != 0) {
            release_target();
            g_swap_chain->ResizeBuffers(0, g_resize_width, g_resize_height, DXGI_FORMAT_UNKNOWN, 0);
            g_resize_width = g_resize_height = 0;
            create_target();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::Begin("##page", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        draw_test_page(text, french, view, link, fonts);
        ImGui::End();
        ImGui::Render();

        const ImVec4 clear = ImGui::ColorConvertU32ToFloat4(kPage);
        const float clear_colour[4] = {clear.x, clear.y, clear.z, 1.0f};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear_colour);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_occluded = g_swap_chain->Present(1, 0) == DXGI_STATUS_OCCLUDED;  // with vsync
    }

    link.stop();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_device();
    DestroyWindow(window);
    UnregisterClassW(window_class.lpszClassName, instance);
    return 0;
}
