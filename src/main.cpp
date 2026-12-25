#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <xinput.h>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <vector>
#include <algorithm>
#include "gl_loader.h"
#include "math_util.h"
#include "audio.h"
#include "renderer.h"
#include "game.h"

// Dynamic XInput loading (never crashes on any Windows version!)
typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD, XINPUT_STATE*);
typedef DWORD (WINAPI *PFN_XInputSetState)(DWORD, XINPUT_VIBRATION*);
static PFN_XInputGetState pXInputGetState = nullptr;
static PFN_XInputSetState pXInputSetState = nullptr;

static void initXInput() {
    HMODULE mod = LoadLibraryA("xinput1_4.dll");
    if (!mod) mod = LoadLibraryA("xinput9_1_0.dll");
    if (!mod) mod = LoadLibraryA("xinput1_3.dll");
    if (mod) {
        pXInputGetState = reinterpret_cast<PFN_XInputGetState>(reinterpret_cast<void*>(GetProcAddress(mod, "XInputGetState")));
        pXInputSetState = reinterpret_cast<PFN_XInputSetState>(reinterpret_cast<void*>(GetProcAddress(mod, "XInputSetState")));
    }
}

struct WindowApp {
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    int width = 1280;
    int height = 720;
    bool running = true;
    bool focused = true;
    bool fullscreen = false;
    WINDOWPLACEMENT prevPlacement{};

    bool keys[256]{};
    bool keysPrev[256]{};
    bool keysLatch[256]{};
    bool mouseDown[3]{};
    bool mousePrev[3]{};
    bool mouseLatch[3]{};
    Vec2 mousePos = {640.0f, 360.0f};
    bool cursorHidden = false;

    Renderer* renderer = nullptr;
};

static WindowApp gApp;

