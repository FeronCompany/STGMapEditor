#include "platform/Window.h"
#include "ui/UiRenderer.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>

#include <d3d11.h>
#include <dxgi1_2.h>

#include <chrono>
#include <thread>
#include <cstring>
#include <cwchar>
#include <string>

#include "diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_window {

InputState* g_input = nullptr;
void* g_input_hwnd = nullptr;
const wchar_t* kWindowClass = L"CecEditorWindow";
CursorKind g_cursor_kind = CursorKind::Arrow;

const wchar_t* cursorResource(CursorKind kind) {
    switch (kind) {
        case CursorKind::Hand: return MAKEINTRESOURCEW(32649);    // IDC_HAND
        case CursorKind::SizeWE: return MAKEINTRESOURCEW(32644);  // IDC_SIZEWE
        case CursorKind::SizeNS: return MAKEINTRESOURCEW(32645);  // IDC_SIZENS
        case CursorKind::SizeNWSE: return MAKEINTRESOURCEW(32642);  // IDC_SIZENWSE
        case CursorKind::SizeNESW: return MAKEINTRESOURCEW(32643);  // IDC_SIZENESW
        case CursorKind::SizeAll: return MAKEINTRESOURCEW(32646);   // IDC_SIZEALL
        default: return MAKEINTRESOURCEW(32512);                  // IDC_ARROW
    }
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring out(static_cast<size_t>(size > 0 ? size - 1 : 0), L'\0');
    if (size > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &out[0], size);
    return out;
}

void syncMousePosition(InputState& io, LPARAM lparam) {
    io.mouse.x = GET_X_LPARAM(lparam);
    io.mouse.y = GET_Y_LPARAM(lparam);
}

// 输入法在全角模式下会送来全角数字/标点，统一折叠成半角 ASCII；其余字符按 UTF-8 存入。
void appendTextChar(InputState& io, unsigned int ch) {
    if (ch >= 0xFF01 && ch <= 0xFF5E) ch -= 0xFEE0;
    if (ch == 0x3002) ch = '.';
    if (ch == 0x2212) ch = '-';
    if (ch < 32) return;
    char encoded[4];
    int n = 0;
    if (ch < 0x80) {
        encoded[n++] = static_cast<char>(ch);
    } else if (ch < 0x800) {
        encoded[n++] = static_cast<char>(0xC0 | (ch >> 6));
        encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
    } else if (ch < 0x10000) {
        encoded[n++] = static_cast<char>(0xE0 | (ch >> 12));
        encoded[n++] = static_cast<char>(0x80 | ((ch >> 6) & 0x3F));
        encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
    } else {
        encoded[n++] = static_cast<char>(0xF0 | (ch >> 18));
        encoded[n++] = static_cast<char>(0x80 | ((ch >> 12) & 0x3F));
        encoded[n++] = static_cast<char>(0x80 | ((ch >> 6) & 0x3F));
        encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
    }
    if (io.text_count + n < static_cast<int>(sizeof(io.text))) {
        for (int i = 0; i < n; ++i) io.text[io.text_count++] = encoded[i];
        io.text[io.text_count] = 0;
    }
}

