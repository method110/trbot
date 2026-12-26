#include "../src/ui/viewport.hpp"
#include "../src/ui/recorder.hpp"
#include "../src/ui/fonts.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace trbot::ui;
static std::unordered_map<string, ImRect> items;

void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx, ImGuiID id, const ImRect& rect, const ImGuiLastItemData*) {
    auto* w = ctx->CurrentWindow;
    if (id && w && !w->IDStack.empty() && id == w->GetID("##format")) items["##format"] = rect;
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext* ctx, ImGuiID, const char* text, ImGuiItemStatusFlags) {
    if (text) items.try_emplace(text, ctx->LastItemData.Rect);
}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return ""; }

static void check(bool passed, const char* step) {
    if (!passed) {
        std::cerr << "FAIL " << step << " (visible items)";
        for (auto& pair : items) std::cerr << ' ' << pair.first;
        std::cerr << '\n';
        std::exit(1);
    }
}

static void test(ImVec2 viewport, const fs::path& root) {
    auto* context = CreateContext();
    auto& io = GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.DisplaySize = viewport;
    loadFonts(io);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    setupStyle();
    context->TestEngineHookItems = true;
    Recorder r;
    r.initialize(root);
    for (int i = 0; i <= 120; ++i) r.presented(i / 240.);
    check(r.measuredFPS == 240 && r.fps == 60, "FPS display follows rendering, not the limit");
    vector<Event> data{{11,true,false},{11,false,false},{15,true,true},{17,false,true}};
    int original = r.saveNew(Studio::local, "Sample", ".slc", data, 52860);
    check(original && r.load(original), "open SLC");
    float tipBottom = 0, tipLeft = 0, tipTop = 0, firstLetter = 0;
    int tipAlpha = 0;
    bool outside = false;
    auto rect = [&](const char* name) {check(items.contains(name),name); return items.at(name);};
    auto frame = [&] {
        items.clear();
        const bool bar = r.reserveTooltipSpace();
        io.DisplaySize = menuLayout({viewport.x,viewport.y+(bar ? titleH : 0)},r.compactMenu,r.maximize,100,bar).size;
        const auto size = io.DisplaySize;
        if (outside) io.DisplaySize = {1520,980};
        NewFrame();
        if (outside) positionViewport(*context,{232,140},1.25f);
        r.draw(size);
        tipBottom = 0;
        tipAlpha = 0;
        tipLeft = tipTop = firstLetter = FLT_MAX;
        for (auto& vertex : GetForegroundDrawList()->VtxBuffer) {
            tipBottom = std::max(tipBottom, vertex.pos.y);
            tipLeft = std::min(tipLeft,vertex.pos.x);
            tipTop = std::min(tipTop,vertex.pos.y);
            if ((vertex.col & ~IM_COL32_A_MASK) == (ink & ~IM_COL32_A_MASK))
                firstLetter = std::min(firstLetter,vertex.pos.x);
            tipAlpha = std::max(tipAlpha, int(vertex.col >> IM_COL32_A_SHIFT));
        }
        Render();
        for (auto* tex : *GetDrawData()->Textures) {
            if (tex->Status == ImTextureStatus_WantCreate) tex->SetTexID(tex->UniqueID);
            if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
                tex->SetStatus(ImTextureStatus_OK);
        }
    };
    auto clickAt = [&](ImVec2 pos, int button = 0) {
        io.AddMousePosEvent(pos.x, pos.y);
        frame();
        io.AddMouseButtonEvent(button, true);
        frame();
        io.AddMouseButtonEvent(button, false);
        frame();
        frame();
        frame();
    };
    auto click = [&](const char* name, int button = 0) {
        check(items.contains(name), name);
        clickAt(items.at(name).GetCenter(), button);
    };
    frame();
    frame();
    check(rect("compactMenu").Min.x >= headerDragEnd(r.width) &&
          rect("compactMenu").Max.x < r.width - 3*windowButtonW, "size switch is outside drag and window controls");
    check(r.compactMenu && r.width == 900 && r.height == 450+footerH && r.loaded == original, "compact window by default");
    click("compactMenu");
    check(!r.compactMenu && r.width == viewport.x && r.height == viewport.y, "switch to regular size");
    Recorder layout;
    layout.initialize(root, false);
    check(!layout.compactMenu, "regular size preference survives restart");
    click("compactMenu");
    Recorder compact;
    compact.initialize(root,false);
    check(compact.compactMenu && r.compactMenu, "restore and save compact mode");
    if (viewport.x>900) click("compactMenu");
    const float themeY = rect("theme").Min.y, trackY = rect("track").Min.y;
    auto checkTimeline = [&] {
        check(rect("theme").Min.y == themeY && rect("Settings").Min.y == themeY &&
              rect("track").Min.y == trackY && r.bottom == r.height-footerH,
              "unchanged sidebar and timeline position across pages");
    };
    check(tipLeft==0 && tipTop==r.height && tipBottom-tipTop==titleH,"idle bottom bar matches title height");
    const int wholeRows = int((rect("load").Min.y-6-rect("item").Min.y)/rowH);
    check(wholeRows >= (viewport.x==900 ? 7 : 13),"unified macro library makes room for whole rows");
    check(rect("ext").Max.x < rect("order").Min.x && rect("stars").Max.x < rect("ext").Min.x,
          "filter and order buttons fit");
    const auto typeValue = [&](const char* name, const char* text) {
        auto pos = items.at(name).GetCenter();
        clickAt(pos);
        clickAt(pos);
        check(items.contains("##number"),"double click enters precise input");
        io.AddInputCharactersUTF8(text);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter,true);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter,false);
        frame();
        frame();
    };
    typeValue("speed","12.75");
    check(r.speed==12.75f,"exact speed above slider range");
    auto speedBar=rect("speed");
    clickAt({speedBar.Max.x-1,speedBar.GetCenter().y});
    check(r.speed==2.f,"drag stops at two");
    io.AddKeyEvent(ImGuiMod_Ctrl,true);
    frame();
    clickAt({speedBar.Min.x+speedBar.GetWidth()*.375f,speedBar.GetCenter().y});
    check(r.speed==.75f, "Ctrl rounds dragging to quarter steps");
    io.AddKeyEvent(ImGuiMod_Ctrl,false);
    frame();
    r.speed = 1.f;
    const float recordY = rect("record").Min.y;
    click("timelineToggle");
    check(r.height>r.bottom && r.height<r.bottom+footerH,"timeline slides partway on close");
    for (int i=0;i<16;++i) frame();
    check(r.height==r.bottom && !items.contains("track") && tipTop==r.bottom &&
          rect("record").Min.y==recordY && rect("theme").Min.y==themeY,"hiding only moves the tracks and hint bar");
    Recorder savedTimeline;
    savedTimeline.initialize(root,false);
    check(savedTimeline.timelineHidden,"timeline visibility survives reload");
    click("folders");
    click("add");
    check(rect("apply").Max.y < io.DisplaySize.y,"folded window keeps the entire source form visible");
    click("cancelFolder");
    click("close");
    click("Settings");
    check(!items.contains("track") && rect("theme").Min.y==themeY, "keep folded across tabs");
    click("tipLocation");
    check(rect("By cursor").Max.y < io.DisplaySize.y,"folded window keeps tooltip options visible");
    click("Bottom bar");
    click("timelineToggle");
    for (int i=0;i<16;++i) frame();
    checkTimeline();
    click("Record");
    click("play");
    check(r.phase==Studio::Playing,"play loaded macro");
    check(!r.allowClicks && !r.acceptsPlaybackClicks(), "playback input blocked by default");
    auto playbackEvents = r.events;
    click("allowClicks");
    check(r.acceptsPlaybackClicks() && r.events == playbackEvents && r.phase == Studio::Playing,
          "enable manual input without editing the replay");
    Recorder savedClicks;
    savedClicks.initialize(root,false);
    check(savedClicks.allowClicks, "persist manual input preference");
    r.request = Studio::NonePending;
    r.publishFrame(6,true,false);
    r.bookmarks.level = "Sample level";
    click("addBookmark");
    check(r.request == Studio::SaveBookmark && r.frame() == 6, "add a bookmark at the live frame");
    r.request = Studio::NonePending;
    const int pin = r.bookmarks.save(r.bookmarkKey(),6,33.33f,{});
    click("bookmarks");
    check(rect("jumpBookmark").Max.y < r.bottom, "bookmark panel fits above the timeline");
    click("jumpBookmark");
    check(r.request == Studio::RestoreBookmark && r.bookmarks.selected == pin, "jump from list");
    r.request = Studio::NonePending;
    r.bookmarks.selected = 0;
    auto ruler = rect("track");
    clickAt({ruler.Min.x + 1, ruler.Min.y + 6});
    check(r.request == Studio::RestoreBookmark && r.bookmarks.selected == pin, "jump from marker");
    r.request = Studio::NonePending;
    click("bookmarks");
    click("removeBookmark");
    check(r.bookmarks.entries.empty() && r.events == playbackEvents, "remove marker without editing");
    click("closeBookmarks");
    auto lane = rect("track");
    io.AddMousePosEvent(lane.GetCenter().x, lane.GetCenter().y);
    frame();
    io.AddMouseButtonEvent(0,true);
    frame();
    check(r.request == Studio::Seek && r.destination == 18 && r.playheadFrame() == 6 &&
          r.recoveryPercent() == 0, "forward click during playback keeps the current frame");
    r.request = Studio::NonePending;
    r.startRecovery(6);
    r.publishFrame(9, false, false);
    check(!r.acceptsPlaybackClicks() && r.recoveryPercent() == 25, "manual input blocked during seek");
    for (int k = 0; k < 4; ++k) frame();
    check(r.request == Studio::NonePending && r.playheadFrame() == 9 && r.destination == 18 &&
          string(r.status()) == "Seeking", "held click lets the game catch up");
    io.AddMouseButtonEvent(0,false);
    frame();
    r.publishFrame(18,false,false);
    check(!r.recovering && string(r.status())=="Playing", "normal playhead returns");
    r.request=Studio::NonePending;
    r.waiting=false;
    check(r.acceptsPlaybackClicks(), "manual input resumes after seek");
    click("allowClicks");
    check(!r.allowClicks && r.events == playbackEvents && r.request == Studio::NonePending,
          "disable manual input in place");
    click("Edit");
    check(r.editorFrozen,"draft temporarily freezes playback");
    click("Record");
    check(!r.editorFrozen && r.phase==Studio::Playing && !r.paused,"leaving edit resumes play");
    r.time=1.;
    r.prepareLevelEntry();
    check(r.phase==Studio::Playing && r.request==Studio::StartRun && r.waiting && r.frame()==0,
          "new play layer cannot inherit a stale playback cursor");
    click("play");
    click("Edit");
    checkTimeline();
    check(r.editorOpen() && r.editorId == original, "Edit tab");
    click("Record");
    check(!r.editorOpen() && r.phase == Studio::Idle, "Record tab does not start recording");
    check(rect("advance").GetHeight() == rect("speed").GetHeight() &&
          rect("prev").GetHeight() == rect("stepOptions").GetHeight(), "aligned timing rows");
    click("advance");
    check(r.frameAdvance && string(r.status()) == "Stepping", "frame advance switch and header");
    click("advance");
    click("speedOptions");
    auto back = rect("keepPitch").GetCenter();
    io.AddMousePosEvent(back.x, back.y);
    frame();
    const float panelEdge = rect("keepPitch").Max.x + 14;
    io.AddMousePosEvent(panelEdge+62,back.y);
    for (int i=0; i<120; ++i) frame();
    check(items.contains("keepPitch") && r.popupOpen, "stationary pointer in glow area never times out");
    io.AddMousePosEvent(back.x,back.y);
    frame();
    check(items.contains("keepPitch") && r.popupOpen, "return to panel without a countdown");
    io.AddMousePosEvent(panelEdge+88,back.y);
    frame();
    check(!r.popupOpen, "dismiss immediately when crossing the distance threshold");
    frame();
    check(!items.contains("keepPitch"), "closed settings are no longer drawn");
    click("speedOptions");
    click("keepPitch");
    check(r.keepPitch, "pitch unavailable without sync");
    click("syncAudio");
    click("keepPitch");
    check(r.syncAudio && !r.keepPitch, "speed switches");
    click("close");
    check(rect("replaceImports").Min.x > navW + 22 + widthOf("Recording",22,true), "header fits");
    click("replaceImports");
    check(r.replaceImports && r.replacesOriginal(*r.row(original)), "import switch");
    click("item", 1);
    click("Convert...");
    check(r.dialog == Recorder::Convert && r.outputFormat == 0 && r.rows.size() == 1, "TXT selected, no immediate write");
    io.AddMousePosEvent(viewport.x-12, viewport.y-12);
    for (int i = 0; i < 95; ++i) frame();
    check(r.popupOpen && r.dialog == Recorder::Convert, "conversion form stays open");
    click("##format");
    click("TRBot (.txt)");
    click("cancelDlg");
    check(r.dialog == Recorder::Closed && r.rows.size() == 1, "cancel before writing");
    click("item", 1);
    click("Convert...");
    click("confirmDlg");
    check(r.dialog == Recorder::Closed && r.rows.size() == 2 && r.loaded == original &&
          r.row(r.selected)->file() == "Sample.txt" && r.row(r.selected)->recorded == data, "convert SLC to TXT");
    click("item", 1);
    click("Convert...");
    check(r.dialog == Recorder::Convert && r.outputFormat == 1 && string(r.title) == "Sample (2)", "unique reverse name");
    click("confirmDlg");
    check(r.rows.size() == 3 && r.row(r.selected)->file() == "Sample (2).slc" &&
          r.row(r.selected)->recorded == data && r.row(r.selected)->rate == 52860, "convert TXT to SLC");
    r.openEditor(original);
    auto& scrollDraft = r.editorDrafts.at(original);
    for (unsigned n=20; n<200; ++n) scrollDraft.inputs.push_back({n,n%2==0,false});
    frame(); frame();
    const auto pointer = rect("input").GetCenter();
    io.AddMousePosEvent(pointer.x,pointer.y);
    frame();
    auto scrollY = [&] {
        for (auto* window : context->Windows)
            if (window->Active && std::string_view(window->Name).find("eventRows")!=string::npos)
                return window->Scroll.y;
        return -1.f;
    };
    io.AddMouseWheelEvent(0,-1);
    frame(); frame();
    check(scrollY()>0 && scrollY()<78, "wheel moves through intermediate rows");
    for (int n=0; n<24; ++n) frame();
    check(scrollY()==78, "wheel settles after three rows");
    scrollDraft.inputs = data;
    scrollDraft.previewIndex.invalidate();
    scrollDraft.select(0);
    scrollDraft.reveal=true;
    r.editorDrafts.at(original).inputs[0].frame = 10;
    r.editorDrafts.at(original).dirty = true;
    frame();
    check(!items.contains("Plain text"),"two editor tabs");
    click("selectedText");
    auto& d = r.editorDrafts.at(original);
    check(d.mode == Recorder::EditMode::Table && d.textSelection && d.text.starts_with("10 1 0"), "plain text from draft");
    click("selectedText");
    click("CPS");
    check(!d.graph.empty() && d.peak[0]==1 && d.peak[1]==1,"CPS separates players and releases");
    auto setLimit=[&](const char* id,const char* value){
        click(id);
        io.AddInputCharactersUTF8(value);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter,true);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter,false);
        frame();
    };
    setLimit("##cpsLimit","22");
    setLimit("##frameLimit","2");
    setLimit("##burstLimit","55");
    setLimit("##burstClicks","3");
    check(d.limits==trbot::cps::Limits{22,2,55,3},"all four CPS limits update the report");
    click("chartBurst");
    check(r.burstChart && !items.contains("cpsSum"),"burst chart uses separate players");
    click("chartSecond");
    click("warps");
    check(items.contains("applyWarp"),"timewarp editor");
    click("##warpFrame");
    io.AddInputCharactersUTF8("11");
    frame();
    click("##warpFactor");
    io.AddInputCharactersUTF8("2");
    frame();
    click("applyWarp");
    check(d.clock.warps==trbot::cps::Warps{{11,2.}} && d.clock.frameAt(d.clock.seconds(15))==15,
          "timewarp affects the chart clock");
    click("closeWarps");
    Recorder savedAnalysis;
    savedAnalysis.initialize(root);
    check(savedAnalysis.cpsLimits==d.limits && savedAnalysis.rows.size()==3 &&
          std::any_of(savedAnalysis.rows.begin(),savedAnalysis.rows.end(),[&](auto& it){
              return it.file()=="Sample.slc" && it.warps.active()==d.clock.warps;
          }),"CPS preferences and macro-specific timewarps persist");
    click("resetCps");
    check(d.limits==trbot::cps::Limits{} && d.clock.warps.size()==1,"ILL reset keeps markers");
    click("warps");
    click("removeWarp");
    check(d.clock.warps.empty(),"delete timewarp marker");
    click("restoreWarps");
    click("closeWarps");
    auto graph = rect("cpsGraph").GetCenter();
    io.AddMousePosEvent(graph.x,graph.y);
    frame();
    io.AddMouseWheelEvent(0,1);
    frame();
    check(d.graphSpan<1 && d.graphStart>0 && d.cachedSpan==d.graphSpan, "zoom around pointer and resample");
    click("cpsSum");
    check(r.cpsLines[2],"toggle combined line");
    check(d.combinedPeak==2, "combined presses");
    click("cpsFit");
    check(d.graphSpan==1 && d.graphStart==0, "zoom reset");
    click("cpsGraph");
    check(d.mode == Recorder::EditMode::Table && d.index>=0, "CPS jumps into table");
    auto entry = rect("input").GetCenter();
    clickAt(entry);
    io.AddKeyEvent(ImGuiMod_Shift,true);
    clickAt({entry.x,entry.y+26});
    io.AddKeyEvent(ImGuiMod_Shift,false);
    frame();
    check(d.selectionSize()==2, "shift-select consecutive inputs");
    outside = viewport.x == 900;
    frame();
    click("offsetEdit");
    if (outside) check(rect("applyOffset").Max.x > r.width && GetMainViewport()->Pos.x < 0,
                       "popup crosses menu edge in the game viewport");
    check(d.shiftPlayer == 3, "offset starts with selected inputs");
    io.AddInputCharactersUTF8("-20");
    frame();
    auto apply = rect("applyOffset");
    clickAt({apply.Max.x-6,apply.GetCenter().y});
    check(!d.shiftError.empty() && d.inputs.front().frame == 10, "offset rejects negative frame");
    click("Both");
    d.shift = 3;
    click("applyOffset");
    outside = false;
    frame();
    check(d.inputs.front().frame == 13 && d.inputs.back().frame == 20 && !r.popupOpen, "offset both");
    click("offsetEdit");
    io.AddInputCharactersUTF8("-3");
    frame();
    click("Both");
    click("applyOffset");
    click("saveEdit");
    check(!r.saveAsNew, "enabled editor targets original");
    click("replaceImports");
    check(!r.replaceImports && r.saveAsNew, "disabled editor targets TXT");
    click("asCurrent");
    check(r.saveAsNew, "disabled original protected");
    click("save");
    check(!r.editorOpen() && r.row(r.loaded)->file() == "Sample (2).txt" &&
          r.row(r.loaded)->recorded.front().frame == 10 && r.row(original)->recorded == data, "editor copy");
    frame();
    frame();
    click("timingOptions");
    check(r.popupOpen && r.timingOptions.lockFPS, "open timing");
    click("trueRealTime");
    check(!r.timingOptions.trueRealTime, "true real time disabled until enabled");
    click("realTime");
    click("trueRealTime");
    check(r.timingOptions.exhaustive() && !r.timingOptions.lockFPS, "true real time switch");
    click("lockFPS");
    check(!r.timingOptions.realtime() && r.timingOptions.lockFPS, "FPS lock");
    click("realTime");
    click("close");
    click("Visuals");
    checkTimeline();
    check(rect("hitboxSettings").Max.x <= rect("hitboxes").Min.x &&
          rect("hitboxes").Max.x < rect("triggers").Min.x &&
          rect("triggers").Max.x < rect("playerBoxes").Min.x &&
          rect("trailInEditor").Max.y < r.bottom && rect("##trailLength").Max.y < r.bottom,
          "independent overlay actions, compact settings groups above timeline");
    click("trajectorySettings");
    check(r.visualPanel == Recorder::VisualPanel::Trajectory && !r.hitboxes.enabled && !r.trajectory.enabled &&
          !items.contains("triggers") && items.contains("trajectoryTime"), "trajectory panel without changing overlays");
    click("trajectoryHold");
    check(r.trajectory.hold && r.trajectory.release, "disabled trajectory controls");
    click("trajectory");
    click("trajectoryRelease");
    check(r.trajectory.enabled && r.trajectory.hold && !r.trajectory.release && !r.hitboxes.enabled,
          "trajectory works independently of hitboxes");
    click("trajectoryHold");
    check(!r.trajectory.hold && r.trajectory.release, "keep at least one path");
    click("trajectoryHold");
    typeValue("trajectoryTime","0.85");
    typeValue("trajectoryWidth","2.5");
    check(r.trajectory.hold && r.trajectory.release && r.trajectory.seconds==.85f && r.trajectory.lineWidth==2.5f,
          "two paths and editable trajectory sliders");
    click("hitboxes");
    check(r.hitboxes.enabled && !items.contains("boxTrail"), "switch without leaving trajectory");
    click("details");
    check(r.hitboxes.enabled && items.contains("triggers"), "chevron opens hitbox settings");
    clickAt({rect("details").GetCenter().x, rect("trajectorySettings").GetCenter().y});
    check(r.visualPanel == Recorder::VisualPanel::Trajectory, "trajectory chevron");
    click("hitboxSettings");
    check(r.visualPanel == Recorder::VisualPanel::Hitboxes && r.hitboxes.enabled, "open from label");
    click("hitboxes");
    click("triggers");
    check(!r.hitboxes.triggers && !r.hitboxes.rotated, "disabled until enabled");
    click("hitboxes");
    click("triggers");
    click("rotateBoxes");
    click("trailTps");
    check(r.hitboxes.triggers && r.hitboxes.rotated && r.hitboxes.length == 60,
          "independent trigger and rotation controls, trail disabled");
    click("boxTrail");
    click("trailTps");
    click("trailInEditor");
    check(r.hitboxes.inEditor && r.hitboxes.physics && !items.contains("fadeTrail"), "physics trail settings");
    click("##trailLength");
    io.AddInputCharactersUTF8("300");
    frame();
    check(r.hitboxes.length==HitboxOptions::maxLength, "typed trail length capped");
    typeValue("lineWidth","0.1");
    check(r.hitboxes.lineWidth==.1f,"minimum line width");
    click("triggers");
    click("triggers");
    typeValue("lineWidth","10.5");
    check(r.hitboxes.lineWidth==5.f,"maximum line width");
    click("trajectorySettings");
    click("hitboxSettings");
    check(r.hitboxes.triggers && r.hitboxes.rotated && r.hitboxes.trail &&
          r.hitboxes.length == HitboxOptions::maxLength, "switching panels keeps settings");
    click("deathBoxes");
    check(r.hitboxes.trail && !r.hitboxes.visible(false) && r.hitboxes.visible(true), "death outlines");
    for (int i = 0; i < Studio::themeCount; ++i) {
        click("theme");
        check(rect("Light").Min.y > titleH && rect("Onyx").Max.y < r.bottom && items.contains("Cobalt"),
              "all swatches are on screen");
        click(themes[i].name);
        Recorder prefs;
        prefs.initialize(root, false);
        check(r.theme == i && currentTheme == i && prefs.theme == i && prefs.hitboxes == r.hitboxes &&
              prefs.trajectory == r.trajectory,
              "select theme, restore theme and hitboxes");
    }
    click("theme");
    check(rect("menuOpacity").Min.y > rect("Onyx").Max.y &&
          rect("transparentMenu").Max.y < r.bottom, "appearance controls fit beneath swatches");
    click("menuOpacity");
    check(r.transparentMenu && r.menuOpacity==63, "dragging opacity enables transparency");
    Recorder effects;
    effects.initialize(root,false);
    check(effects.transparentMenu && effects.menuOpacity==63,
          "persist menu effects separately from hints");
    click("transparentMenu");
    check(!r.transparentMenu && !items.contains("blurMenu"),"opaque mode without blur");
    click("resetAppearance");
    check(!r.transparentMenu && r.theme==0 && r.hitboxes.enabled,"reset only theme");
    click("close");
    click("Render");
    checkTimeline();
    check(rect("Keyframes").Max.y < r.bottom && rect("fastStart").Max.y < r.bottom,
          "render options clear the timeline");
    check(r.page == Recorder::Page::Render && !items.contains("hitboxes") &&
          !items.contains("checkFiles") && items.contains("ffmpegFiles") && items.contains("startRender"), "render page");
    r.video.deps = {{{"ffmpeg.exe",true},{"avcodec-62.dll",false}}};
    click("startRender");
    check(!r.video.start, "missing dependency blocks render");
    click("ffmpegFiles");
    check(items.contains("checkFiles"), "FFmpeg checklist dropdown");
    r.video.rescan = false;
    click("checkFiles");
    check(r.video.rescan, "rescan request");
    click("close");
    r.video.deps.files.back().present = true;
    r.play();
    r.paused=true;
    frame();
    click("startRender");
    check(r.video.start && r.phase==Studio::Playing, "paused playback may hand over to render");
    r.video.start=false;
    r.stop();
    check(r.begin(),"record before render");
    frame();
    click("startRender");
    check(!r.video.start && r.phase==Studio::Recording,"never discard an unfinished recording");
    r.cancel();
    frame();
    click("Resolution");
    strcpy_s(r.renderDraft[0], "1025");
    strcpy_s(r.renderDraft[1], "720");
    click("applyValue");
    check(r.popupOpen && r.video.options.width() == 1920, "odd resolution rejected");
    strcpy_s(r.renderDraft[0], "1024");
    click("applyValue");
    check(!r.popupOpen && r.video.options.width() == 1024 && r.video.options.height == 720, "custom resolution");
    click("Frame rate");
    click("##customValue");
    io.AddInputCharactersUTF8("75");
    frame();
    click("applyValue");
    check(r.video.options.fps == 75, "custom frame rate");
    click("Scaling");
    click("Fill and crop");
    click("Rate control");
    click("Bitrate");
    click("Bitrate");
    click("50 Mbps");
    click("fastStart");
    click("Finish at");
    strcpy_s(r.renderDraft[0], "7");
    click("applyTime");
    check(r.video.options.end == trbot::video::Tail && r.video.options.tailSeconds == 7, "custom tail");
    check(!items.contains("renderMore"),"render extras are inline");
    auto optionsPos = rect("Frame rate").GetCenter();
    io.AddMousePosEvent(optionsPos.x,optionsPos.y);
    frame();
    io.AddMouseWheelEvent(0,-4);
    frame();
    frame();
    auto firstY=rect("Frame rate").GetCenter().y;
    check(firstY<optionsPos.y && firstY>optionsPos.y-130, "scroll starts smoothly");
    for (int i=0;i<30;++i) frame();
    check(!items.contains("Frame rate") || rect("Frame rate").GetCenter().y<firstY, "scroll settles");
    check(rect("includeAudio").Max.y < r.bottom && rect("includeAudio").Min.y>titleH+60,"audio controls visible");
    click("includeAudio");
    click("audioSource");
    check(r.takePicker()==Recorder::Picker::Audio,"select local sound");
    r.finishPicker(Recorder::Picker::Audio,{root/"test track.wav"});
    frame();
    r.video.options.audioKbps=224;
    r.video.options.delayMs=-325;
    r.video.options.maxMbps=64;
    click("##arguments");
    io.AddInputCharactersUTF8("-i other.mp4");
    frame();
    check(!r.argumentError.empty() && r.video.options.arguments.empty(),"reject other input in output options");
    click("clearArguments");
    click("##arguments");
    io.AddInputCharactersUTF8("-metadata \"title=Sample project\" -bf 2");
    frame();
    check(!r.video.options.arguments.empty() && r.argumentError.empty(),"custom arguments inline");
    check(r.video.options.audio && r.video.options.audioKbps==224 && !r.video.options.audioFile.empty(),"audio applied");
    click("renderProfiles");
    strcpy_s(r.profileName,"Test recording");
    frame();
    click("storeProfile");
    Recorder settings;
    settings.initialize(root,false);
    check(settings.video.profiles.size()==1 && settings.video.profiles[0].name=="Test recording" &&
          settings.video.profiles[0].options==r.video.options &&
          settings.video.options==r.video.options,"persist preset and quoted FFmpeg arguments");
    r.video.options = {};
    click("renderProfiles");
    click("profile");
    click("loadProfile");
    check(r.video.options==settings.video.options,"load preset");
    click("renderProfiles");
    click("profile");
    click("removeProfile");
    check(r.video.profiles.size()==1, "confirm before preset deletion");
    click("removeProfile");
    click("dismiss");
    check(r.video.profiles.empty(), "delete preset");
    click("startRender");
    check(r.video.start, "request render with a loaded macro");
    r.video.start = false;
    r.video.phase = trbot::video::Phase::Rendering;
    click("Record");
    check(r.page == Recorder::Page::Render, "cannot change inputs during render");
    checkTimeline();
    const auto oldTime = r.time;
    click("track");
    check(r.time == oldTime && !items.contains("recordP1"), "export locks seeking and recording");
    click("startRender");
    check(r.video.stop, "stop render");
    r.video.phase = trbot::video::Phase::Saved;
    r.video.filename = "example.mp4";
    r.video.progress = 1.;
    frame();
    click("revealVideo");
    check(rect("revealVideo").Max.y < r.bottom, "saved file actions clear the timeline");
    check(r.video.revealFile && !r.video.openFolder, "request file selection separately from folder");
    r.video.phase = trbot::video::Phase::Idle;
    frame();
    click("Tools");
    check(!items.contains("View CPS") && !items.contains("Rescan folders"),"tools is reserved");
    click("Keybinds");
    checkTimeline();
    check(r.frameKeys.find(VK_RMENU) == FrameKeys::Menu && r.frameKeys.find(VK_LMENU) < 0,
          "only Right Alt opens the menu by default");
    click("Toggle menu");
    r.assignKey(VK_BACK);
    check(r.binding == FrameKeys::Menu, "cannot unbind menu");
    r.assignKey(VK_F8);
    check(r.frameKeys.codes[FrameKeys::Menu] == VK_F8, "assign a different menu key");
    click("Step forward");
    check(r.binding == FrameKeys::Forward, "select binding");
    r.assignKey('B');
    check(r.binding == FrameKeys::Forward && !r.bindError.empty(), "duplicate rejected");
    r.assignKey('G');
    check(r.frameKeys.find('G') == FrameKeys::Forward && r.frameKeys.find('C') < 0, "custom forward key");
    Recorder copy;
    copy.initialize(root, false);
    check(copy.video.options.height == 720 && copy.video.options.width() == 1024 && copy.video.options.fps == 75 &&
          copy.video.options.control == trbot::video::TargetBitrate && copy.video.options.mbps == 50 &&
          copy.video.options.scale == trbot::video::Crop && copy.video.options.fastStart &&
          copy.frameKeys.codes == r.frameKeys.codes && copy.timingOptions.exhaustive() &&
          copy.hitboxes == r.hitboxes && copy.rows.empty(), "persist settings before loading library");
    click("resetKeys");
    check(r.frameKeys.codes == FrameKeys{}.codes && r.hitboxes.enabled, "reset only bindings");
    click("Settings");
    check(r.page == Recorder::Page::Settings && items.contains("pause") && items.contains("autoClose"),
          "Settings opens from the right half of the shared control");
    checkTimeline();
    check(rect("centerWindow").Max.y < r.bottom && rect("scanRetries").Max.y < r.bottom,
          "all settings stay above the timeline");
    check(rect("tipLocation").Max.x < rect("tipOpacity").Min.x &&
          rect("tipOpacity").Max.x < rect("showTooltips").Min.x, "tooltip controls are separate");
    click("tipOpacity");
    check(r.tooltipOpacity==60 && tipLeft==0 && tipTop==r.height && tipBottom==r.height+titleH &&
          firstLetter>=15 && firstLetter<21 && tipAlpha==153,"bottom hint bar has one left-aligned line and live opacity");
    click("tipLocation");
    click("By cursor");
    click("tipOpacity");
    check(tipBottom>0 && tipBottom<r.height && tipAlpha==153,"optional tooltip beside cursor");
    click("showTooltips");
    click("tipOpacity");
    check(!r.showTooltips && !tipBottom, "disabled tips including the opacity preview");
    Recorder savedHints;
    savedHints.initialize(root,false);
    check(!savedHints.showTooltips && !savedHints.tooltipsBelow && savedHints.tooltipOpacity == 60,
          "persist all three tooltip preferences");
    click("showTooltips");
    click("lockWindow");
    click("autoClose");
    click("scaleMenu");
    io.AddMousePosEvent(5,5);
    frame();
    check(r.popupOpen && items.contains("125%"), "disabled auto-close keeps distant panel open");
    click("125%");
    click("fastSeek");
    click("scanRetries");
    click("diagnosticTab");
    check(rect("saveReport").Max.y < r.bottom && rect("showReport").Max.y < r.bottom,
          "report controls clear the timeline");
    click("enableLogs");
    click("frameProfiler");
    click("updateProfiler");
    r.presented(5.);
    r.presented(5.01);
    r.updateProfile.add(1.25f);
    frame();
    check(r.frameProfile.count == 1 && std::abs(r.frameProfile.average()-10.f) < .001f &&
          r.updateProfile.peak() == 1.25f, "profiler samples");
    Recorder preferences;
    preferences.initialize(root,false);
    check(preferences.logging && preferences.frameProfile.enabled && preferences.updateProfile.enabled &&
          preferences.lockWindow && !preferences.autoClosePanels && preferences.menuScale == 125 &&
          preferences.fastSeek && preferences.scanOffsets, "window, diagnostic and experimental preferences persist");
    strcpy_s(r.reportNotes, "Testing reports");
    click("saveReport");
    check(fs::is_regular_file(r.lastReport), "local report created");
    std::ifstream report(r.lastReport);
    string body((std::istreambuf_iterator<char>(report)), {});
    report.close();
    check(body.find("Testing reports") != string::npos && body.find(utf8(root)) == string::npos &&
          body.find("Sample") == string::npos, "report includes user notes without macro names or paths");
    click("showReport");
    check(r.showReport, "report selection requested");
    click("clearProfiles");
    check(!r.updateProfile.count && !r.frameProfile.count, "clear profiler history");
    click("resetSettings");
    click("Window");
    click("cancelDlg");
    check(r.menuScale == 125, "cancel reset");
    click("resetSettings");
    click("Window");
    click("confirmDlg");
    check(r.compactMenu && !r.lockWindow && r.autoClosePanels && r.menuScale == 100 && r.logging && r.scanOffsets &&
          r.video.options.height == 720 && r.centerRequested && r.showTooltips && r.tooltipsBelow &&
          r.tooltipOpacity == 100, "reset only window");
    click("resetSettings");
    click("All settings");
    click("confirmDlg");
    check(!r.scanOffsets && !r.logging && !r.frameProfile.enabled && r.video.options.height == 1080 &&
          fs::is_regular_file(r.lastReport) && r.row(original), "full reset retains files");
    click("Record");
    check(r.page == Recorder::Page::Recorder && r.loaded != 0, "return to recorder");
    using Pick = Recorder::Picker;
    const auto folder = root / "registrations";
    const auto manual = root / "individual";
    fs::create_directory(folder);
    fs::create_directory(manual);
    check(r.writeFile(folder / "Folder.txt", data, 240, false), "prepare folder");
    check(r.writeFile(manual / "One.txt", data, 240, false), "prepare a session file");
    check(r.writeFile(manual / "Two.slc", data, 240, false), "prepare a second session file");
    click("folders");
    click("add");
    click("pick");
    check(r.takePicker() == Pick::Folder && r.takePicker() == Pick::None &&
          !r.requestPicker(Pick::OpenMacro), "one picker request, no queued re-entry");
    click("pick");
    check(r.takePicker() == Pick::None, "ignore a second browse click while the picker is open");
    r.finishPicker(Pick::Folder, {folder});
    for (int i=0; i<10; ++i) {
        frame();
        check(r.takePicker() == Pick::None && string(r.path) == utf8(folder), "keep folder path without reopening");
    }
    click("pick");
    check(r.takePicker() == Pick::Folder, "explicit second browse");
    r.finishPicker(Pick::Folder, {});
    frame();
    check(string(r.path) == utf8(folder) && r.takePicker() == Pick::None, "cancel keeps the previous path");
    click("apply");
    check(r.sourceView == Recorder::Overview && r.sources.size() == 2, "register folder once");
    const auto librarySize = r.visible.size();
    const auto loadedBefore = r.loaded;
    r.play();
    click("addFiles");
    check(r.takePicker() == Pick::AddFiles && !r.popupOpen, "Add files in Sources");
    r.finishPicker(Pick::AddFiles, {manual / "One.txt", manual / "Two.slc", manual / "One.txt"});
    frame();
    check(r.loaded == loadedBefore && r.phase == Studio::Playing && r.sessionFiles && r.visible.size() == 2,
          "session selection preserves playback and ignores duplicates");
    r.stop();
    click("sessionAdd");
    check(r.takePicker() == Pick::AddFiles, "Add files directly from Session");
    r.finishPicker(Pick::AddFiles, {});
    frame();
    check(r.visible.size() == 2 && r.takePicker() == Pick::None, "cancel file picking");
    click("macroLibrary");
    check(!r.sessionFiles && r.visible.size() == librarySize, "folder tab excludes manual files");
    click("sessionFiles");
    check(r.sessionFiles && r.visible.size() == 2, "session tab excludes folder files");
    click("load");
    const int manualId = r.loaded;
    check(r.source(r.row(manualId)->source)->temporary, "load manual file");
    click("Edit");
    check(r.editorId == manualId && r.editorDrafts.at(manualId).inputs == data, "edit manual file");
    click("Record");
    click("item", 1);
    check(items.contains("Save to TRBot") && items.contains("Remove from session...") &&
          !items.contains("Delete...") && !items.contains("Rename..."), "safe session context menu");
    click("Save to TRBot");
    check(!r.sessionFiles && r.visible.size() == librarySize+1 && r.row(r.selected)->source == Studio::local,
          "keep in local library");
    click("sessionFiles");
    click("item", 1);
    click("Convert...");
    click("confirmDlg");
    check(!r.sessionFiles && r.visible.size() == librarySize+2 && r.row(r.selected)->source == Studio::local,
          "convert a session file to local library");
    click("sessionFiles");
    click("item", 1);
    click("Remove from session...");
    click("confirmDlg");
    check(r.visible.size() == 1 && fs::exists(manual / "One.txt") && fs::exists(manual / "Two.slc"),
          "session removal leaves files on disk");
    r.persist();
    Recorder restarted;
    restarted.initialize(root);
    check(!restarted.sessionFiles && restarted.sources.size() == 2 && restarted.rows.size() == librarySize+2,
          "restart only restores permanent folders, copies and conversions");
    DestroyContext(context);
    std::cout << "TRBot UI passed at " << viewport.x << " x " << viewport.y << '\n';
}

