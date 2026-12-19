#include "core.hpp"
#define NOMINMAX
#include <windows.h>
#include <imm.h>
#include <winternl.h>
#undef near

#include <atomic>
#include <bit>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>

static Config cfg;
static HWND fixture;
static std::atomic<bool> busy, stopping, dragging;
static DWORD workerId;
static int held[keyLimit]; // action + 1, only accessed on the hook thread
static bool strong, autoPause, autoSpeed, forcePause, inLevel;
static bool web, disabled, picking, picked;
static std::atomic<int> detectedHz;
static HWND observed;
static int64_t armedUntil, nextGuard, nextScan, blackUntil;
static constexpr UINT runAction = WM_APP + 1, dragStart = WM_APP + 2, dragEnd = WM_APP + 3;
static constexpr int beginPause = Count, beginSpeed = Count + 1, beginBoth = Count + 2;

static bool processIs(HWND w, const char *exe, DWORD parent = 0) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc)
        return false;
    char path[4096]{};
    DWORD len = sizeof path;
    bool ok = QueryFullProcessImageNameA(proc, 0, path, &len);
    if (ok && parent) {
        PROCESS_BASIC_INFORMATION64 info{};
        ok = !NtQueryInformationProcess(proc, ProcessBasicInformation, &info, sizeof info, nullptr) &&
             info.InheritedFromUniqueProcessId == parent;
    }
    CloseHandle(proc);
    auto name = strrchr(path, '\\');
    return ok && name && !strcasecmp(name + 1, exe);
}
static HWND target() {
    HWND w = GetForegroundWindow();
    if (!w || IsIconic(w))
        return nullptr;
    if (fixture)
        return w == fixture ? w : nullptr;
    // Avoid opening the game process on every timer tick. Revalidate HWND reuse.
    static HWND cached;
    static DWORD cachedPid;
    DWORD currentPid = 0;
    if (w == cached && GetWindowThreadProcessId(w, &currentPid) && currentPid == cachedPid)
        return w;
    auto game = [](HWND hwnd) {
        char cls[100]{};
        return GetClassNameA(hwnd, cls, sizeof cls) && !strcmp(cls, "UnityWndClass") &&
               processIs(hwnd, "Arknights.exe");
    };
    if (game(w)) {
        cached = w;
        GetWindowThreadProcessId(w, &cachedPid);
        return w;
    }
    HWND owner = GetAncestor(w, GA_ROOTOWNER);
    DWORD pid = 0;
    if (owner && owner != w && game(owner) && GetWindowThreadProcessId(owner, &pid) &&
        processIs(w, "PlatformProcess.exe", pid))
        return w;
    return nullptr;
}

static bool sendKey(int key, bool down) {
    INPUT i{};
    if (key == 1) {
        i.type = INPUT_MOUSE;
        i.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    } else {
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = key;
        i.ki.wScan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX) & 255;
        if (MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX) > 255)
            i.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
        if (!down)
            i.ki.dwFlags |= KEYEVENTF_KEYUP;
    }
    return SendInput(1, &i, sizeof i) == 1;
}

static bool inside(HWND w, POINT &pt, RECT &rect) {
    if (!GetCursorPos(&pt) || !GetClientRect(w, &rect) || rect.right <= 0 || rect.bottom <= 0)
        return false;
    POINT local = pt;
    HWND under = WindowFromPoint(pt);
    return (under == w || IsChild(w, under)) && ScreenToClient(w, &local) && PtInRect(&rect, local);
}

// Use the midpoint of the virtual-desktop pixel's 16-bit coordinate bin.
// SetCursorPos may request a compositor warp without a focused Wayland surface.
static bool absoluteMove(POINT pt, INPUT &move) {
    auto x = pt.x - GetSystemMetrics(SM_XVIRTUALSCREEN);
    auto y = pt.y - GetSystemMetrics(SM_YVIRTUALSCREEN);
    int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (x < 0 || y < 0 || x >= width || y >= height)
        return false;
    move.type = INPUT_MOUSE;
    move.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    move.mi.dx = (2LL * x + 1) * 32768 / width;
    move.mi.dy = (2LL * y + 1) * 32768 / height;
    return true;
}
static bool movePointer(POINT pt) {
    if (GetModuleHandleA("winex11.drv"))
        return SetCursorPos(pt.x, pt.y);
    INPUT move{};
    return absoluteMove(pt, move) && SendInput(1, &move, sizeof move) == 1;
}

// Wine headers can declare InjectTouchInput even when user32 lacks the export.
static auto touchInjector() {
    auto user = GetModuleHandleA("user32.dll");
    auto inject = std::bit_cast<decltype(&InjectTouchInput)>(GetProcAddress(user, "InjectTouchInput"));
    auto init = std::bit_cast<decltype(&InitializeTouchInjection)>(
        GetProcAddress(user, "InitializeTouchInjection"));
    return inject && init && init(3, TOUCH_FEEDBACK_DEFAULT) ? inject : nullptr;
}