// 把 UTF-16 宽字符串（IME 组合结果）按 Unicode 码点追加为 UTF-8 文本输入。
void appendTextWide(InputState& io, const wchar_t* text, size_t count) {
    if (!text) return;
    for (size_t i = 0; i < count; ++i) {
        unsigned int ch = static_cast<unsigned int>(text[i]);
        if (ch >= 0xD800 && ch <= 0xDBFF && i + 1 < count) {
            const unsigned int low = static_cast<unsigned int>(text[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                ch = 0x10000u + ((ch - 0xD800u) << 10) + (low - 0xDC00u);
                ++i;
            }
        }
        appendTextChar(io, ch);
    }
}

// 把输入法组合字符串（UTF-16）转换为 UTF-8 存入 InputState 供输入框实时显示。
void setImeCompositionWide(InputState& io, const wchar_t* text, size_t count) {
    io.ime_composition_len = 0;
    io.ime_composition[0] = '\0';
    if (!text) return;
    for (size_t i = 0; i < count; ++i) {
        unsigned int ch = static_cast<unsigned int>(text[i]);
        if (ch >= 0xD800 && ch <= 0xDBFF && i + 1 < count) {
            const unsigned int low = static_cast<unsigned int>(text[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                ch = 0x10000u + ((ch - 0xD800u) << 10) + (low - 0xDC00u);
                ++i;
            }
        }
        char encoded[4];
        int n = 0;
        if (ch < 0x80) {
            encoded[n++] = static_cast<char>(ch);
        } else if (ch < 0x800) {
            encoded[n++] = static_cast<char>(0xC0 | (ch >> 6));
            encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
        } else if (ch < 0x10000) {
            encoded[n++] = static_cast<char>(0xE0 | (ch >> 12));
            encoded[n++] = static_cast<char>(0x80 | ((ch >> 6) & 0x3F));
            encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
        } else {
            encoded[n++] = static_cast<char>(0xF0 | (ch >> 18));
            encoded[n++] = static_cast<char>(0x80 | ((ch >> 12) & 0x3F));
            encoded[n++] = static_cast<char>(0x80 | ((ch >> 6) & 0x3F));
            encoded[n++] = static_cast<char>(0x80 | (ch & 0x3F));
        }
        const int capacity = static_cast<int>(sizeof(io.ime_composition)) - 1;
        if (io.ime_composition_len + n > capacity) break;
        for (int k = 0; k < n; ++k) io.ime_composition[io.ime_composition_len++] = encoded[k];
        io.ime_composition[io.ime_composition_len] = '\0';
    }
}

// 按当前文本光标位置设置输入法组合窗口与候选窗口，避免候选面板跑到屏幕左上角。
void applyImeAnchor(HWND hwnd, const InputState& io) {
    if (!hwnd || !io.ime_active) return;
    HIMC himc = ImmGetContext(hwnd);
    if (!himc) return;
    COMPOSITIONFORM compose = {};
    compose.dwStyle = CFS_POINT;
    compose.ptCurrentPos.x = io.ime_x;
    compose.ptCurrentPos.y = io.ime_y + io.ime_height;
    ImmSetCompositionWindow(himc, &compose);
    CANDIDATEFORM candidate = {};
    candidate.dwIndex = 0;
    candidate.dwStyle = CFS_EXCLUDE;
    candidate.ptCurrentPos.x = io.ime_x;
    candidate.ptCurrentPos.y = io.ime_y;
    candidate.rcArea.left = io.ime_x;
    candidate.rcArea.top = io.ime_y;
    candidate.rcArea.right = io.ime_x + 1;
    candidate.rcArea.bottom = io.ime_y + io.ime_height;
    ImmSetCandidateWindow(himc, &candidate);
    ImmReleaseContext(hwnd, himc);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, cursorResource(g_cursor_kind)));
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        bool* closed = reinterpret_cast<bool*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (closed) *closed = true;
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        bool* closed = reinterpret_cast<bool*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (closed) *closed = true;
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (g_input && hwnd == g_input_hwnd) {
        InputState& io = *g_input;
        switch (msg) {
            case WM_MOUSEMOVE: {
                int x = GET_X_LPARAM(lparam);
                int y = GET_Y_LPARAM(lparam);
                io.mouse.delta_x += x - io.mouse.x;
                io.mouse.delta_y += y - io.mouse.y;
                io.mouse.x = x;
                io.mouse.y = y;
                return 0;
            }
            case WM_LBUTTONDOWN:
                // 按下时同步一次坐标：避免「上次移动位置」与真实点击点不一致（合成消息、滚轮后点击等）。
                syncMousePosition(io, lparam);
                io.mouse.left = true;
                io.mouse.left_pressed = true;
                SetCapture(hwnd);
                return 0;
            case WM_LBUTTONUP:
                syncMousePosition(io, lparam);
                io.mouse.left = false;
                io.mouse.left_released = true;
                ReleaseCapture();
                return 0;
            case WM_RBUTTONDOWN:
                syncMousePosition(io, lparam);
                io.mouse.right = true;
                io.mouse.right_pressed = true;
                SetCapture(hwnd);
                return 0;
            case WM_RBUTTONUP:
                syncMousePosition(io, lparam);
                io.mouse.right = false;
                io.mouse.right_released = true;
                ReleaseCapture();
                return 0;
            case WM_MBUTTONDOWN:
                syncMousePosition(io, lparam);
                io.mouse.middle = true;
                SetCapture(hwnd);
                return 0;
            case WM_MBUTTONUP:
                syncMousePosition(io, lparam);
                io.mouse.middle = false;
                ReleaseCapture();
                return 0;
            case WM_LBUTTONDBLCLK:
                // 双击的第二下是真实按下：与 WM_LBUTTONDOWN 同样置位左键按下/本次按下标志，
                // 否则画布上的连续落笔（如小笔刷涂抹材质遮罩）会丢掉第二下点击。
                syncMousePosition(io, lparam);
                io.mouse.double_click = true;
                io.mouse.left = true;
                io.mouse.left_pressed = true;
                SetCapture(hwnd);
                return 0;
            case WM_MOUSEWHEEL:
                io.mouse.wheel += GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA;
                return 0;
            case WM_KILLFOCUS:
                std::memset(io.key_down, 0, sizeof(io.key_down));
                std::memset(io.key_pressed, 0, sizeof(io.key_pressed));
                std::memset(io.key_repeat, 0, sizeof(io.key_repeat));
                io.mouse.left = false;
                io.mouse.right = false;
                io.mouse.middle = false;
                io.ctrl = false;
                io.shift = false;
                io.alt = false;
                return 0;
            case WM_SYSKEYDOWN:
            case WM_KEYDOWN: {
                if (msg == WM_SYSKEYDOWN && static_cast<int>(wparam) == VK_F4) {
                    return DefWindowProcW(hwnd, msg, wparam, lparam);
                }
                int key = static_cast<int>(wparam);
                if (key >= 0 && key < 256) {
                    if ((lparam & (1 << 30)) == 0) io.key_pressed[key] = true;
                    else io.key_repeat[key] = true;
                    io.key_down[key] = true;
                }
                io.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                io.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                io.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
                return 0;
            }
            case WM_CHAR: {
                appendTextChar(io, static_cast<unsigned int>(wparam));
                return 0;
            }
            case WM_IME_CHAR: {
                appendTextChar(io, static_cast<unsigned int>(wparam & 0xFFFF));
                return 0;
            }
            case WM_IME_STARTCOMPOSITION: {
                applyImeAnchor(hwnd, io);
                break;
            }
            case WM_IME_ENDCOMPOSITION: {
                io.ime_composition_len = 0;
                io.ime_composition[0] = '\0';
                break;
            }
            case WM_IME_COMPOSITION: {
                applyImeAnchor(hwnd, io);
                bool handled = false;
                // 中文/日文等输入法在候选确认后通过 GCS_RESULTSTR 给出 Unicode 结果字符串；
                // 主动取出并转成 UTF-8，避免只依赖 WM_IME_CHAR 导致中文无法输入或乱码。
                if (lparam & GCS_RESULTSTR) {
                    HIMC himc = ImmGetContext(hwnd);
                    if (himc) {
                        const LONG bytes = ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
                        if (bytes > 0) {
                            std::wstring result(static_cast<size_t>(bytes / static_cast<LONG>(sizeof(wchar_t))), L'\0');
                            const LONG copied =
                                ImmGetCompositionStringW(himc, GCS_RESULTSTR, &result[0], bytes);
                            if (copied > 0) {
                                appendTextWide(io, result.data(),
                                               static_cast<size_t>(copied) / sizeof(wchar_t));
                            }
                        }
                        ImmReleaseContext(hwnd, himc);
                    }
                    io.ime_composition_len = 0;
                    io.ime_composition[0] = '\0';
                    handled = true;
                }
                // 组合中的拼音/未确认文本通过 GCS_COMPSTR 采样，供输入框内实时预览。
                if (lparam & GCS_COMPSTR) {
                    HIMC himc = ImmGetContext(hwnd);
                    if (himc) {
                        const LONG bytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
                        if (bytes > 0) {
                            std::wstring comp(static_cast<size_t>(bytes / static_cast<LONG>(sizeof(wchar_t))), L'\0');
                            const LONG copied =
                                ImmGetCompositionStringW(himc, GCS_COMPSTR, &comp[0], bytes);
                            if (copied > 0) {
                                setImeCompositionWide(io, comp.data(),
                                                      static_cast<size_t>(copied) / sizeof(wchar_t));
                            } else {
                                io.ime_composition_len = 0;
                                io.ime_composition[0] = '\0';
                            }
                        } else {
                            io.ime_composition_len = 0;
                            io.ime_composition[0] = '\0';
                        }
                        ImmReleaseContext(hwnd, himc);
                    }
                    handled = true;
                }
                if (handled) return 0;
                break;
            }
            case WM_IME_REQUEST: {
                if (wparam == IMR_QUERYCHARPOSITION && lparam != 0 && io.ime_active) {
                    IMECHARPOSITION* char_pos = reinterpret_cast<IMECHARPOSITION*>(lparam);
                    POINT pt = {io.ime_x, io.ime_y + io.ime_height - 3};
                    ClientToScreen(hwnd, &pt);
                    RECT doc_rect = {};
                    GetClientRect(hwnd, &doc_rect);
                    MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&doc_rect), 2);
                    char_pos->pt = pt;
                    char_pos->cLineHeight = static_cast<UINT>(io.ime_height);
                    char_pos->rcDocument = doc_rect;
                    return TRUE;
                }
                break;
            }
            case WM_SYSKEYUP:
            case WM_KEYUP: {
                int key = static_cast<int>(wparam);
                if (key >= 0 && key < 256) io.key_down[key] = false;
                return 0;
            }
            default:
                break;
        }
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace detail_window
using namespace detail_window;