static void toggleFullscreen() {
    DWORD style = GetWindowLong(gApp.hwnd, GWL_STYLE);
    if (!gApp.fullscreen) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        gApp.prevPlacement.length = sizeof(gApp.prevPlacement);
        if (GetWindowPlacement(gApp.hwnd, &gApp.prevPlacement) &&
            GetMonitorInfo(MonitorFromWindow(gApp.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLong(gApp.hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(gApp.hwnd, HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            gApp.fullscreen = true;
        }
    } else {
        SetWindowLong(gApp.hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(gApp.hwnd, &gApp.prevPlacement);
        SetWindowPos(gApp.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        gApp.fullscreen = false;
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (gApp.hwnd && hwnd != gApp.hwnd) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!gApp.hwnd) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            gApp.running = false;
            PostQuitMessage(0);
            return 0;

        case WM_SIZE: {
            int w = LOWORD(lp);
            int h = HIWORD(lp);
            if (w > 0 && h > 0) {
                gApp.width = w;
                gApp.height = h;
                if (gApp.renderer) gApp.renderer->resize(w, h);
            }
            return 0;
        }

        case WM_SETFOCUS:
            gApp.focused = true;
            return 0;

        case WM_KILLFOCUS:
            gApp.focused = false;
            std::memset(gApp.keys, 0, sizeof(gApp.keys));
            std::memset(gApp.mouseDown, 0, sizeof(gApp.mouseDown));
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && gApp.focused) {
                SetCursor(nullptr); // Hide OS cursor inside game viewport (custom HUD crosshair active)
                return TRUE;
            }
            break;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (wp == VK_F11 || (wp == VK_RETURN && (GetKeyState(VK_MENU) & 0x8000))) {
                toggleFullscreen();
                return 0;
            }
            if (wp < 256) {
                if (!gApp.keys[wp]) gApp.keysLatch[wp] = true;
                gApp.keys[wp] = true;
            }
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (wp < 256) gApp.keys[wp] = false;
            return 0;

        case WM_LBUTTONDOWN: gApp.mouseDown[0] = true; gApp.mouseLatch[0] = true; SetCapture(hwnd); return 0;
        case WM_LBUTTONUP:   gApp.mouseDown[0] = false; ReleaseCapture(); return 0;
        case WM_RBUTTONDOWN: gApp.mouseDown[1] = true; gApp.mouseLatch[1] = true; SetCapture(hwnd); return 0;
        case WM_RBUTTONUP:   gApp.mouseDown[1] = false; ReleaseCapture(); return 0;
        case WM_MBUTTONDOWN: gApp.mouseDown[2] = true; gApp.mouseLatch[2] = true; return 0;
        case WM_MBUTTONUP:   gApp.mouseDown[2] = false; return 0;

        case WM_MOUSEMOVE:
            gApp.mousePos.x = (float)GET_X_LPARAM(lp);
            gApp.mousePos.y = (float)GET_Y_LPARAM(lp);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool initOpenGLWindow(HINSTANCE hInst) {
    // Enable Crisp Native High-DPI Rendering on Windows 10/11
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        typedef BOOL (WINAPI *PFN_SetDpiCtx)(DPI_AWARENESS_CONTEXT);
        auto fn = reinterpret_cast<PFN_SetDpiCtx>(reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")));
        if (fn) fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"EclipseBladeWndClass";
    RegisterClassExW(&wc);

    // 1. Dummy window to bootstrap WGL Core Profile extensions
    HWND dummy = CreateWindowExW(0, wc.lpszClassName, L"Dummy", WS_OVERLAPPEDWINDOW,
                                 0, 0, 100, 100, nullptr, nullptr, hInst, nullptr);
    HDC dummyDC = GetDC(dummy);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    int pf = ChoosePixelFormat(dummyDC, &pfd);
    SetPixelFormat(dummyDC, pf, &pfd);
    HGLRC dummyRC = wglCreateContext(dummyDC);
    wglMakeCurrent(dummyDC, dummyRC);

    wglCreateContextAttribsARB = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    wglChoosePixelFormatARB    = reinterpret_cast<PFNWGLCHOOSEPIXELFORMATARBPROC>(reinterpret_cast<void*>(wglGetProcAddress("wglChoosePixelFormatARB")));

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(dummyRC);
    ReleaseDC(dummy, dummyDC);
    DestroyWindow(dummy);

    // 2. Create Actual Game Window (centered, crisp 1280x720 or 85% of screen)
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    gApp.width = std::min(1440, (int)(screenW * 0.85f));
    gApp.height = std::min(810, (int)(screenH * 0.85f));

    RECT rc = {0, 0, gApp.width, gApp.height};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int posX = (screenW - winW) / 2;
    int posY = (screenH - winH) / 2;

    gApp.hwnd = CreateWindowExW(0, wc.lpszClassName, L"ECLIPSE BLADE  —  Crimson Sanctuary",
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                posX, posY, winW, winH, nullptr, nullptr, hInst, nullptr);
    if (!gApp.hwnd) return false;

    // Dark Titlebar on Windows 10/11!
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(gApp.hwnd, 20, &darkMode, sizeof(darkMode));
    DwmSetWindowAttribute(gApp.hwnd, 19, &darkMode, sizeof(darkMode));

    gApp.hdc = GetDC(gApp.hwnd);
    if (wglChoosePixelFormatARB) {
        const int pixAttribs[] = {
            WGL_DRAW_TO_WINDOW_ARB, GL_TRUE,
            WGL_SUPPORT_OPENGL_ARB, GL_TRUE,
            WGL_DOUBLE_BUFFER_ARB,  GL_TRUE,
            WGL_PIXEL_TYPE_ARB,     WGL_TYPE_RGBA_ARB,
            WGL_COLOR_BITS_ARB,     32,
            WGL_ALPHA_BITS_ARB,     8,
            0
        };
        int chosenPF = 0;
        UINT numFormats = 0;
        if (wglChoosePixelFormatARB(gApp.hdc, pixAttribs, nullptr, 1, &chosenPF, &numFormats) && numFormats > 0) {
            PIXELFORMATDESCRIPTOR realPfd{};
            DescribePixelFormat(gApp.hdc, chosenPF, sizeof(realPfd), &realPfd);
            SetPixelFormat(gApp.hdc, chosenPF, &realPfd);
        } else {
            int fallback = ChoosePixelFormat(gApp.hdc, &pfd);
            SetPixelFormat(gApp.hdc, fallback, &pfd);
        }
    } else {
        int fallback = ChoosePixelFormat(gApp.hdc, &pfd);
        SetPixelFormat(gApp.hdc, fallback, &pfd);
    }

    if (wglCreateContextAttribsARB) {
        const int ctxAttribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
            WGL_CONTEXT_MINOR_VERSION_ARB, 3,
            WGL_CONTEXT_PROFILE_MASK_ARB,  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        gApp.hglrc = wglCreateContextAttribsARB(gApp.hdc, nullptr, ctxAttribs);
    }
    if (!gApp.hglrc) {
        gApp.hglrc = wglCreateContext(gApp.hdc);
    }
    if (!gApp.hglrc || !wglMakeCurrent(gApp.hdc, gApp.hglrc)) {
        MessageBoxA(gApp.hwnd, "Failed to initialize OpenGL 3.3 Core context.", "EclipseBlade Error", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!loadGLFunctions()) {
        MessageBoxA(gApp.hwnd, "Your GPU driver does not support required OpenGL 3.3 functions.", "EclipseBlade Error", MB_OK | MB_ICONERROR);
        return false;
    }

    // Enable VSync for buttery frame pacing and zero coil whine
    if (wglSwapIntervalEXT) wglSwapIntervalEXT(1);
    return true;
}

static void saveScreenshotBMP(const char* filename, int w, int h) {
    if (w <= 0 || h <= 0) return;
    int rowStride = (w * 3 + 3) & ~3;
    std::vector<uint8_t> pixels((size_t)rowStride * (size_t)h);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_BGR_EXT, GL_UNSIGNED_BYTE, pixels.data());

    FILE* f = std::fopen(filename, "wb");
    if (!f) return;
    uint32_t dataSize = (uint32_t)pixels.size();
    uint32_t fileSize = 54 + dataSize;
    uint8_t header[54]{};
    header[0] = 'B'; header[1] = 'M';
    std::memcpy(header + 2, &fileSize, 4);
    uint32_t off = 54; std::memcpy(header + 10, &off, 4);
    uint32_t infoSz = 40; std::memcpy(header + 14, &infoSz, 4);
    std::memcpy(header + 18, &w, 4);
    std::memcpy(header + 22, &h, 4);
    uint16_t planes = 1; std::memcpy(header + 26, &planes, 2);
    uint16_t bpp = 24; std::memcpy(header + 28, &bpp, 2);
    std::memcpy(header + 34, &dataSize, 4);
    std::fwrite(header, 1, 54, f);
    std::fwrite(pixels.data(), 1, pixels.size(), f);
    std::fclose(f);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    if (!initOpenGLWindow(hInst)) return 1;
    initXInput();

    AudioEngine audio;
    audio.init();

    Renderer renderer;
    gApp.renderer = &renderer;
    if (!renderer.init(gApp.width, gApp.height)) {
        audio.shutdown();
        return 1;
    }

    Game game;
    game.init(&renderer, &audio);

    // High-resolution performance counter
    LARGE_INTEGER freq{}, lastTick{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&lastTick);

    WORD prevPadBtns = 0;
    bool prevRT = false, prevLT = false;

    while (gApp.running && !game.requestQuit) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                gApp.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!gApp.running) break;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = (float)((double)(now.QuadPart - lastTick.QuadPart) / (double)freq.QuadPart);
        lastTick = now;

        // Build unified Keyboard + Mouse + XInput Gamepad state
        InputState in{};
        auto keyDown = [&](int vk) { return gApp.keys[vk]; };
        auto keyTrig = [&](int vk) { return gApp.keysLatch[vk] || (gApp.keys[vk] && !gApp.keysPrev[vk]); };
        auto mouseTrig = [&](int b) { return gApp.mouseLatch[b] || (gApp.mouseDown[b] && !gApp.mousePrev[b]); };

        Vec2 move = {0, 0};
        if (keyDown('W') || keyDown(VK_UP))    move.y += 1.0f;
        if (keyDown('S') || keyDown(VK_DOWN))  move.y -= 1.0f;
        if (keyDown('A') || keyDown(VK_LEFT))  move.x -= 1.0f;
        if (keyDown('D') || keyDown(VK_RIGHT)) move.x += 1.0f;
        if (lenSq(move) > 1.0f) move = normalize(move);

        in.moveDir = move;
        in.mouseScreen = gApp.mousePos;
        in.mouseWorld = renderer.screenToWorld(gApp.mousePos);
        in.aimDir = normalize(in.mouseWorld - game.player.pos);

        in.lightDown     = gApp.mouseDown[0] || keyDown('J');
        in.lightPressed  = mouseTrig(0) || keyTrig('J');
        in.heavyDown     = gApp.mouseDown[1] || keyDown('K');
        in.heavyPressed  = mouseTrig(1) || keyTrig('K');
        in.heavyReleased = (!gApp.mouseDown[1] && gApp.mousePrev[1]) || (!keyDown('K') && gApp.keysPrev['K']);
        in.dashPressed   = keyTrig(VK_SPACE) || keyTrig(VK_SHIFT) || keyTrig(VK_LSHIFT);
        in.parryPressed  = keyTrig('Q') || keyTrig('E') || mouseTrig(2);
        in.overdrivePressed = keyTrig('R') || keyTrig('F');
        in.pausePressed  = keyTrig(VK_ESCAPE);
        in.mutePressed   = keyTrig('M');
        in.confirmPressed = keyTrig(VK_RETURN);
        in.key1Pressed   = keyTrig('1');
        in.key2Pressed   = keyTrig('2');
        in.key3Pressed   = keyTrig('3');
        in.mouseLeftClicked = mouseTrig(0);

        // Optional XInput Gamepad Polling + Haptic Rumble
        if (pXInputGetState) {
            XINPUT_STATE xs{};
            if (pXInputGetState(0, &xs) == ERROR_SUCCESS) {
                auto normStick = [](SHORT v, float dead) {
                    float f = (float)v / 32767.0f;
                    if (std::fabs(f) < dead) return 0.0f;
                    return clampf((f - (f > 0 ? dead : -dead)) / (1.0f - dead), -1.0f, 1.0f);
                };
                Vec2 ls = {normStick(xs.Gamepad.sThumbLX, 0.22f), normStick(xs.Gamepad.sThumbLY, 0.22f)};
                Vec2 rs = {normStick(xs.Gamepad.sThumbRX, 0.24f), normStick(xs.Gamepad.sThumbRY, 0.24f)};
                if (lenSq(ls) > 0.04f) {
                    in.moveDir = (lenSq(ls) > 1.0f) ? normalize(ls) : ls;
                    in.usingGamepad = true;
                }
                if (lenSq(rs) > 0.05f) {
                    in.aimDir = normalize(rs);
                    in.usingGamepad = true;
                } else if (in.usingGamepad && lenSq(ls) > 0.05f) {
                    in.aimDir = normalize(ls);
                }

                WORD b = xs.Gamepad.wButtons;
                auto padTrig = [&](WORD mask) { return (b & mask) && !(prevPadBtns & mask); };
                bool rt = xs.Gamepad.bRightTrigger > 80;
                bool lt = xs.Gamepad.bLeftTrigger > 80;

                if (b & XINPUT_GAMEPAD_X)       in.lightDown = true;
                if (padTrig(XINPUT_GAMEPAD_X))  in.lightPressed = true;
                if (b & XINPUT_GAMEPAD_Y)       in.heavyDown = true;
                if (padTrig(XINPUT_GAMEPAD_Y))  in.heavyPressed = true;
                if (padTrig(XINPUT_GAMEPAD_A) || (rt && !prevRT)) in.dashPressed = true;
                if (padTrig(XINPUT_GAMEPAD_B) || padTrig(XINPUT_GAMEPAD_LEFT_SHOULDER) || (lt && !prevLT)) in.parryPressed = true;
                if (padTrig(XINPUT_GAMEPAD_RIGHT_SHOULDER)) in.overdrivePressed = true;
                if (padTrig(XINPUT_GAMEPAD_START)) in.pausePressed = true;

                prevPadBtns = b;
                prevRT = rt;
                prevLT = lt;

                if (pXInputSetState) {
                    XINPUT_VIBRATION vib{};
                    WORD rVal = (WORD)(clampf(game.rumbleStrength, 0.0f, 1.0f) * 52000.0f);
                    vib.wLeftMotorSpeed = rVal;
                    vib.wRightMotorSpeed = (WORD)(rVal * 0.75f);
                    pXInputSetState(0, &vib);
                }
            }
        }

        bool takeShot = keyTrig(VK_F12);

        // Snapshot previous inputs & clear single-frame latches
        std::memcpy(gApp.keysPrev, gApp.keys, sizeof(gApp.keys));
        std::memcpy(gApp.mousePrev, gApp.mouseDown, sizeof(gApp.mouseDown));
        std::memset(gApp.keysLatch, 0, sizeof(gApp.keysLatch));
        std::memset(gApp.mouseLatch, 0, sizeof(gApp.mouseLatch));

        // Update & Render!
        game.update(dt, in);
        game.render(in);

        // Built-in F12 GPU Screenshot Capture!
        if (takeShot) {
            static int shotIdx = 1;
            char name[64];
            std::snprintf(name, sizeof(name), "screenshot_%02d.bmp", shotIdx++);
            saveScreenshotBMP(name, gApp.width, gApp.height);
        }

        SwapBuffers(gApp.hdc);
    }

    // Stop controller vibration on exit
    if (pXInputSetState) {
        XINPUT_VIBRATION zero{};
        pXInputSetState(0, &zero);
    }

    renderer.shutdown();
    audio.shutdown();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(gApp.hglrc);
    ReleaseDC(gApp.hwnd, gApp.hdc);
    DestroyWindow(gApp.hwnd);
    return 0;
}