enum class TouchResult { unavailable, complete, interrupted };
#include "wine_touch.hpp"
// An unimplemented Wine reader fails even for a probe without an active pointer.
// A working reader can return ERROR_NO_DATA here.
static bool touchReaderMissing() {
    POINTER_TOUCH_INFO info{};
    UINT32 count = 0;
    SetLastError(0);
    if (!GetPointerTouchInfo(0xafa, &info) && GetLastError() == ERROR_CALL_NOT_IMPLEMENTED)
        return true;
    SetLastError(0);
    return !GetPointerTouchInfoHistory(0xafa, &count, nullptr) &&
           GetLastError() == ERROR_CALL_NOT_IMPLEMENTED;
}
static bool selectSkipped(const char *reason) {
    printf("暂停选中未执行：%s\n", reason);
    fflush(stdout);
    return false;
}
static TouchResult touchSelect(HWND w, POINT left, POINT unit, POINT right) {
    static auto inject = touchInjector();
    if (!inject)
        return TouchResult::unavailable;
    bool started = false;
    for (POINT pt : {left, unit, right}) {
        if (stopping || GetForegroundWindow() != w)
            return TouchResult::interrupted;
        POINTER_TOUCH_INFO touch{};
        touch.pointerInfo.pointerType = PT_TOUCH;
        touch.pointerInfo.ptPixelLocation = pt;
        touch.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE;
        touch.rcContact = {pt.x - 2, pt.y - 2, pt.x + 2, pt.y + 2};
        touch.orientation = 90;
        touch.pressure = 512;
        auto send = [&](POINTER_FLAGS flags) {
            touch.pointerInfo.pointerFlags = flags;
            return inject(1, &touch);
        };
        constexpr auto contact = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
        // Never replay a partially injected sequence with the mouse.
        if (!send(contact | POINTER_FLAG_DOWN))
            return started ? TouchResult::interrupted : TouchResult::unavailable;
        started = true;
        bool updated = send(contact | POINTER_FLAG_UPDATE);
        if (!send(POINTER_FLAG_UP) || !updated)
            return TouchResult::interrupted;
    }
    return TouchResult::complete;
}

// Preflight all positions before unpausing.
static bool pauseBurst(HWND w, const Plan &p, POINT &original, POINT &dest, bool &moved) {
    bool view = p.steps[0].key == burstView;
    auto skip = [&](const char *reason) {
        if (p.touchOnly)
            selectSkipped(reason);
        return false;
    };
    if (p.touchOnly && !fixture && touchReaderMissing())
        return selectSkipped("Wine 未实现触点读取接口，请在「其他设置 → 启动与退出」安装触控补丁或改用触控兼容运行器");
    RECT r{};
    if (!inside(w, original, r))
        return skip("鼠标不在游戏客户区或窗口被遮挡");
    if (GetAsyncKeyState(1) & 0x8000)
        return skip("鼠标左键仍按下");
    POINT left{pixel(940000, r.right), pixel(70000, r.bottom)};
    POINT right{pixel(965000, r.right), left.y};
    if (!ClientToScreen(w, &left) || !ClientToScreen(w, &right))
        return skip("无法转换暂停按钮坐标");
    for (POINT pt : {left, original, right}) {
        HWND under = WindowFromPoint(pt);
        if (under != w && !IsChild(w, under))
            return skip("触点位置被其他窗口遮挡");
    }
    if (stopping || GetForegroundWindow() != w)
        return skip("助手正在停止或游戏失焦");
    if (p.touchOnly) {
        auto result = touchSelect(w, left, original, right);
        if (result == TouchResult::unavailable)
            result = wineTouch::select(w, left, original, right);
        if (result != TouchResult::complete) {
            puts(result == TouchResult::unavailable ? "当前运行器或屏幕坐标不支持触控，已跳过暂停选中"
                                                    : "暂停选中触控中断，请检查游戏暂停状态");
            fflush(stdout);
            return false;
        }
        dest = right;
        moved = true;
        printf("暂停选中已提交三次触摸，目标屏幕坐标 (%d, %d)\n", int(original.x), int(original.y));
        fflush(stdout);
        return true;
    }
    // XWayland may report the preceding warp between a move and a button event.
    // Attach absolute coordinates to both button edges.
    const POINT points[] = {left, original, right, original};
    INPUT batch[8]{};
    UINT n = view ? 8 : 6;
    for (UINT i = 0; i < n; i += 2) {
        if (!absoluteMove(points[i / 2], batch[i]))
            return false;
        batch[i + 1] = batch[i];
        batch[i].mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
        batch[i + 1].mi.dwFlags |= MOUSEEVENTF_LEFTUP;
    }
    if (stopping || GetForegroundWindow() != w)
        return false;
    UINT sent = SendInput(n, batch, sizeof(INPUT));
    if (sent % 2)
        sendKey(1, false);
    if (sent) {
        dest = points[(sent - 1) / 2];
        moved = dest.x != original.x || dest.y != original.y;
    }
    return sent == n;
}

