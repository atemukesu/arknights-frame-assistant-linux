#pragma once

// Mirror the x86-64 Wine driver request for touch hardware (server/queue.c,
// include/wine/server_protocol.h). Request numbers vary between builds.
namespace wineTouch {
struct Request {
    uint32_t opcode, requestBytes, replyBytes, window;
    uint32_t type, message;
    uint64_t wparam, lparam;
    uint8_t reserved[16];
    uint32_t flags;
    // The fixed server request union, data count and optional buffers.
    uint8_t unused[196];
};
static_assert(offsetof(Request, flags) == 56 && sizeof(Request) == 256);

inline uint32_t opcode() {
    auto base = reinterpret_cast<const BYTE *>(GetModuleHandleA("win32u.dll"));
    if (!base)
        return 0;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    const auto &pe = nt->OptionalHeader;
    if (nt->FileHeader.TimeDateStamp == 0x6b0aafbc && pe.CheckSum == 0x3e0a7 && pe.SizeOfImage == 0x4f000)
        return 123; // Arch Wine 11.23
    if (nt->FileHeader.TimeDateStamp == 0x6abc312c && pe.CheckSum == 0x668f3 && pe.SizeOfImage == 0x3a000)
        return 122; // DW-Proton 11.0-14
    return 0;
}

using ServerCall = unsigned int (WINAPI *)(Request *);
inline auto serverCall() {
    return std::bit_cast<ServerCall>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_server_call"));
}

inline bool available() {
    return opcode() && serverCall();
}

inline TouchResult select(HWND w, std::span<const POINT> points) {
    auto call = serverCall();
    auto code = opcode();
    if (!code || !call)
        return TouchResult::unavailable;
    int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    // Wine maps the normalized positions from (0,0), without adding a virtual origin.
    if (width <= 0 || height <= 0 || width > 32767 || height > 32767)
        return TouchResult::unavailable;
    Request batch[12]{};
    if (points.size() != 3 && points.size() != 4)
        return TouchResult::unavailable;
    int n = 0;
    for (POINT pt : points) {
        if (pt.x < 0 || pt.y < 0 || pt.x >= width || pt.y >= height)
            return TouchResult::unavailable;
        auto x = (2LL * pt.x + 1) * 65535 / (2 * width);
        auto y = (2LL * pt.y + 1) * 65535 / (2 * height);
        for (auto msg : {WM_POINTERDOWN, WM_POINTERUPDATE, WM_POINTERUP}) {
            auto &r = batch[n++];
            r.opcode = code;
            r.window = HandleToUlong(w);
            r.type = INPUT_HARDWARE;
            r.message = msg;
            unsigned flags = msg == WM_POINTERUP ? 0 : POINTER_MESSAGE_FLAG_INRANGE |
                POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON;
            if (msg == WM_POINTERDOWN)
                flags |= POINTER_MESSAGE_FLAG_NEW;
            r.wparam = MAKEWPARAM(0xafa, flags);
            r.lparam = MAKELONG(x, y);
        }
    }
    if (stopping || GetForegroundWindow() != w)
        return TouchResult::unavailable;
    for (int i = 0; i < n; ++i) {
        if (call(&batch[i])) {
            if (i % 3 == 1)
                call(&batch[i + 1]); // release an accepted down if update failed
            return i ? TouchResult::interrupted : TouchResult::unavailable;
        }
    }
    return TouchResult::complete;
}
} // namespace wineTouch