bool setClipboardTextUtf8(const std::string& text) {
    bool opened = false;
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (OpenClipboard(nullptr)) {
            opened = true;
            break;
        }
        Sleep(5);
    }
    if (!opened) return false;
    const std::wstring wide = utf8ToWide(text);
    const size_t byte_count = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, byte_count);
    if (!memory) {
        CloseClipboard();
        return false;
    }
    void* locked = GlobalLock(memory);
    if (!locked) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    if (!wide.empty()) std::memcpy(locked, wide.data(), wide.size() * sizeof(wchar_t));
    static_cast<wchar_t*>(locked)[wide.size()] = L'\0';
    GlobalUnlock(memory);
    if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory)) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool getClipboardTextUtf8(std::string* out_text) {
    if (!out_text) return false;
    out_text->clear();
    bool opened = false;
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (OpenClipboard(nullptr)) {
            opened = true;
            break;
        }
        Sleep(5);
    }
    if (!opened) return false;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data) {
        CloseClipboard();
        return false;
    }
    const wchar_t* wide = static_cast<const wchar_t*>(GlobalLock(data));
    if (!wide) {
        CloseClipboard();
        return false;
    }
    const int len = static_cast<int>(wcslen(wide));
    if (len > 0) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
        if (size > 0) {
            out_text->resize(static_cast<size_t>(size));
            WideCharToMultiByte(CP_UTF8, 0, wide, len, &(*out_text)[0], size, nullptr, nullptr);
        }
    }
    GlobalUnlock(data);
    CloseClipboard();
    return true;
}