static void execute(HWND w, const Plan &p) {
    for (int i = 0; i < p.size; ++i) {
        if (p.steps[i].key == 0) {
            puts("游戏内按键未绑定，请在「游戏原键」中检查");
            fflush(stdout);
            return;
        }
    }
    bool pressed[256]{}, moved = false;
    POINT original{}, dest{};
    auto restorePointer = [&] {
        POINT pt{};
        if (moved && GetForegroundWindow() == w && GetCursorPos(&pt) && pt.x == dest.x && pt.y == dest.y) {
            if (p.steps[0].key == burst) {
                INPUT move{};
                if (absoluteMove(original, move))
                    SendInput(1, &move, sizeof move);
            } else
                movePointer(original);
        }
        moved = false;
    };
    RECT r{};
    int64_t start = 0;
    for (int i = 0; i < p.size; ++i) {
        auto s = p.steps[i];
        if (i && s.us != p.steps[i - 1].us)
            waitUntil(start + 1000LL * s.us);
        if (stopping || GetForegroundWindow() != w) {
            if (p.touchOnly && !i)
                selectSkipped("执行前游戏失焦或助手停止");
            break;
        }
        if (s.key == restore) {
            // X11 KeymapNotify can release a synthesized key on cursor warp.
            // With a skill/retreat key held, let cleanup restore it after key-up.
            if (p.steps[0].key != burst || p.touchOnly || !GetModuleHandleA("winex11.drv"))
                restorePointer();
        } else if (s.key == burst || s.key == burstView) {
            if (!pauseBurst(w, p, original, dest, moved))
                break;
        } else if (s.key == moveTo) {
            if (!inside(w, original, r))
                break;
            dest = {pixel(p.pos.x, r.right), pixel(p.pos.y, r.bottom)};
            if (!ClientToScreen(w, &dest) || !movePointer(dest))
                break;
            moved = true;
        } else {
            if (s.down && s.key == 1) {
                POINT pt{};
                if (!inside(w, pt, r) || (GetAsyncKeyState(1) & 0x8000) ||
                    (moved && (pt.x != dest.x || pt.y != dest.y)))
                    break;
            }
            if (!sendKey(s.key, s.down))
                break;
            pressed[s.key] = s.down;
        }
        if (!i)
            start = nowNs();
    }
    for (int k = 1; k < 256; ++k)
        if (pressed[k])
            sendKey(k, false);
    restorePointer();
}

static DWORD WINAPI worker(void *ready) {
    MSG m{};
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
    SetEvent((HANDLE)ready);
    bool down = false;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        HWND w = (HWND)m.lParam;
        int a = m.wParam;
        if (m.message == dragEnd) {
            if (down)
                sendKey(1, false);
            down = false;
            dragging = false;
        } else if (m.message == dragStart) {
            POINT pt{};
            RECT r{};
            down = !stopping && GetForegroundWindow() == w && inside(w, pt, r) &&
                   !(GetAsyncKeyState(1) & 0x8000) && sendKey(1, true);
        } else if (m.message == runAction) {
            Plan p = plan(cfg, a, detectedHz);
            if (a == beginPause || a == beginBoth)
                p.tap(cfg.out[Pause]);
            if (a == beginSpeed || a == beginBoth)
                p.tap(cfg.out[Speed]);
            execute(w, p);
            busy = false;
        } else
            DispatchMessageW(&m);
    }
    if (down)
        sendKey(1, false);
    return 0;
}

