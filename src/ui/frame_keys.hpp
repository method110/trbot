#pragma once

#include <array>
#include <algorithm>
#include <string>

namespace trbot::ui {
    struct FrameKeys {
        enum Action { Toggle, Forward, Backward, Menu, Count };
        std::array<int, Count> codes{'V', 'C', 'B', VK_RMENU};
        static constexpr const char* labels[Count] = {"Frame Advance", "Step forward", "Step back", "Toggle menu"};

        static std::string name(int key) {
            if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, char(key));
            if (key >= VK_F1 && key <= VK_F24) return "F" + std::to_string(key - VK_F1 + 1);
            if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return "Num " + std::to_string(key - VK_NUMPAD0);
            switch (key) {
                case 0: return "Unbound";
                case VK_RMENU: return "Right Alt";
                case VK_SPACE: return "Space";
                case VK_TAB: return "Tab";
                case VK_RETURN: return "Enter";
                case VK_LEFT: return "Left";
                case VK_RIGHT: return "Right";
                case VK_UP: return "Up";
                case VK_DOWN: return "Down";
                case VK_HOME: return "Home";
                case VK_END: return "End";
                case VK_INSERT: return "Insert";
                case VK_PRIOR: return "Page Up";
                case VK_NEXT: return "Page Down";
                case VK_OEM_COMMA: return ",";
                case VK_OEM_PERIOD: return ".";
                case VK_OEM_4: return "[";
                case VK_OEM_6: return "]";
                case VK_OEM_MINUS: return "-";
                case VK_OEM_PLUS: return "=";
                default: return {};
            }
        }
        int find(int key) const {
            if (key) for (int i = 0; i < Count; ++i) if (codes[i] == key) return i;
            return -1;
        }
        static bool allowed(int key, int action) {
            if (action == Menu && !key) return false;
            if (key == VK_RMENU) return action == Menu;
            return key != VK_F9 && key != VK_F10 && !name(key).empty();
        }
        bool valid() const {
            for (int i = 0; i < Count; ++i)
                if (!allowed(codes[i], i) || (codes[i] && find(codes[i]) != i)) return false;
            return true;
        }
    };
}