int Win32Window::init(const char* title_utf8, int width, int height, void* shared_device, bool show_window) {
    HINSTANCE instance = GetModuleHandleW(nullptr);

    HICON app_icon_big = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                       GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                                       LR_DEFAULTCOLOR));
    HICON app_icon_small = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                         LR_DEFAULTCOLOR));
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS | CS_OWNDC;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hIcon = app_icon_big;
    wc.hIconSm = app_icon_small;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        LOG_FILE_ERROR("RegisterClassEx failed");
        return -1;
    }

    RECT rect = {0, 0, width, height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    closed_ = false;
    quit_ = false;
    mouse_captured_ = false;
    std::wstring wide_title = utf8ToWide(title_utf8);
    HWND hwnd = CreateWindowExW(0, kWindowClass, wide_title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                instance, nullptr);
    if (!hwnd) {
        LOG_FILE_ERROR("CreateWindowEx failed");
        return -1;
    }

    hwnd_ = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&closed_));
    if (app_icon_big) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app_icon_big));
    if (app_icon_small) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(app_icon_small));

    // 分层子窗口专门用来上屏：UpdateLayeredWindow 由 DWM 原子地换上一整张位图，
    // 不会像 BitBlt 那样出现「合成器读到一半」的半新半旧画面（快速旋转时的撕裂）。
    // WS_EX_TRANSPARENT 让它在命中测试里被跳过，鼠标/键盘仍然由父窗口处理。
    // 记录显示器刷新率：上屏按「一个刷新周期最多一次」节流，
    // 否则同一个刷新周期内写两次窗口表面，合成器必然读到半新半旧的画面（撕裂）。
    {
        HDC screen = GetDC(nullptr);
        const int hz = screen ? GetDeviceCaps(screen, VREFRESH) : 0;
        if (screen) ReleaseDC(nullptr, screen);
        refresh_hz_ = (hz > 1) ? hz : 60;
        LOG_FILE_INFO("display refresh: {} Hz", refresh_hz_);
    }

    createSurface(width, height, shared_device);
    if (show_window) show(false);

    LARGE_INTEGER counter = {};
    QueryPerformanceCounter(&counter);
    last_time_ = counter.QuadPart;

    LOG_FILE_INFO("window created {}x{}", width, height);
    return 0;
}