static void schedule(HWND w, int a) {
    if (busy || dragging) {
        if (a == PauseSelect)
            selectSkipped(dragging ? "正在拖动" : "上一动作尚未结束");
        return;
    }
    busy = true;
    if (!PostThreadMessageW(workerId, runAction, a, (LPARAM)w)) {
        busy = false;
        if (a == PauseSelect)
            selectSkipped("输入线程未接收动作");
    }
}
static void status() {
    printf("%s · %s · %s · %d FPS%s · 暂停%s / 二倍速%s\n",
           observed ? (web ? "内嵌网页" : "已连接") : "等待 Arknights.exe",
           disabled ? "热键已停用" : "热键已启用", strong ? "卫戍协议" : "常规作战",
           cfg.rate < 0 ? (detectedHz ? detectedHz.load() : 60) : fps[cfg.rate],
           cfg.rate < 0 && !detectedHz ? "（回退）" : "", autoPause ? "开" : "关", autoSpeed ? "开" : "关");
    fflush(stdout);
}
static void focusChanged(HWND w) {
    observed = w;
    web = w && !fixture && processIs(w, "PlatformProcess.exe");
    inLevel = forcePause = false;
    nextScan = nextGuard = blackUntil = armedUntil = 0;
    std::fill_n(held, keyLimit, 0);
    if (dragging)
        PostThreadMessageW(workerId, dragEnd, 0, 0);
    status();
}
static void volume(int a) {
    printf("@volume %d\n", a == VolumeUp ? 1 : a == VolumeDown ? -1 : 0);
    fflush(stdout);
}
static void toggleKeys() {
    disabled = !disabled;
    forcePause = false;
    if (dragging)
        PostThreadMessageW(workerId, dragEnd, 0, 0);
}
static HHOOK mouseHook;
static LRESULT CALLBACK mouse(int, WPARAM, LPARAM);
static bool syncMouseHook() {
    if (cfg.interceptMouse || picking || picked) {
        if (!mouseHook)
            mouseHook = SetWindowsHookExW(WH_MOUSE_LL, mouse, GetModuleHandleW(nullptr), 0);
        return mouseHook != nullptr;
    }
    if (mouseHook && UnhookWindowsHookEx(mouseHook))
        mouseHook = nullptr;
    return !mouseHook;
}
static void handleControl(int fd) {
    char op;
    while (read(fd, &op, 1) == 1) {
        if (op == 'P' || op == 'E') {
            picking = op == 'P';
            if (!syncMouseHook()) {
                picking = false;
                puts("无法切换鼠标钩子，坐标拾取已取消");
                fflush(stdout);
            }
            continue;
        }
        if (op == 'T')
            toggleKeys();
        else if (op == 'C' || op == 'S')
            strong = op == 'S';
        status();
    }
}
static bool dispatch(int key, bool down) {
    if (key <= 0 || key >= keyLimit)
        return false;
    if (held[key]) {
        if (down) {
            int a = held[key] - 1;
            if (!disabled && (a == VolumeUp || a == VolumeDown) && observed && target() == observed)
                volume(a);
            return true;
        }
        int a = held[key] - 1;
        held[key] = 0;
        if (a == LButtonClick || a == StrongHoldProtocolLButtonClick)
            PostThreadMessageW(workerId, dragEnd, 0, 0);
        if (a == AutoBeginPauseHold)
            forcePause = false;
        if (!disabled && a == ReleasePause && observed && target() == observed && (!cfg.guard || inLevel))
            schedule(observed, a);
        return true;
    }
    if (!down)
        return false;
    auto blocked = [&](const char *reason) {
        if (key == cfg.keys[PauseSelect] && observed && GetForegroundWindow() == observed)
            selectSkipped(reason);
        return false;
    };
    if (picking)
        return blocked("正在拾取坐标");
    for (int mod : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
        if (GetAsyncKeyState(mod) & 0x8000)
            return blocked("组合键未松开");
    for (int a = 0; a < Count; ++a) {
        if (cfg.keys[a] != key || !cfg.active(a, strong))
            continue;
        HWND w = target();
        if (!w)
            return false;
        if (observed != w)
            focusChanged(w);
        if ((web && !allowedInWeb(a)) || (disabled && a != ToggleKeys)) {
            if (a == PauseSelect)
                selectSkipped(web ? "正在操作内嵌网页" : "热键已停用");
            return false;
        }
        bool guarded = a < AutoBeginPauseSwitch || (a >= Custom && cfg.group(a) == Combat);
        if (cfg.guard && guarded && !inLevel) {
            if (a == PauseSelect)
                selectSkipped("关卡识别未通过");
            return false;
        }
        if (key < wheel)
            held[key] = a + 1;
        if (a == ToggleKeys) {
            toggleKeys();
        } else if (a >= VolumeUp && a <= VolumeMute) {
            volume(a);
            return true;
        } else if (a == SwitchMode) {
            strong = !strong;
            printf("@mode %d\n", strong);
        } else if (a == AutoBeginPauseSwitch)
            autoPause = !autoPause;
        else if (a == AutoBeginSpeedSwitch)
            autoSpeed = !autoSpeed;
        else if (a == AutoBeginPauseHold)
            forcePause = key < wheel;
        else if (a == ReleasePause && key < wheel)
            return true;
        else if ((a == LButtonClick || a == StrongHoldProtocolLButtonClick) && key < wheel) {
            if (!busy && !dragging) {
                dragging = true;
                if (!PostThreadMessageW(workerId, dragStart, 0, (LPARAM)w))
                    dragging = false;
            }
            return true;
        } else {
            schedule(w, a);
            return true;
        }
        status();
        return true;
    }
    return false;
}
// Background raw input never blocks the game's cursor while we process hotkeys.
static void rawMouse(LPARAM data) {
    RAWINPUT input{};
    UINT size = sizeof input;
    if (mouseHook || GetRawInputData((HRAWINPUT)data, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER))
                         != sizeof input || input.header.dwType != RIM_TYPEMOUSE)
        return;
    const auto &m = input.data.mouse;
    auto flags = m.usButtonFlags;
    if (!flags)
        return;
    for (int i = 0; i < 4; ++i) {
        int key = i ? i + 3 : 2;
        if (flags & (RI_MOUSE_RIGHT_BUTTON_DOWN << (2 * i)))
            dispatch(key, true);
        if (flags & (RI_MOUSE_RIGHT_BUTTON_UP << (2 * i)))
            dispatch(key, false);
    }
    if (flags & (RI_MOUSE_WHEEL | RI_MOUSE_HORIZONTAL_WHEEL))
        dispatch(wheel + 2 * !!(flags & RI_MOUSE_HORIZONTAL_WHEEL) + (short(m.usButtonData) < 0), true);
}
static LRESULT CALLBACK keyboard(int code, WPARAM msg, LPARAM data) {
    auto k = (KBDLLHOOKSTRUCT *)data;
    if (code == HC_ACTION && (!(k->flags & LLKHF_INJECTED) || (fixture && k->dwExtraInfo == 0xafa)) &&
        dispatch(k->vkCode, !(k->flags & LLKHF_UP)))
        return 1;
    return CallNextHookEx(nullptr, code, msg, data);
}
static LRESULT CALLBACK mouse(int code, WPARAM msg, LPARAM data) {
    auto m = (MSLLHOOKSTRUCT *)data;
    if (code == HC_ACTION && !(m->flags & LLMHF_INJECTED)) {
        if (msg == WM_LBUTTONUP && picked) {
            picked = false;
            return 1;
        }
        if (msg == WM_LBUTTONDOWN && picking) {
            HWND w = GetAncestor(WindowFromPoint(m->pt), GA_ROOT);
            POINT pt = m->pt;
            RECT r{};
            char cls[100]{};
            if (w && GetClassNameA(w, cls, sizeof cls) && !strcmp(cls, "UnityWndClass") &&
                processIs(w, "Arknights.exe") && GetClientRect(w, &r) && ScreenToClient(w, &pt) &&
                PtInRect(&r, pt)) {
                printf("@pick %d %d\n", int(1000000LL * pt.x / r.right), int(1000000LL * pt.y / r.bottom));
                fflush(stdout);
                picked = true;
                return 1;
            }
        }
        int k = 0;
        switch (msg) {
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            k = 2;
            break;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            k = 4;
            break;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            k = HIWORD(m->mouseData) == 1 ? 5 : 6;
            break;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            k = wheel + 2 * (msg == WM_MOUSEHWHEEL) + ((short)HIWORD(m->mouseData) < 0);
            break;
        }
        if (k && dispatch(k, msg != WM_RBUTTONUP && msg != WM_MBUTTONUP && msg != WM_XBUTTONUP))
            return 1;
    }
    return CallNextHookEx(nullptr, code, msg, data);
}

