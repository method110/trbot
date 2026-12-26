#include <Geode/Geode.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <imgui-cocos.hpp>
#include "../ui/viewport.hpp"
#include <Windows.h>
#include <chrono>
#include "../playback/replay.hpp"
#include "../ui/recorder.hpp"
#include "../ui/fonts.hpp"
#include "render.hpp"

using namespace geode::prelude;

namespace trbot {
    namespace file = geode::utils::file;
    static ui::Recorder& menu() {
        static ui::Recorder panel;
        return panel;
    }
    ui::Studio& ui::studio() { return menu(); }

    static bool useMonitorFPS() {
        auto dc = wglGetCurrentDC();
        auto window = dc ? WindowFromDC(dc) : nullptr;
        if (!window) return false;
        auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) ||
            mode.dmDisplayFrequency < 30 || mode.dmDisplayFrequency > 10000)
            return false;
        session.fps = mode.dmDisplayFrequency;
        return true;
    }

    using Picker = ui::Recorder::Picker;
    static void runPicker(Picker picker) {
        if (picker == Picker::None) return;
        file::FilePickOptions options;
        if (picker == Picker::Audio)
            options.filters = {{"Audio", {"*.mp3", "*.ogg", "*.wav", "*.flac", "*.m4a", "*.aac", "*.opus"}}};
        else if (picker != Picker::Folder)
            options.filters = {{"TRBot and Silicate", {"*.txt", "*.slc"}}};
        if (picker == Picker::AddFiles) {
            static geode::async::TaskHolder<file::PickManyResult> files;
            files.spawn(file::pickMany(std::move(options)), [](file::PickManyResult result) {
                if (result.isErr()) return menu().finishPicker(Picker::AddFiles, {}, true);
                std::vector<std::filesystem::path> paths;
                for (auto const& path : result.unwrap()) paths.emplace_back(path.native());
                menu().finishPicker(Picker::AddFiles, paths);
            });
            return;
        }
        static geode::async::TaskHolder<file::PickResult> task;
        const auto mode = picker == Picker::Folder ? file::PickMode::OpenFolder : file::PickMode::OpenFile;
        task.spawn(file::pick(mode, std::move(options)), [picker](file::PickResult result) {
            if (result.isErr()) return menu().finishPicker(picker, {}, true);
            auto path = std::move(result).unwrap();
            if (path) menu().finishPicker(picker, {std::filesystem::path(path->native())});
            else menu().finishPicker(picker, {});
        });
    }

    static void drawLastInput(std::size_t cursor) {
        auto const& events = session.macro.events;
        if (!cursor || cursor > events.size()) {
            ImGui::TextUnformatted("No input sent yet");
            return;
        }
        auto const& event = events[cursor - 1];
        ImGui::TextWrapped("Last input at tick %llu, P%d %s",
            static_cast<unsigned long long>(event.frame), event.p2 ? 2 : 1,
            event.down ? "press" : "release");
    }

    static void drawInfo() {
        auto const& macro = session.macro;
        auto const& timeline = session.timeline;
        double const tps = session.tps();
        if (macro.events.empty() || tps <= 0) {
            ImGui::TextUnformatted("No macro loaded");
        } else {
            ImGui::TextWrapped("%s", session.filename.c_str());
            ImGui::Text("%zu events | %.0f TPS | %.2fx speed", macro.events.size(), tps, session.speed);
            ImGui::TextWrapped("Last event at tick %llu (%.3f s)",
                static_cast<unsigned long long>(macro.events.back().frame),
                macro.events.back().frame / tps);
        }
        ImGui::Separator();
        if (menu().timingOptions.lockFPS)
            ImGui::TextWrapped("Render %d FPS | Target %u FPS", menu().measuredFPS, session.fps);
        else ImGui::TextWrapped("Render %d FPS | Game controlled", menu().measuredFPS);
        if (session.attempt && tps > 0) {
            if (session.lastInputDt > 0.f)
                ImGui::Text("Input step %.3f ms", session.lastInputDt * 1000.);
            ImGui::TextWrapped("Level %d | Attempt %u | Offset %+d",
                session.levelID, session.attempt, timeline.offset);
            ImGui::TextWrapped("Tick %llu (%.3f s) | %zu / %zu events",
                static_cast<unsigned long long>(timeline.step), timeline.step / tps,
                timeline.cursor, macro.events.size());
            drawLastInput(timeline.cursor);
        }
        if (inPreview()) ImGui::TextUnformatted("Test attempt");
        ImGui::Separator();
        if (session.lastDeath || session.bestPercent > 0.f)
            ImGui::Text("Session best %.2f%% | Offset %+d", session.bestPercent, session.bestOffset);
        if (auto const& death = session.lastDeath; death && tps > 0) {
            ImGui::Text("Last death - P%d at %.2f%%", death->player, death->percent);
            ImGui::TextWrapped("Tick %llu (%.3f s) | Offset %+d",
                static_cast<unsigned long long>(death->step), death->step / tps, death->offset);
            ImGui::Text("%zu / %zu events", death->cursor, macro.events.size());
            drawLastInput(death->cursor);
        } else {
            ImGui::TextUnformatted("No death recorded");
        }
        ImGui::Separator();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
        ImGui::SliderInt("Tick offset", &session.offset, -32, 32, "%+d", ImGuiSliderFlags_AlwaysClamp);
        auto pos = ImGui::GetCursorScreenPos();
        if (ui::optionSwitch("scanOffsets", "Scan offsets on restart", pos.x,
                             pos.x + ImGui::GetContentRegionAvail().x, pos.y + ui::controlH / 2,
                             menu().scanOffsets, !menu().video.busy())) {
            menu().scanOffsets = !menu().scanOffsets;
            menu().persist();
        }
        ImGui::Text("Next attempt offset %+d ticks", session.nextOffset());
        ImGui::TextWrapped("%s", session.scanOffsets
            ? "Try both sides of the selected offset, one tick farther each round."
            : "Negative offsets send inputs earlier.");
        if (!session.error.empty()) ImGui::TextWrapped("%s", session.error.c_str());
    }

    struct View {
        ImVec2 origin{}, size{}, screen{}, maxOrigin{};
        float scale = 1.f;
        bool active = false;
        bool centered = true;
        bool compact = false;
        unsigned transformed = 0;
        void before(ImGuiContext& g) {
            auto &io = g.IO;
            auto &m = menu();
            active = session.menu && io.DisplaySize.x > 0 && io.DisplaySize.y > 0;
            if (!active) return;
            const auto old = screen;
            screen = io.DisplaySize;
            const auto layout = ui::menuLayout(screen, m.compactMenu, m.maximize, m.menuScale, m.reserveTooltipSpace());
            maxOrigin = layout.maxOrigin;
            if (layout.scale != scale || std::exchange(m.centerRequested, false)) centered = true;
            scale = layout.scale;
            size = layout.size;
            if (compact != m.compactMenu) centered = true;
            compact = m.compactMenu;
            if (old.x != screen.x || old.y != screen.y || centered)
                m.origin = {std::floor((screen.x - size.x * scale) / 2), std::floor((screen.y - size.y * scale) / 2)};
            if (!m.maximize) {
                m.origin.x = std::clamp(m.origin.x, 0.f, maxOrigin.x);
                m.origin.y = std::clamp(m.origin.y, 0.f, maxOrigin.y);
            }
            origin = m.maximize ? ImVec2(0, 0) : m.origin;
            io.DisplaySize = {screen.x / scale, screen.y / scale};
            for (auto& ev : g.InputEventsQueue) {
                if (ev.Type == ImGuiInputEventType_MousePos && ev.EventId > transformed && ev.MousePos.PosX > -1e20f) {
                    transformed = ev.EventId;
                    ev.MousePos.PosX = (ev.MousePos.PosX - origin.x) / scale;
                    ev.MousePos.PosY = (ev.MousePos.PosY - origin.y) / scale;
                }
            }
        }
        void after(ImGuiContext& g) {
            if (!active) return;
            g.IO.DisplaySize = screen;
            auto* data = ImGui::GetDrawData();
            if (!data) return;
            data->DisplayPos = {0, 0};
            data->DisplaySize = screen;
            for (auto* list : data->CmdLists) {
                for (auto& v : list->VtxBuffer) {
                    v.pos.x = origin.x + v.pos.x * scale;
                    v.pos.y = origin.y + v.pos.y * scale;
                }
                for (auto& cmd : list->CmdBuffer) {
                    auto& r = cmd.ClipRect;
                    r = {std::clamp(origin.x + scale*r.x, 0.f, screen.x), std::clamp(origin.y + scale*r.y, 0.f, screen.y),
                         std::clamp(origin.x + scale*r.z, 0.f, screen.x), std::clamp(origin.y + scale*r.w, 0.f, screen.y)};
                }
            }
        }
        void dragHeader() {
            auto &m = menu();
            auto mouse = ImGui::GetIO().MousePos;
            if (ImGui::IsMouseClicked(0) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
                mouse.y >= 0 && mouse.y < ui::titleH && mouse.x >= 0 && mouse.x < ui::headerDragEnd(size.x)) {
                if (ImGui::IsMouseDoubleClicked(0)) m.maximize = !m.maximize;
                else {
                    m.dragging = !m.maximize && !m.lockWindow;
                    m.drag = mouse;
                }
            }
            if (!ImGui::IsMouseDown(0)) m.dragging = false;
            if (m.dragging) {
                centered = false;
                m.origin.x = std::clamp(std::round(origin.x + (mouse.x - m.drag.x) * scale), 0.f, maxOrigin.x);
                m.origin.y = std::clamp(std::round(origin.y + (mouse.y - m.drag.y) * scale), 0.f, maxOrigin.y);
            }
        }
    };
    static View view;

    static void pollModifiers(ImGuiIO& io, bool focused) {
        auto held = [&](int vk) { return focused && (GetAsyncKeyState(vk)&0x8000); };
        io.AddKeyEvent(ImGuiMod_Shift,held(VK_SHIFT));
        io.AddKeyEvent(ImGuiMod_Ctrl,held(VK_CONTROL) && !held(VK_RMENU));
        io.AddKeyEvent(ImGuiMod_Alt,held(VK_MENU));
    }

    static double keyTime() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static bool typing() {
        auto& m = menu();
        return (session.menu && (m.capturingText || m.popupOpen || m.editorFrozen ||
                (ImGuiCocos::get().isInitialized() && ImGui::GetIO().WantTextInput))) ||
               CCIMEDispatcher::sharedDispatcher()->hasDelegate();
    }

    static void draw() {
        auto& m = menu();
        auto& io = ImGui::GetIO();
        io.MouseDrawCursor = session.menu && PlayLayer::get() != nullptr;
        static bool wasOpen = false;
        if (!session.menu) {
            if (wasOpen) m.persist();
            wasOpen = false;
            m.releaseMenuInput();
            return;
        }
        if (!view.active) return;
        if (!wasOpen) {
            if (m.phase == ui::Studio::Idle && !m.editorOpen() && !m.video.busy()) m.rescanFolders();
            if (m.page == ui::Recorder::Page::Render && !m.video.busy()) m.video.rescan = true;
            wasOpen = true;
        }
        if (!session.error.empty()) {
            m.message(session.error, true);
            session.error.clear();
        }
        view.dragHeader();
        m.draw(view.size);
        if (m.closeRequested) {
            m.closeRequested = false;
            session.menu = false;
            m.releaseMenuInput();
        }
        runPicker(m.takePicker());
        if (std::exchange(m.openLogs, false) && !file::openFolder(dirs::getGeodeLogDir()))
            m.reportStatus = "Cannot open the log folder.";
        if (std::exchange(m.showReport, false) && !m.lastReport.empty() && !file::openFolder(ui::utf8(m.lastReport)))
            m.reportStatus = "Cannot show the report.";
        if (m.diagnostics) {
            ImGui::SetNextWindowSize({410, 418}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("TRBot diagnostics", &m.diagnostics)) drawInfo();
            ImGui::End();
        }
    }
    void setupUI() {
        ImGuiCocos::get().setup([] {
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            view.transformed = 0;
            ui::loadFonts(io);
            if (menu().directory.empty()) {
                menu().modVersion = Mod::get()->getVersion().toVString();
                menu().geodeVersion = Loader::get()->getVersion().toNonVString();
                menu().gameVersion = GEODE_GD_VERSION_STRING;
                if (useMonitorFPS()) menu().fps = session.fps;
                menu().initialize(std::filesystem::path(Mod::get()->getSaveDir().native()), false);
            }
            ui::setupStyle(menu().theme);
            ImGuiContextHook hook;
            hook.Type = ImGuiContextHookType_NewFramePre;
            hook.Callback = [](ImGuiContext* ctx, ImGuiContextHook*) { view.before(*ctx); };
            ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
            hook.Type = ImGuiContextHookType_RenderPost;
            hook.Callback = [](ImGuiContext* ctx, ImGuiContextHook*) { view.after(*ctx); };
            ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
            hook.Type = ImGuiContextHookType_NewFramePost;
            hook.Callback = [](ImGuiContext* ctx, ImGuiContextHook*) {
                if (view.active) ui::positionViewport(*ctx,view.origin,view.scale);
            };
            ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
        }).setPreDrawCall([] {
            auto& m = menu();
            m.presented(keyTime());
            video::present(m, session.menu && m.page == ui::Recorder::Page::Render);
            session.scanOffsets = m.scanOffsets && !m.video.busy() && m.phase != ui::Studio::Recording;
            if ((!session.menu && !m.stepKey) || !ImGuiCocos::get().isInitialized()) return;
            auto dc = wglGetCurrentDC();
            bool focused = dc && GetForegroundWindow() == WindowFromDC(dc);
            if (m.stepKey) {
                auto* layer = PlayLayer::get();
                if (!focused || !layer || layer->m_isPaused || m.binding >= 0 || typing() ||
                    !(GetAsyncKeyState(m.stepKey) & 0x8000)) m.stepKey = 0;
                else m.repeatFrameKey(keyTime());
            }
            if (!session.menu) return;
            auto& io = ImGui::GetIO();
            pollModifiers(io,focused);
            io.AddMouseButtonEvent(1, focused && (GetAsyncKeyState(VK_RBUTTON) & 0x8000));
            if (menu().frameAdvance && !io.WantTextInput) {
                io.AddKeyEvent(ImGuiKey_LeftArrow, focused && (GetAsyncKeyState(VK_LEFT) & 0x8000));
                io.AddKeyEvent(ImGuiKey_RightArrow, focused && (GetAsyncKeyState(VK_RIGHT) & 0x8000));
            }
        }).draw(draw);
        ScrollWheelEvent().listen([](double x, double y) -> bool {
            if (!session.menu || !view.active || !ImGuiCocos::get().isInitialized()) return false;
            auto& io = ImGui::GetIO();
            const auto mouse = io.MousePos;
            if (!io.WantCaptureMouse && !(mouse.x>=0 && mouse.x<view.size.x &&
                                         mouse.y>=0 && mouse.y<menu().visibleHeight)) return false;
            io.AddMouseWheelEvent(float(x),float(y));
            return true;
        },-100).leak();
        KeyboardInputEvent().listen([](KeyboardInputData& e) -> bool {
            using Action = KeyboardInputData::Action;
            auto& m = menu();
            int key = static_cast<int>(e.key);
            if (e.key == KEY_RightMenu || e.native.code == VK_RMENU) key = VK_RMENU;
            if (key >= KEY_ArrowUp && key <= KEY_ArrowRight) key = int(e.native.code);
            static std::array<bool, 256> consumed{};
            if (key > 0 && key < int(consumed.size())) {
                if (e.action == Action::Release) {
                    if (m.stepKey == key) m.stepKey = 0;
                    if (std::exchange(consumed[key], false)) return true;
                } else if (e.action == Action::Repeat && consumed[key]) return true;
                else if (e.action == Action::Press) {
                    if (session.menu && m.binding >= 0 && !m.popupOpen && !m.collapsed) {
                        m.assignKey(key);
                        consumed[key] = true;
                        return true;
                    }
                    auto* layer = PlayLayer::get();
                    if (key == m.frameKeys.codes[ui::FrameKeys::Menu] &&
                        (key == VK_RMENU || (!e.modifiers && !typing()))) {
                        session.menu = !session.menu;
                        if (!session.menu) m.releaseMenuInput();
                        m.collapsed = false;
                        consumed[key] = true;
                        return true;
                    }
                    if (!m.video.busy() && (layer || session.menu) && !e.modifiers && m.frameKeys.find(key) >= 0 &&
                        (!layer || !layer->m_isPaused || m.frameKeys.find(key) == ui::FrameKeys::Toggle) &&
                        !typing() && m.pressFrameKey(key, keyTime())) {
                        consumed[key] = true;
                        return true;
                    }
                }
            }
            bool open = session.menu && !m.video.busy() && e.key == KEY_O && (e.modifiers & KeyboardModifier::Control);
            if (!open && e.key != KEY_F9 && e.key != KEY_F10) return false;
            if (e.action == KeyboardInputData::Action::Press) {
                if (open) {
                    if (!m.popupOpen) m.requestPicker(Picker::OpenMacro);
                }
                else if (e.key == KEY_F10) { m.diagnostics = !m.diagnostics; session.menu = true; }
                else stop();
            }
            return true;
        }, -100).leak();
    }
}