void Win32Window::show(bool maximized) {
    if (!hwnd_) return;
    ShowWindow(static_cast<HWND>(hwnd_), maximized ? SW_MAXIMIZE : SW_SHOW);
    UpdateWindow(static_cast<HWND>(hwnd_));
}

int Win32Window::destroy() {
    if (mouse_captured_) setMouseCaptured(false);
    destroyPresent();
    destroySurface();
    if (hwnd_) {
        HWND hwnd = static_cast<HWND>(hwnd_);
        if (IsWindow(hwnd)) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            DestroyWindow(hwnd);
        }
        hwnd_ = nullptr;
    }
    closed_ = true;
    return 0;
}

bool Win32Window::initPresent(void* shared_device) {
    if (!hwnd_ || width_ <= 0 || height_ <= 0) return false;

    auto* device = static_cast<ID3D11Device*>(shared_device);
    ID3D11DeviceContext* context = nullptr;
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (device) {
        device->AddRef();
        device->GetImmediateContext(&context);
    } else if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                        &device, &level, &context))) {
        LOG_FILE_INFO("D3D11 device creation failed; present falls back to GDI BitBlt");
        return false;
    }

    IDXGIDevice* dxgi_device = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory2* factory = nullptr;
    IDXGISwapChain1* chain = nullptr;
    bool ok = false;
    do {
        if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi_device)))) break;
        if (FAILED(dxgi_device->GetAdapter(&adapter))) break;
        if (FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&factory)))) break;

        DXGI_SWAP_CHAIN_DESC1 desc = {};
        desc.Width = static_cast<UINT>(width_);
        desc.Height = static_cast<UINT>(height_);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // 与我们的 BGRA DIB 一致，拷贝即 memcpy
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;  // flip 模型：Present 自带 vsync 同步
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (FAILED(factory->CreateSwapChainForHwnd(device, static_cast<HWND>(hwnd_), &desc, nullptr, nullptr, &chain)))
            break;

        // 后台缓冲 RTV：GPU UI 直接画在上面
        ID3D11Texture2D* back_texture = nullptr;
        if (SUCCEEDED(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back_texture)))) {
            ID3D11RenderTargetView* rtv = nullptr;
            if (SUCCEEDED(device->CreateRenderTargetView(back_texture, nullptr, &rtv))) backbuffer_rtv_ = rtv;
            back_texture->Release();
        }

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(width_);
        td.Height = static_cast<UINT>(height_);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Texture2D* upload = nullptr;
        if (FAILED(device->CreateTexture2D(&td, nullptr, &upload))) break;

        upload_texture_ = upload;
        swap_chain_ = chain;
        d3d_device_ = device;
        d3d_context_ = context;
        dxgi_ok_ = true;
        ok = true;
    } while (false);

    if (factory) factory->Release();
    if (adapter) adapter->Release();
    if (dxgi_device) dxgi_device->Release();
    if (!ok) {
        if (backbuffer_rtv_) {
            static_cast<ID3D11RenderTargetView*>(backbuffer_rtv_)->Release();
            backbuffer_rtv_ = nullptr;
        }
        if (chain) chain->Release();
        context->Release();
        device->Release();
        LOG_FILE_INFO("DXGI swap chain unavailable; present falls back to GDI BitBlt");
    }
    return ok;
}