struct Screen {
    HDC dc, mem;
    int w, h;
    bool has(double l, double r, double top, double bottom, int tol, std::initializer_list<int> colors) {
        int x = int(l * w), y = int(top * h), dx = int(r * w) - x + 1, dy = int(bottom * h) - y + 1;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), dx, -dy, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void *bits = nullptr;
        HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!image)
            return false;
        auto old = SelectObject(mem, image);
        bool found = false;
        if (BitBlt(mem, 0, 0, dx, dy, dc, x, y, SRCCOPY)) {
            GdiFlush();
            for (int i = 0; i < dx * dy && !found; ++i) {
                auto rgb = ((unsigned *)bits)[i];
                for (int c : colors) {
                    auto near = [&](int shift) {
                        return abs(int((rgb >> shift) & 255) - ((c >> shift) & 255)) <= tol;
                    };
                    if (near(0) && near(8) && near(16)) {
                        found = true;
                        break;
                    }
                }
            }
        }
        SelectObject(mem, old);
        DeleteObject(image);
        return found;
    }
    bool battle() {
        int hits = has(.930, .942, .7833, .8465, w < 1600 || h < 900 ? 20 : 2, {0xffffff, 0x9b9b9b});
        hits += has(.0531, .0535, .0299, .075, 5,
                    {0x868686, 0x8c8c8c, 0xb72518, 0xbf2719, 0xd0cf67, 0xd9d86b, 0x555555, 0x515151,
                     0x74180f, 0x6f160f, 0x848341, 0x7e7e3f});
        hits += has(.9297, .9453, .059, .059, 2, {0xffffff, 0xf5f5f5});
        return hits >= 2;
    }
    bool black() {
        for (double y : {.05, .25, .5, .75, .95})
            for (double x : {.05, .25, .5, .75, .95}) {
                if ((y == .25 || y == .75) && x != .25 && x != .75)
                    continue;
                if (y == .5 && (x == .25 || x == .75))
                    continue;
                if (!has(x, x, y, y, 10, {0}))
                    return false;
            }
        return true;
    }
    bool loading() {
        return !has(.835156, .976953, .953472, .953472, 50, {0xa60000, 0x0070a3}) &&
               has(.835156, .976953, .953472, .953472, 0, {0xffffff}) &&
               has(.469531, .526562, .953472, .953472, 0, {0xffffff}) &&
               has(.413671, .582421, .520833, .520833, 0, {0xffffff});
    }
};
static int detectRate(HWND w) {
    static const char *roots[] = {"Software\\HyperGryph\\Arknights", "Software\\Gryphline\\Arknights_TC",
                                  "Software\\Yostar\\Arknights_JP", "Software\\Yostar\\Arknights_KR",
                                  "Software\\Yostar\\Arknights_EN"};
    HKEY key{};
    if (RegOpenKeyExA(HKEY_CURRENT_USER, roots[cfg.server], 0, KEY_QUERY_VALUE, &key))
        return 0;
    int hz = 0;
    for (DWORD i = 0;; ++i) {
        char name[512]{};
        DWORD size = sizeof name;
        auto result = RegEnumValueA(key, i, name, &size, nullptr, nullptr, nullptr, nullptr);
        if (result == ERROR_MORE_DATA)
            continue;
        if (result)
            break;
        if (strncmp(name, "common_setting_", 15))
            continue;
        char json[65536]{};
        DWORD bytes = sizeof json - 1;
        if (RegQueryValueExA(key, name, nullptr, nullptr, (BYTE *)json, &bytes))
            continue;
        int strategy = -1, vsync = 0;
        if (auto field = strstr(json, "\"fpsStrategy\""))
            sscanf(field, "\"fpsStrategy\" : %d", &strategy);
        if (auto field = strstr(json, "\"enableVSync\""))
            if (sscanf(field, "\"enableVSync\" : %d", &vsync) != 1)
                continue;
        if (vsync == 1) {
            MONITORINFOEXA info{};
            info.cbSize = sizeof info;
            DEVMODEA mode{};
            mode.dmSize = sizeof mode;
            if (GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &info) &&
                EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
                mode.dmDisplayFrequency > 1)
                hz = mode.dmDisplayFrequency;
        } else if (vsync == 0 && strategy >= 0 && strategy <= 2)
            hz = 30 << strategy;
        if (hz)
            break;
    }
    RegCloseKey(key);
    return hz;
}
static void monitor() {
    static int64_t nextRate = 0;
    if (mouseHook && !cfg.interceptMouse && !picking && !picked)
        syncMouseHook();
    HWND w = target();
    if (w != observed) {
        nextRate = 0;
        focusChanged(w);
    }
    int64_t now = nowNs() / 1000000;
    if (cfg.rate < 0 && w && !fixture && !web && !busy && now >= nextRate) {
        nextRate = now + 10000;
        int hz = detectRate(w);
        if (detectedHz.exchange(hz) != hz)
            status();
    }
    bool guard = cfg.guard && now >= nextGuard;
    bool scan = forcePause || ((autoPause || autoSpeed) && now >= nextScan);
    if (!w || web || picking || disabled || (!guard && !scan) || busy)
        return;
    RECT r{};
    if (!GetClientRect(w, &r) || r.right <= 0 || r.bottom <= 0)
        return;
    HDC dc = GetDC(w);
    if (!dc)
        return;
    Screen s{dc, CreateCompatibleDC(dc), int(r.right), int(r.bottom)};
    if (guard) {
        inLevel = s.battle();
        nextGuard = now + 333;
    }
    if (scan) {
        nextScan = now + 30;
        if (forcePause || now < armedUntil) {
            if ((forcePause || now >= armedUntil - 8000) &&
                s.has(.845, .8807, .0713, .087, 10, {0xffffff})) {
                bool pause = forcePause || autoPause;
                schedule(w, pause ? (autoSpeed ? beginBoth : beginPause) : beginSpeed);
                forcePause = false;
                armedUntil = blackUntil = 0;
            }
        } else if (now < blackUntil) {
            if (s.loading())
                armedUntil = now + 10000;
        } else if (s.black())
            blackUntil = now + 8000;
        else
            nextScan = now + 350;
    }
    DeleteDC(s.mem);
    ReleaseDC(w, dc);
}

