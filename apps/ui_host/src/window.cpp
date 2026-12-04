#include "pad2link/ui_host/window.hpp"

// clang-format off
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
// clang-format on

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <string>

#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "pad2link/ui_host/palette.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

namespace pad2link::ui_host {

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap_chain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resize_width = 0, g_resize_height = 0;
bool g_occluded = false;
float g_dpi = 1.0f;    // the monitor's scale
float g_scale = 1.0f;  // with the zoom
HWND g_window = nullptr;
WindowOptions g_options;

Theme g_theme = Theme::Dark;
bool g_theme_dirty = false;  // set_theme() or Windows' theme changed: applied before the next frame

using Clock = std::chrono::steady_clock;
bool g_keep_drawing = false;     // keep_drawing() during the last frame
Clock::time_point g_last_message{};
constexpr DWORD kIdleFrameMs = 250;                       // a quiet window: four frames a second
constexpr auto kSettleTime = std::chrono::milliseconds(300);  // frames after input (hover, clicks)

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

}  // namespace

// Windows' app theme (Settings > Personalization > Colors): light unless it says dark.
bool windows_light_theme() {
    DWORD value = 1, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value != 0;
}

namespace {

// The palette for the theme asked, and the title bar to match.
void choose_palette() {
    const bool light = g_theme == Theme::Light || (g_theme == Theme::Auto && windows_light_theme());
    ui::current_palette() = light ? &ui::kLightPalette : &ui::kDarkPalette;
    if (g_window != nullptr) {
        const BOOL dark = light ? FALSE : TRUE;
        DwmSetWindowAttribute(g_window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    }
}

// Colours and sizes for the current monitor's scale (rebuilt when the window changes monitor).
void apply_style(float scale) {
    ImGuiStyle style;
    if (ui::palette().light) {
        ImGui::StyleColorsLight(&style);
    } else {
        ImGui::StyleColorsDark(&style);
    }
    style.Colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(ui::palette().page);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(ui::palette().text);
    style.WindowPadding = ImVec2(28, 22);
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.FrameRounding = 5;
    style.FramePadding = ImVec2(12, 6);
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetStyle() = style;
}

DWORD window_style() {
    return g_options.min_width > 0 ? WS_OVERLAPPEDWINDOW : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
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
        case WM_GETMINMAXINFO:
            if (g_options.min_width > 0) {
                auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
                info->ptMinTrackSize = POINT{static_cast<LONG>(g_options.min_width * g_scale),
                                             static_cast<LONG>(g_options.min_height * g_scale)};
            }
            return 0;
        case WM_DPICHANGED: {
            g_dpi = static_cast<float>(HIWORD(wparam)) / 96.0f;
            g_scale = g_dpi * g_options.zoom;
            if (ImGui::GetCurrentContext() != nullptr) {
                apply_style(g_scale);
            }
            const auto* rect = reinterpret_cast<const RECT*>(lparam);
            SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (lparam != 0 && std::wcscmp(reinterpret_cast<const wchar_t*>(lparam), L"ImmersiveColorSet") == 0) {
                g_theme_dirty = true;  // Windows' theme changed
            }
            break;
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

HWND window() { return g_window; }

void keep_drawing() { g_keep_drawing = true; }

void set_theme(Theme theme) {
    if (theme != g_theme) {
        g_theme = theme;
        g_theme_dirty = true;
    }
}

int run(HINSTANCE instance, int show, const WindowOptions& options, const std::function<bool(const Frame&)>& draw) {
    g_options = options;
    ImGui_ImplWin32_EnableDpiAwareness();
    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    g_dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(monitor);
    g_scale = g_dpi * options.zoom;

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = options.class_name;
    RegisterClassExW(&window_class);

    // The client area at the monitor's scale, the frame around it; no larger than the monitor.
    RECT rect{0, 0, static_cast<LONG>(options.width * g_scale), static_cast<LONG>(options.height * g_scale)};
    AdjustWindowRectExForDpi(&rect, window_style(), FALSE, 0, static_cast<UINT>(g_dpi * 96));
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    const int width = std::min<int>(rect.right - rect.left, info.rcWork.right - info.rcWork.left);
    const int height = std::min<int>(rect.bottom - rect.top, info.rcWork.bottom - info.rcWork.top);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (options.centred) {
        x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
        y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - height) / 2;
    }
    g_window = CreateWindowExW(0, options.class_name, options.title, window_style(), x, y, width, height, nullptr,
                               nullptr, instance, nullptr);
    if (g_window == nullptr || !create_device(g_window)) {
        release_device();
        MessageBoxW(nullptr, L"Direct3D 11 is not available.", options.title, MB_OK | MB_ICONERROR);
        return 1;
    }
    choose_palette();  // the title bar in the window's colours (Windows 10 2004 and later)
    g_theme_dirty = false;
    ShowWindow(g_window, show);
    UpdateWindow(g_window);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // nothing to remember
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    apply_style(g_scale);
    char windows[MAX_PATH] = {};
    GetWindowsDirectoryA(windows, MAX_PATH);
    const std::string font_dir = std::string(windows) + "\\Fonts\\";
    Frame frame;
    frame.body = io.Fonts->AddFontFromFileTTF((font_dir + "segoeui.ttf").c_str(), 16.0f);
    frame.title = io.Fonts->AddFontFromFileTTF((font_dir + "segoeuib.ttf").c_str(), 22.0f);
    if (frame.body == nullptr) {
        frame.body = io.Fonts->AddFontDefault();
    }
    if (frame.title == nullptr) {
        frame.title = frame.body;
    }
    io.FontDefault = frame.body;
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX11_Init(g_device, g_context);

    bool running = true;
    while (running) {
        // Nothing asked to move and no input lately: sleep until a message, or the next quiet frame.
        if (!g_keep_drawing && Clock::now() - g_last_message > kSettleTime) {
            MsgWaitForMultipleObjectsEx(0, nullptr, kIdleFrameMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        g_keep_drawing = false;
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            g_last_message = Clock::now();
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
        if (g_theme_dirty) {
            g_theme_dirty = false;
            choose_palette();
            apply_style(g_scale);
        }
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
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar();
        frame.scale = g_scale;
        if (!draw(frame)) {
            running = false;
        }
        ImGui::End();
        ImGui::Render();

        const ImVec4 clear = ImGui::ColorConvertU32ToFloat4(ui::palette().page);
        const float clear_colour[4] = {clear.x, clear.y, clear.z, 1.0f};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear_colour);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_occluded = g_swap_chain->Present(1, 0) == DXGI_STATUS_OCCLUDED;  // with vsync
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_device();
    DestroyWindow(g_window);
    g_window = nullptr;
    UnregisterClassW(options.class_name, instance);
    return 0;
}

}  // namespace pad2link::ui_host