void Win32Window::resizePresent(int width, int height) {
    if (!dxgi_ok_ || width <= 0 || height <= 0) return;
    static_cast<ID3D11DeviceContext*>(d3d_context_)->OMSetRenderTargets(0, nullptr, nullptr);
    auto* chain = static_cast<IDXGISwapChain1*>(swap_chain_);
    auto* device = static_cast<ID3D11Device*>(d3d_device_);
    if (upload_texture_) {
        static_cast<ID3D11Texture2D*>(upload_texture_)->Release();
        upload_texture_ = nullptr;
    }
    if (backbuffer_rtv_) {
        static_cast<ID3D11RenderTargetView*>(backbuffer_rtv_)->Release();
        backbuffer_rtv_ = nullptr;
    }
    if (FAILED(chain->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0))) {
        LOG_FILE_INFO("ResizeBuffers failed; present falls back to GDI BitBlt");
        destroyPresent();
        return;
    }

    // ResizeBuffers 会重建后台缓冲，旧的 RTV 已失效，必须按新缓冲重新创建，
    // 否则 GPU UI 没有可用的渲染目标，最大化/缩放后界面整块消失。
    ID3D11Texture2D* back_texture = nullptr;
    if (SUCCEEDED(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back_texture)))) {
        ID3D11RenderTargetView* rtv = nullptr;
        if (SUCCEEDED(device->CreateRenderTargetView(back_texture, nullptr, &rtv))) backbuffer_rtv_ = rtv;
        back_texture->Release();
    }
    if (!backbuffer_rtv_) {
        destroyPresent();
        return;
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Texture2D* upload = nullptr;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &upload))) {
        destroyPresent();
        return;
    }
    upload_texture_ = upload;
}

void Win32Window::destroyPresent() {
    if (backbuffer_rtv_) {
        static_cast<ID3D11RenderTargetView*>(backbuffer_rtv_)->Release();
        backbuffer_rtv_ = nullptr;
    }
    if (upload_texture_) {
        static_cast<ID3D11Texture2D*>(upload_texture_)->Release();
        upload_texture_ = nullptr;
    }
    if (swap_chain_) {
        static_cast<IDXGISwapChain1*>(swap_chain_)->Release();
        swap_chain_ = nullptr;
    }
    if (d3d_context_) {
        static_cast<ID3D11DeviceContext*>(d3d_context_)->Release();
        d3d_context_ = nullptr;
    }
    if (d3d_device_) {
        static_cast<ID3D11Device*>(d3d_device_)->Release();
        d3d_device_ = nullptr;
    }
    dxgi_ok_ = false;
}