// Integration fixture accepts marked inputs only in this process's own test window.
static int phase, received, pointers, readable;
static int64_t touchStart, touchDuration;
static int64_t first, delta;
static POINT origin;
static int64_t burstStart, longest;
static constexpr int expected[] = {27, 32, -27, -32,  1, -1, 'E', -'E', 1,   -1,   1, -1, 1, -1,
                                   1,  -1, 1,   -1,   1, -1, 1,   -1,   'E', -'E', 1, -1, 1, -1,
                                   1,  -1, 'Q', -'Q', 1, -1, 1,   -1,   1,   -1,   1, -1};
static constexpr int total = std::size(expected);
static constexpr int phaseStart[] = {0, 4, 8, 10, 16, 24, 32, total};
static bool bad;
static void testTick() {
    if (target() != fixture || busy)
        return;
    static bool positioned;
    if (!positioned) {
        INPUT move{};
        move.type = INPUT_MOUSE;
        move.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;
        move.mi.dx = move.mi.dy = 24000;
        SendInput(1, &move, sizeof move);
        positioned = true;
        return;
    }
    if (!phase) {
        POINT pt{};
        RECT r{};
        printf("inside=%d ", inside(fixture, pt, r));
        printf("pointer %d,%d\n", int(pt.x), int(pt.y));
    }
    if (received != phaseStart[phase])
        return;
    if (phase >= 3) {
        POINT pt{};
        if (!GetCursorPos(&pt) || pt.x != origin.x || pt.y != origin.y) {
            printf(" origin=%d,%d restored=%d,%d", int(origin.x), int(origin.y), int(pt.x), int(pt.y));
            bad = true;
        }
    }
    if (received < total) {
        if (phase >= 2)
            GetCursorPos(&origin);
        constexpr char triggers[] = "REJW56U";
        INPUT keys[2]{};
        for (int i = 0; i < 2; ++i) {
            if (phase == 4 || phase == 5) {
                keys[i].type = INPUT_MOUSE;
                keys[i].mi.dwFlags = i ? MOUSEEVENTF_XUP : MOUSEEVENTF_XDOWN;
                keys[i].mi.mouseData = phase == 4 ? XBUTTON2 : XBUTTON1;
                continue;
            }
            keys[i].type = INPUT_KEYBOARD;
            keys[i].ki.wVk = triggers[phase];
            keys[i].ki.dwExtraInfo = 0xafa;
            keys[i].ki.dwFlags = i ? KEYEVENTF_KEYUP : 0;
        }
        ++phase;
        SendInput(2, keys, sizeof(INPUT));
    } else {
        PostQuitMessage(0);
    }
}
static void checkMessage(const MSG &m) {
    if (!phase || m.hwnd != fixture)
        return;
    if (phase == 4) {
        // Wine builds promote touch to mouse differently. Validate the touch stream itself.
        if (m.message == WM_LBUTTONDOWN || m.message == WM_LBUTTONUP)
            return;
        if (m.message >= WM_POINTERUPDATE && m.message <= WM_POINTERUP) {
            constexpr UINT sequence[] = {WM_POINTERDOWN, WM_POINTERUPDATE, WM_POINTERUP};
            if (!pointers)
                touchStart = nowNs();
            RECT rect{};
            GetClientRect(fixture, &rect);
            POINT want = origin;
            if (pointers / 3 != 1) {
                want = {pixel(pointers < 3 ? 940000 : 965000, rect.right), pixel(70000, rect.bottom)};
                ClientToScreen(fixture, &want);
            }
            if (pointers >= 9 || m.message != sequence[pointers % 3] ||
                short(LOWORD(m.lParam)) != want.x || short(HIWORD(m.lParam)) != want.y)
                bad = true;
            UINT32 id = LOWORD(m.wParam), count = 0;
            POINTER_TOUCH_INFO current{}, history{};
            constexpr UINT flags[] = {POINTER_FLAG_DOWN, POINTER_FLAG_UPDATE, POINTER_FLAG_UP};
            auto valid = [&](const POINTER_INFO &info) {
                return info.pointerType == PT_TOUCH && info.pointerId == id &&
                       info.hwndTarget == fixture && info.ptPixelLocation.x == want.x &&
                       info.ptPixelLocation.y == want.y && (info.pointerFlags & flags[pointers % 3]);
            };
            if (GetPointerTouchInfo(id, &current) && valid(current.pointerInfo) &&
                GetPointerTouchInfoHistory(id, &count, nullptr) && count == 1 &&
                GetPointerTouchInfoHistory(id, &count, &history) && count == 1 && valid(history.pointerInfo))
                ++readable;
            if (m.message != WM_POINTERUPDATE)
                ++received;
            if (++pointers == 9)
                touchDuration = nowNs() - touchStart;
            return;
        }
    }
    int key = 0;
    if (m.message == WM_KEYDOWN)
        key = m.wParam;
    if (m.message == WM_KEYUP)
        key = -int(m.wParam);
    if (abs(key) == VK_PROCESSKEY)
        key = (key < 0 ? -1 : 1) * int(ImmGetVirtualKey(m.hwnd));
    if (m.message == WM_LBUTTONDOWN)
        key = 1;
    if (m.message == WM_LBUTTONUP)
        key = -1;
    if (!key)
        return;
    printf(" %d", key);
    if (received >= total || expected[received] != key)
        bad = true;
    if (phase >= 4 && abs(key) == 1) {
        int index = received - phaseStart[phase - 1];
        if (!index)
            burstStart = nowNs();
        if (index == 5)
            longest = std::max(longest, nowNs() - burstStart);
        RECT r{};
        GetClientRect(fixture, &r);
        POINT want = origin;
        ScreenToClient(fixture, &want);
        if (index / 2 == 0 || index / 2 == 2)
            want = {pixel(index / 2 == 0 ? 940000 : 965000, r.right), pixel(70000, r.bottom)};
        if (LOWORD(m.lParam) != want.x || HIWORD(m.lParam) != want.y) {
            printf(" expected=%d,%d got=%d,%d", int(want.x), int(want.y), LOWORD(m.lParam),
                   HIWORD(m.lParam));
            bad = true;
        }
    }
    if (received == 8) {
        RECT r{};
        GetClientRect(fixture, &r);
        printf(" target=%d,%d actual=%d,%d", pixel(959765, r.right), pixel(50000, r.bottom),
               LOWORD(m.lParam), HIWORD(m.lParam));
        if (LOWORD(m.lParam) != pixel(959765, r.right) || HIWORD(m.lParam) != pixel(50000, r.bottom))
            bad = true;
    }
    if (!received)
        first = nowNs();
    if (received == 1)
        delta = nowNs() - first;
    ++received;
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    bool pollTest = strcmp(argv[1], "--self-test-peek") == 0;
    bool test = pollTest || strcmp(argv[1], "--self-test") == 0;
    if (!test) {
        FILE *f = fopen(argv[1], "rb");
        if (!f)
            return 2;
        bool ok = fread(&cfg, sizeof cfg, 1, f) == 1 && cfg.valid();
        fclose(f);
        if (!ok)
            return 2;
    }
    HANDLE lock = CreateMutexA(nullptr, FALSE, "Local\\AFA-Linux-Input");
    if (!lock || GetLastError() == ERROR_ALREADY_EXISTS)
        return 3;
    SetProcessDPIAware();
    if (test) {
        cfg.keys[Skip] = 'J';
        cfg.keys[SwitchView] = 'U';
        WNDCLASSA wc{};
        wc.lpfnWndProc = DefWindowProcA;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = "AfaTest";
        RegisterClassA(&wc);
        fixture = CreateWindowA("AfaTest", "AFA self-test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 900,
                                700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!fixture)
            return 4;
        ImmAssociateContextEx(fixture, nullptr, 0);
        SetForegroundWindow(fixture);
        ShowWindow(fixture, SW_MAXIMIZE);
    }
    strong = cfg.strong;
    autoPause = cfg.autoPause;
    autoSpeed = cfg.autoSpeed;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = CreateThread(nullptr, 0, worker, ready, 0, &workerId);
    if (!thread || WaitForSingleObject(ready, 3000) != WAIT_OBJECT_0)
        return 5;
    CloseHandle(ready);
    auto kb = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, GetModuleHandleW(nullptr), 0);
    HWND sink = nullptr;
    if (!cfg.interceptMouse) {
        sink = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        RAWINPUTDEVICE device{1, 2, RIDEV_INPUTSINK, sink};
        if (!sink || !RegisterRawInputDevices(&device, 1, sizeof device)) {
            puts("Raw Input 不可用，改用鼠标钩子");
            cfg.interceptMouse = 1;
        }
    }
    if (!kb || !syncMouseHook() || !SetTimer(nullptr, 1, 30, nullptr))
        return 6;
    printf("鼠标输入：%s · 暂停选中：%s\n", mouseHook ? "低级钩子" : "Raw Input",
           touchReaderMissing() ? "不可用，Wine 未实现触点读取接口" :
           wineTouch::available() ? "Wine 触控" : "仅尝试系统触控接口");
    status();
    auto start = nowNs();
    auto parent = getenv("AFA_PARENT");
    int pid = parent ? atoi(parent) : 0;
    int commands = test ? -1 : open(argv[1], O_RDONLY | O_CLOEXEC);
    if (!test && (commands < 0 || lseek(commands, sizeof cfg, SEEK_SET) < 0))
        return 2;
    MSG m{};
    auto nextMessage = [&] {
        if (!pollTest)
            return GetMessageW(&m, nullptr, 0, 0) > 0;
        while (!PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
            if (!WaitMessage())
                return false;
        return m.message != WM_QUIT;
    };
    while (nextMessage()) {
        if (m.message == WM_INPUT && m.hwnd == sink)
            rawMouse(m.lParam);
        if (test)
            checkMessage(m);
        if (!m.hwnd && m.message == WM_TIMER) {
            if (!test && (access(argv[1], F_OK) != 0 || (pid > 0 && kill(pid, 0) < 0 && errno == ESRCH)))
                break;
            if (!test)
                handleControl(commands);
            monitor();
            if (test && nowNs() - start > 4000000000LL)
                break;
            if (test && nowNs() - start > 350000000LL)
                testTick();
        } else
            DispatchMessageW(&m);
    }
    stopping = true;
    if (commands >= 0)
        close(commands);
    UnhookWindowsHookEx(kb);
    if (mouseHook)
        UnhookWindowsHookEx(mouseHook);
    if (sink)
        DestroyWindow(sink);
    PostThreadMessageW(workerId, WM_QUIT, 0, 0);
    WaitForSingleObject(thread, 2000);
    CloseHandle(thread);
    CloseHandle(lock);
    if (test) {
        printf("\nTouch: %d/9 events in %.3f ms, readable=%d/9", pointers, touchDuration / 1e6, readable);
        printf("\n%s fixture: %d/%d events, Esc -> Space %.3f ms, max burst %.3f ms, mismatch=%d\n",
               GetModuleHandleA("winewayland.drv") ? "Wayland" : "X11", received, total, delta / 1e6,
               longest / 1e6, bad);
        return bad || pointers != 9 || readable != 9 || received != total || delta < 20000000 || delta > 45000000;
    }
    return 0;
}
