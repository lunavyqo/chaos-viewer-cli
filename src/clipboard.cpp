#include "chaos/clipboard.hpp"

#include "chaos/util.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace chaos {

Result<void> copy_text(std::string_view text) {
#ifdef _WIN32
    if (!OpenClipboard(nullptr)) {
        return Result<void>::failure("open system clipboard");
    }
    EmptyClipboard();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    const auto bytes = static_cast<SIZE_T>(static_cast<std::size_t>(needed + 1) * sizeof(wchar_t));
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        CloseClipboard();
        return Result<void>::failure("write clipboard");
    }
    auto* wide = static_cast<wchar_t*>(GlobalLock(memory));
    if (wide == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return Result<void>::failure("write clipboard");
    }
    if (needed > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide, needed);
    }
    wide[needed] = L'\0';
    GlobalUnlock(memory);
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return Result<void>::failure("write clipboard");
    }
    CloseClipboard();
    return Result<void>::success();
#else
    const auto wl = which_cmd("wl-copy");
    const auto xclip = which_cmd("xclip");
    const auto program = wl ? *wl : xclip;
    if (!program) {
        return Result<void>::failure("open system clipboard");
    }
    const std::vector<std::string> args = wl ? std::vector<std::string>{} : std::vector<std::string>{"-selection", "clipboard"};
    const auto ran = run_command(*program, args, nullptr, false);
    (void)ran;
    (void)text;
    return Result<void>::failure("write clipboard");
#endif
}

}  // namespace chaos