bool Win32Window::presentFrameDxgi(bool direct, bool capture) {
    if (!dxgi_ok_ || !pixels_) return false;
    auto* context = static_cast<ID3D11DeviceContext*>(d3d_context_);
    auto* chain = static_cast<IDXGISwapChain1*>(swap_chain_);
    const size_t row_bytes = static_cast<size_t>(width_) * 4;
    if (!direct) {
        auto* upload = static_cast<ID3D11Texture2D*>(upload_texture_);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (!upload || FAILED(context->Map(upload, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
        for (int y = 0; y < height_; ++y) {
            std::memcpy(static_cast<unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                        pixels_ + static_cast<size_t>(y) * row_bytes, row_bytes);
        }
        context->Unmap(upload, 0);
        ID3D11Texture2D* back = nullptr;
        if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
        context->CopyResource(back, upload);
        back->Release();
    }
    if (ui_overlay_ && backbuffer_rtv_) {
        static_cast<UiRenderer*>(ui_overlay_)->submit(backbuffer_rtv_, width_, height_);
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
    if (capture && (direct || ui_overlay_)) {
        ID3D11Texture2D* back = nullptr;
        if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
        D3D11_TEXTURE2D_DESC desc = {};
        back->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D* staging = nullptr;
        const HRESULT created = static_cast<ID3D11Device*>(d3d_device_)->CreateTexture2D(&desc, nullptr, &staging);
        if (SUCCEEDED(created)) context->CopyResource(staging, back);
        back->Release();
        if (!staging) return false;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT hr = context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
        if (SUCCEEDED(hr)) {
            for (int y = 0; y < height_; ++y) {
                std::memcpy(pixels_ + static_cast<size_t>(y) * row_bytes,
                            static_cast<const unsigned char*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                            row_bytes);
            }
            context->Unmap(staging, 0);
        }
        staging->Release();
        if (FAILED(hr)) return false;
    }

    // sync interval 1：由 DXGI 与垂直同步对齐，不会出现部分更新的一帧；
    // 基准模式（vsync 关）传 0 以测真实渲染吞吐。
    const HRESULT hr = chain->Present(vsync_ ? 1u : 0u, 0);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            LOG_FILE_INFO("DXGI device removed; present falls back to GDI BitBlt");
            destroyPresent();
        }
        return false;
    }
    return true;
}

void Win32Window::createSurface(int width, int height, void* shared_device) {
    destroySurface();
    if (width <= 0 || height <= 0) return;

    HDC window_dc = GetDC(static_cast<HWND>(hwnd_));
    HDC mem_dc = CreateCompatibleDC(window_dc);

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;  // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(mem_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) {
        LOG_FILE_ERROR("CreateDIBSection failed");
        DeleteDC(mem_dc);
        ReleaseDC(static_cast<HWND>(hwnd_), window_dc);
        return;
    }

    SelectObject(mem_dc, bitmap);
    mem_dc_ = mem_dc;
    bitmap_ = bitmap;
    pixels_ = static_cast<unsigned char*>(bits);
    width_ = width;
    height_ = height;
    std::memset(pixels_, 0, static_cast<size_t>(width) * height * 4);

    // 尺寸变了要跟着改上屏用的交换链
    if (dxgi_ok_) {
        resizePresent(width, height);
    } else {
        initPresent(shared_device);
    }

    ReleaseDC(static_cast<HWND>(hwnd_), window_dc);
}

void Win32Window::destroySurface() {
    if (mem_dc_) {
        HDC dc = static_cast<HDC>(mem_dc_);
        if (bitmap_) {
            SelectObject(dc, nullptr);
            DeleteObject(static_cast<HBITMAP>(bitmap_));
            bitmap_ = nullptr;
        }
        DeleteDC(dc);
        mem_dc_ = nullptr;
    }
    pixels_ = nullptr;
    width_ = 0;
    height_ = 0;
}

void Win32Window::setTitle(const char* title_utf8) {
    if (!hwnd_) return;
    SetWindowTextW(static_cast<HWND>(hwnd_), utf8ToWide(title_utf8).c_str());
}

void Win32Window::setCursorKind(CursorKind kind) {
    if (kind == g_cursor_kind) return;
    g_cursor_kind = kind;
    if (!hwnd_ || closed_) return;
    POINT p = {};
    if (!GetCursorPos(&p) || !ScreenToClient(static_cast<HWND>(hwnd_), &p)) return;
    RECT rc = {};
    if (!GetClientRect(static_cast<HWND>(hwnd_), &rc) || !PtInRect(&rc, p)) return;
    SetCursor(LoadCursorW(nullptr, cursorResource(kind)));
}

void Win32Window::setMouseCaptured(bool captured) {
    if (mouse_captured_ == captured) return;
    if (!hwnd_) {
        mouse_captured_ = false;
        return;
    }
    mouse_captured_ = captured;
    if (captured) {
        ShowCursor(FALSE);
        RECT client = {};
        if (GetClientRect(static_cast<HWND>(hwnd_), &client)) {
            POINT top_left = {client.left, client.top};
            POINT bottom_right = {client.right, client.bottom};
            ClientToScreen(static_cast<HWND>(hwnd_), &top_left);
            ClientToScreen(static_cast<HWND>(hwnd_), &bottom_right);
            RECT clip = {top_left.x, top_left.y, bottom_right.x, bottom_right.y};
            ClipCursor(&clip);
        }
        centerMouse();
    } else {
        ClipCursor(nullptr);
        ShowCursor(TRUE);
    }
}

void Win32Window::centerMouse() {
    if (!hwnd_) return;
    RECT client = {};
    if (!GetClientRect(static_cast<HWND>(hwnd_), &client)) return;
    POINT center = {(client.left + client.right) / 2, (client.top + client.bottom) / 2};
    ClientToScreen(static_cast<HWND>(hwnd_), &center);
    SetCursorPos(center.x, center.y);
}

bool Win32Window::isForeground() const {
    return hwnd_ && GetForegroundWindow() == static_cast<HWND>(hwnd_);
}

void Win32Window::activate() {
    if (!hwnd_) return;
    HWND hwnd = static_cast<HWND>(hwnd_);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}

bool Win32Window::pump(InputState* io, bool own_messages_only) {
    if (!io) return false;
    if (!hwnd_ || closed_) {
        io->quit = true;
        return false;
    }

    io->mouse.delta_x = 0;
    io->mouse.delta_y = 0;
    io->mouse.wheel = 0;
    io->wheel_consumed = false;
    io->ui_draw_phase = false;
    io->mouse.left_pressed = false;
    io->mouse.left_released = false;
    io->mouse.right_pressed = false;
    io->mouse.right_released = false;
    io->mouse.double_click = false;
    std::memset(io->key_pressed, 0, sizeof(io->key_pressed));
    std::memset(io->key_repeat, 0, sizeof(io->key_repeat));
    io->text_count = 0;
    io->text[0] = 0;
    if (!io->ime_active) {
        io->ime_composition_len = 0;
        io->ime_composition[0] = '\0';
    }

    g_input = io;
    g_input_hwnd = hwnd_;

    MSG msg;
    // 取整个线程消息队列：输入法候选/组合窗口的辅助消息也需要正常派发，只按主窗口过滤会使中文输入法无法工作。
    const HWND message_filter = own_messages_only ? static_cast<HWND>(hwnd_) : nullptr;
    while (PeekMessageW(&msg, message_filter, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            closed_ = true;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_input_hwnd = nullptr;

    io->ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    io->shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    io->alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

    if (hwnd_ && io->ime_active) {
        if (!ime_anchor_valid_ || ime_anchor_x_ != io->ime_x || ime_anchor_y_ != io->ime_y ||
            ime_anchor_height_ != io->ime_height) {
            applyImeAnchor(static_cast<HWND>(hwnd_), *io);
            ime_anchor_valid_ = true;
            ime_anchor_x_ = io->ime_x;
            ime_anchor_y_ = io->ime_y;
            ime_anchor_height_ = io->ime_height;
        }
    } else {
        ime_anchor_valid_ = false;
    }

    if (hwnd_) {
        RECT client = {};
        GetClientRect(static_cast<HWND>(hwnd_), &client);
        int cw = client.right - client.left;
        int ch = client.bottom - client.top;
        if (cw > 0 && ch > 0 && (cw != width_ || ch != height_)) {
            createSurface(cw, ch);
            io->surface_changed = true;
        }
    }

    LARGE_INTEGER counter = {};
    LARGE_INTEGER frequency = {};
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    double dt = static_cast<double>(counter.QuadPart - last_time_) / static_cast<double>(frequency.QuadPart);
    last_time_ = counter.QuadPart;
    io->delta_time = static_cast<float>(dt < 0.0 || dt > 0.5 ? 0.016 : dt);

    if (closed_) io->quit = true;
    if (io->quit) quit_ = true;
    return !quit_;
}

namespace detail_window {
double nowSeconds() {
    static const double freq = [] {
        LARGE_INTEGER f = {};
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER c = {};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / freq;
}
}  // namespace detail_window
using namespace detail_window;

bool Win32Window::present(bool direct, bool capture) {
    if (!hwnd_ || !mem_dc_ || !pixels_ || closed_) return false;
    if (presentFrameDxgi(direct, capture)) {
        last_present_s_ = nowSeconds();
        return true;
    }
    // 直显模式下 DIB 并不是本帧画面，不能拿旧内容替代。
    if (direct || ui_overlay_) return false;

    const double now_s = nowSeconds();

    // GDI 回退路径：一个刷新周期内只允许写一次窗口表面，写两次必然有一次落在合成器读取过程中，
    // 快速旋转（每帧差异大）时就会看到「上下半帧对不齐」的撕裂。
    if (vsync_ && last_present_s_ > 0.0) {
        const double period = 1.0 / static_cast<double>(refresh_hz_);
        const double earliest = last_present_s_ + period * 0.95;
        while (nowSeconds() < earliest) {
            std::this_thread::yield();
        }
    }

    HDC window_dc = GetDC(static_cast<HWND>(hwnd_));
    BitBlt(window_dc, 0, 0, width_, height_, static_cast<HDC>(mem_dc_), 0, 0, SRCCOPY);
    ReleaseDC(static_cast<HWND>(hwnd_), window_dc);
    last_present_s_ = nowSeconds();

    if (vsync_) {
        // 保证这一帧的内容被本次合成取走，然后进入下一帧绘制（顺带完成按刷新率节流）。
        DwmFlush();
    }
    return true;
}

}  // namespace core
}  // namespace cec
