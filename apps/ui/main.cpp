// pad2link-ui: the settings and test window (Dear ImGui on Direct3D 11). It talks to the daemon
// over its pipe (src/ipc): status and settings, and the input states it pushes for the test page.
// A navigation column on the left, the page on the right (pages.hpp). Step 9 of docs/PLAN.md.
#include <windows.h>
#include <d3d11.h>

#include <string>

#include "audio_check.hpp"
#include "controller_view.hpp"
#include "daemon_link.hpp"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "pages.hpp"
#include "strings.hpp"
#include "theme.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

namespace {

namespace ui = pad2link::ui;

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
    style.Colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(ui::kPage);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(ui::kText);
    style.WindowPadding = ImVec2(28, 22);
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.FrameRounding = 5;
    style.FramePadding = ImVec2(12, 6);
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ImGui::GetStyle() = style;
}

enum class Page { Controller, Test, Audio, Diagnostic, Preferences, About };

// The navigation column: one row per page, the current one marked like Steam's lists.
void draw_navigation(Page& page, const ui::Strings& t, float s) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    list->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), ui::kPanel);
    ImGui::Dummy(ImVec2(0, 6 * s));
    const struct {
        Page page;
        const char* label;
    } rows[] = {{Page::Controller, t.nav_controller},
                {Page::Test, t.nav_test},
                {Page::Audio, t.nav_audio},
                {Page::Diagnostic, t.nav_diagnostic},
                {Page::Preferences, t.nav_preferences},
                {Page::About, t.nav_about}};
    const float height = 38 * s;
    for (const auto& row : rows) {
        const ImVec2 at(origin.x, ImGui::GetCursorScreenPos().y);
        ImGui::PushID(row.label);
        if (ImGui::InvisibleButton("##page", ImVec2(size.x, height))) {
            page = row.page;
        }
        const bool current = page == row.page;
        if (current || ImGui::IsItemHovered()) {
            list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + height), ui::kHover);
        }
        if (current) {
            list->AddRectFilled(at, ImVec2(at.x + 3 * s, at.y + height), ui::kLit);
        }
        list->AddText(ImVec2(at.x + 22 * s, at.y + (height - ImGui::GetTextLineHeight()) / 2),
                      current ? ui::kText : ui::kTextDim, row.label);
        ImGui::PopID();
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
            info->ptMinTrackSize = POINT{static_cast<LONG>(820 * g_dpi_scale), static_cast<LONG>(600 * g_dpi_scale)};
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
    const bool windows_french = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
    // One window: a second start (the icon's menu, a shortcut) brings the open one to the front.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Window");
    if (single == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(L"Pad2Link.Window", nullptr)) {
            ShowWindow(existing, IsIconic(existing) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(existing);
        }
        return 0;
    }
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
                                  static_cast<int>(1180 * g_dpi_scale), static_cast<int>(820 * g_dpi_scale), nullptr,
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
    char windows[MAX_PATH] = {};
    GetWindowsDirectoryA(windows, MAX_PATH);
    const std::string font_dir = std::string(windows) + "\\Fonts\\";
    ImFont* body = io.Fonts->AddFontFromFileTTF((font_dir + "segoeui.ttf").c_str(), 16.0f);
    ImFont* title = io.Fonts->AddFontFromFileTTF((font_dir + "segoeuib.ttf").c_str(), 22.0f);
    if (body == nullptr) {
        body = io.Fonts->AddFontDefault();
    }
    io.FontDefault = body;
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);

    ui::ControllerView view;
    std::string error;
    if (!view.load(error)) {
        MessageBoxA(window, error.c_str(), "Pad2Link", MB_OK | MB_ICONERROR);
    }
    ui::DaemonLink link;
    link.start();
    ui::AudioCheck audio;
    Page page = Page::Controller;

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
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar();
        // The language the daemon keeps (Windows' until it answers).
        const auto language = link.settings().language;
        const bool french = language == "fr" || (language != "en" && windows_french);
        const ui::Strings& text = french ? ui::kFrench : ui::kEnglish;
        ui::PageContext context{text, french, g_dpi_scale, title != nullptr ? title : body, link};
        ImGui::BeginChild("##navigation", ImVec2(230 * g_dpi_scale, 0), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar);
        draw_navigation(page, text, g_dpi_scale);
        ImGui::EndChild();
        ImGui::SameLine(0, 0);
        ImGui::BeginChild("##page", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
        switch (page) {
            case Page::Controller:
                ui::draw_controller_page(context);
                break;
            case Page::Test:
                ui::draw_test_page(context, view);
                break;
            case Page::Audio:
                ui::draw_audio_page(context, audio);
                break;
            case Page::Diagnostic:
                ui::draw_diagnostic_page(context);
                break;
            case Page::Preferences:
                ui::draw_preferences_page(context);
                break;
            case Page::About:
                ui::draw_about_page(context);
                break;
        }
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();

        const ImVec4 clear = ImGui::ColorConvertU32ToFloat4(ui::kPage);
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
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
