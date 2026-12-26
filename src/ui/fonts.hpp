#pragma once
#include "studio.hpp"
#include <imgui.h>

namespace trbot::ui {
inline void loadFonts(ImGuiIO& io) {
    wchar_t windows[MAX_PATH];
    const auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (length && length < MAX_PATH) {
        const auto dir = fs::path(windows) / "Fonts";
        auto add = [&](const wchar_t* name) -> ImFont* {
            auto path = dir / name;
            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
            return io.Fonts->AddFontFromFileTTF(utf8(path).c_str(), 16);
        };
        io.FontDefault = add(L"segoeui.ttf");
        if (io.FontDefault) add(L"seguisb.ttf");
    }
    if (!io.FontDefault) io.FontDefault = io.Fonts->AddFontDefaultVector();
}
}