int main() {
    Recorder::Draft draft;
    draft.inputs = {{0,true,false},{99,true,false},{100,true,false},{110,true,true},{111,true,true,2}};
    draft.countClicks(100,{1});
    check(draft.peak[0] == 2 && draft.peak[1] == 2 && draft.breaks.size()==2 && draft.breaks[0].hits==2 && draft.breaks[0].index==1, "one second rolling window");
    draft.buildText(100);
    auto orig = draft.inputs;
    check(draft.readText(100,true) && draft.inputs==orig, "text keeps SLC button data");
    draft.text = "100\n9 0 1\n8 1 1\n";
    check(!draft.readText(100,true) && draft.inputs==orig,"bad text keeps last valid draft");
    draft.shift = -105;
    draft.shiftPlayer = 2;
    draft.index = 3;
    check(draft.offsetInputs() && draft.inputs[1].frame==5 && draft.inputs[2].button==2 &&
          draft.inputs[3].frame==99 && draft.index==1, "single lane offset stable selection");
    draft.select(1);
    draft.select(2,true);
    draft.shiftPlayer = 3;
    draft.shift = 20;
    check(draft.offsetInputs() && draft.inputs[0].frame==0 && draft.inputs[1].frame==25 &&
        draft.inputs[2].frame==26 && draft.inputs[3].frame==99 && draft.selectionSize()==2,
        "range offset does not move unselected inputs");
    draft.textSelection=true;
    draft.buildText(100);
    check(draft.text=="25 1 1\n26 1 1 2\n","only selected rows, no TPS header");
    draft.text="25 1 1\n30 1 1 2\n";
    check(draft.readText(100,true) && draft.inputs[2].frame==30 && draft.inputs[2].button==2 &&
          draft.inputs[3].frame==99 && draft.selectionSize()==2, "text edits only selected inputs");
    draft.text="125 1 1\n";
    check(!draft.readText(100,true) && draft.inputs[2].frame==30, "text preserves adjacent inputs");
    check(trbot::worldLineWidth(2,1.25f)*1.25f == 2 && trbot::worldLineWidth(2,8)*8==2,"constant pixel width");

    for (auto screen : {ImVec2{720,432}, ImVec2{1280,720}, ImVec2{1920,1080}}) {
        for (bool full : {false,true}) for (bool compact : {false,true}) {
            auto l = menuLayout(screen,compact,full,125,true);
            check(l.size.y>=450+footerH+titleH && l.maxOrigin.y>=0 &&
                  l.maxOrigin.y+l.size.y*l.scale<=screen.y+.01f,
                  "below-menu tips still fit after scaling, dragging and maximizing");
        }
    }
    auto scaledWindow = menuLayout({2560,1440}, false, false, 150);
    check(scaledWindow.scale == 1.5f && scaledWindow.size.x == 1060, "window scale");
    auto tip = besideCursor({200,150}, {160,50}, {900,540});
    auto edge = besideCursor({870,532}, {160,50}, {900,540});
    check(tip.x > 200 && tip.y == 125 && edge.x + 160 < 870 && edge.y + 50 < 540,
          "macro tooltip stays beside the pointer and on screen");
    auto normal = menuLayout({1920,1080}, false, false);
    auto compactLayout = menuLayout({1920,1080}, true, false);
    auto large = menuLayout({1920,1080}, true, true);
    auto scaled = menuLayout({720,432}, true, false);
    check(normal.size.x == 1060 && normal.size.y == 738 && normal.scale == 1 &&
          compactLayout.size.x == 900 && compactLayout.size.y == 596 && compactLayout.scale == 1 &&
          large.size.x == 1920 && large.size.y == 1080 && scaled.scale == 432.f/596,
          "menu size presets, maximize and small game windows");
    auto root = fs::temp_directory_path() / ("TRBot-ImGui-" + std::to_string(GetCurrentProcessId()));
    check(fs::create_directory(root), "test directory");
    Recorder recovered;
    recovered.directory = root/"missing-settings";
    recovered.timelineHidden = true;
    recovered.persist();
    Recorder verify;
    verify.initialize(recovered.directory,false);
    check(verify.timelineHidden,"create a missing preferences directory and reload studio.ini");
    test({1060,704}, root / "regular");
    test({900,562}, root / "compact");
    fs::remove_all(root);
}
