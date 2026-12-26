#include "recorder.hpp"
#include <charconv>

namespace trbot::ui {
namespace {
using Values = std::initializer_list<std::pair<int, const char*>>;

string selectedName(int value, Values entries) {
    for (auto [id, text] : entries) if (value == id) return text;
    return {};
}

void ffmpegFiles(Recorder& p, float x) {
    auto& v = p.video;
    const bool ready = v.deps.ready();
    const auto color = ready ? teal : red;
    const float top = titleH + 14;
    if (button("ffmpegFiles", x, top, 104, controlH, "", None,
               mix(surface, color, .12f), ink)) {
        v.rescan = true;
        OpenPopup("ffmpegStatus");
    }
    GetWindowDrawList()->AddCircleFilled({x+13,top+controlH/2},4,color);
    label(x+25,top+8,"FFmpeg",15,ink,true);
    icon(Down,x+90,top+16,muted);
    hint(ready ? "FFmpeg files ready" : "Check missing FFmpeg files");
    constexpr float w = 322, row = 32;
    const auto count = v.deps.files.size();
    float h = count > 1 ? 64 + count*row : 162;
    const float left = std::max(navW + 8, x + 52 - w/2);
    const float y0 = popupY(top+controlH+gap,h);
    SetNextWindowPos({left,y0});
    SetNextWindowSize({w, h});
    if (!BeginPopup("ffmpegStatus", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) return;
    shadow(y0>=top+controlH ? x+52 : 0);
    auto a = GetWindowPos();
    const float l = a.x + 14, r = a.x + w - 14;
    label(l, a.y + 14, "FFmpeg files", 18, ink, true);
    if (button("checkFiles", r-137, a.y+9, 104, smallH, "Rescan", Rescan)) v.rescan = true;
    if (button("close", r-24, a.y+11, 24, 24, "", Close, panel, muted)) CloseCurrentPopup();
    stroke(l, a.y+46, r, a.y+46);
    float y = a.y + 68;
    for (const auto& file : v.deps.files) {
        const auto c = file.present ? teal : red;
        GetWindowDrawList()->AddCircleFilled({l+4, y}, 3.5f, c);
        label(l+17, y-8, file.name, 15, ink, true, w-130);
        rightLabel(r, y-8, file.present ? "Ready" : "Missing", 14, c, true);
        y += row;
    }
    if (count <= 1) {
        string info = !v.deps.error.empty() ? v.deps.error : ready ?
            "No extra FFmpeg DLLs required." : "Place ffmpeg.exe next to GeometryDash.exe.";
        SetCursorScreenPos({l, a.y + 94});
        PushStyleColor(ImGuiCol_Text, ready ? muted : red);
        PushTextWrapPos(w - 14);
        TextUnformatted(info.c_str());
        PopTextWrapPos();
        PopStyleColor();
    }
    endFlyout();
}

void renderStatus(Recorder& p, float left, float right, float y, float height) {
    auto& v = p.video;
    const bool compact = height < 128;
    box(navW,y,right+inset-navW,height,menuAlpha == 255 ? panel : alpha(panel,menuAlpha/2));
    stroke(navW, y, right+inset, y);
    const bool saved = v.phase == video::Phase::Saved && !v.filename.empty();
    string status = v.status(), detail = v.detail;
    bool warning = v.phase == video::Phase::Failed;
    if (v.phase == video::Phase::Armed) detail = v.paused ? "Resume the level to start." : "Enter a level to start.";
    else if (v.phase == video::Phase::Preparing) detail = "Checking the encoder…";
    else if (v.phase == video::Phase::Rendering) detail = v.paused ? "Resume the level to continue." :
        v.options.end == video::Level ? "Rendering to the end of the level." :
        v.options.end == video::Duration ? "Rendering " + std::to_string(v.options.durationSeconds) + " seconds." :
        v.options.end == video::Tail ? "Rendering through the last input and the extra time." : "Rendering to the last input.";
    else if (v.phase == video::Phase::Finishing) detail = "Writing the last frames…";
    else if (!p.argumentError.empty()) {
        warning = true;
        status = "Check FFmpeg";
        detail = p.argumentError;
    } else if (!v.options.error().empty()) {
        warning = true;
        status = "Check settings";
        detail = v.options.error();
    } else if (!v.deps.ready()) {
        status = "Check FFmpeg";
        detail = !v.deps.error.empty() ? v.deps.error : "Open FFmpeg to see missing files. Place them next to GeometryDash.exe.";
        warning = true;
    } else if (saved && detail.empty()) detail = "Video saved.";
    else if (!warning && detail.empty()) {
        if (p.events.empty() || p.phase == Studio::Recording) {
            status = "Waiting";
            detail = p.events.empty() ? "Load a macro in Record." : "Save or cancel the recording first.";
        } else if (p.phase == Studio::Playing) detail = "Start render stops playback and renders from frame 0.";
        else detail = v.inLevel ? "Rendering restarts the current level from the beginning." :
                                    "Start render, then enter the level for this macro.";
    }
    const auto color = warning ? red : v.busy() ? blue : teal;
    if (v.frames || v.capturing()) status += "   " + std::to_string(int(v.progress * 100)) + "%";
    const float cy = y+(compact ? 17 : 23), barY = y+(compact ? 32 : 42);
    const float pathY = y+height-(compact ? 23 : 29);
    GetWindowDrawList()->AddCircleFilled({left+5, cy}, 4, color);
    label(left+18, cy-9, status, 18, ink, true);
    float detailEnd = right;
    if (v.frames || v.capturing()) {
        char speed[32];
        snprintf(speed, sizeof speed, "%.2f×", v.speed);
        const auto info = v.codec + "   " + number(int(v.frames)) + " frames   " +
                          clockText(double(v.frames) / v.outputFPS) + "   " + speed;
        rightLabel(right,cy-8,info,16,color,true);
        detailEnd -= widthOf(info,16,true)+16;
    }
    const float w = right-left;
    box(left, barY, w, 6, line, 3);
    if (v.phase == video::Phase::Preparing || v.phase == video::Phase::Armed) {
        float t = float(.5 - .5 * std::cos(GetTime()*3));
        box(left + t*w*.82f, barY, w*.18f, 6, blue, 3);
    } else if (v.progress > 0) box(left, barY, w*float(v.progress), 6, color, 3);
    const float detailX = compact ? left+36+widthOf(status,18,true) : left;
    const float roomForDetail = compact ? detailEnd-detailX : w;
    label(detailX, compact ? cy-7 : y+57, detail, 15, warning ? red : compact ? muted : ink, false, roomForDetail);
    if (compact && IsWindowHovered() && IsMouseHoveringRect({detailX,y},{detailEnd,barY}) &&
        widthOf(detail,15)>roomForDetail) tooltip(detail);

    auto output = p.directory / "renders";
    if (saved) {
        output /= toWide(v.filename);
        if (button("revealVideo", right-157, pathY-16, 157, controlH, "Show in folder", Folder, selectedBg, blue))
            v.revealFile = true;
    }
    const string full = utf8(output);
    string path = full;
    const float room = w - 27 - (saved ? 167 : 0);
    if (widthOf(path,14) > room)
        path = saved ? "…\\renders\\" + v.filename : "…\\" + utf8(p.directory.filename() / "renders");
    icon(Folder, left+8, pathY, muted);
    label(left+25, pathY-7, path, 14, muted, false, room);
    if (path != full && IsWindowHovered() && IsMouseHoveringRect({left,pathY-16},{left+room+25,pathY+16}))
        tooltip(full);
}

bool numberInput(const char* id, char (&draft)[12], float x, float y, float w, int& value) {
    SetCursorScreenPos({x,y});
    SetNextItemWidth(w);
    bool enter = InputText(id, draft, sizeof draft, ImGuiInputTextFlags_CharsDecimal |
                          ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const char* end = draft + std::strlen(draft);
    auto result = std::from_chars(draft, end, value);
    if (result.ptr != end || result.ec != std::errc{}) value = -1;
    return enter;
}

enum class Extra { None, Size, Number, Endpoint };

struct OptionsPanel {
    Recorder& p;
    float left, right, top, pitch;
    void choice(int row, const char* title, int& value, Values list, string current = {},
                Extra extra = Extra::None, int min = 0, int max = 0, const char* description = "") {
        auto& opt = p.video.options;
        const float y = std::floor(top + (row + .5f) * pitch);
        const float field = std::min(190.f, std::floor((right-left)*.53f));
        if (row) divider(left,right,top+row*pitch);
        label(left+13, y-8, title, 16, ink, true);
        if (current.empty()) current = selectedName(value, list);
        PushID(title);
        const float h = pitch < 42 ? smallH : controlH;
        if (button(title, right-field-11, y-h/2, field, h, current,
                   None, surface, ink, true, !p.video.busy())) {
            auto init = [&](int i, int n) { snprintf(p.renderDraft[i], sizeof p.renderDraft[i], "%d", n); };
            init(0, extra == Extra::Size ? opt.width() : extra == Extra::Endpoint ? opt.tailSeconds : value);
            init(1, extra == Extra::Endpoint ? opt.durationSeconds : opt.height);
            OpenPopup("choices");
        }
        const float pw = extra == Extra::None ? field + 10 : 278;
        const float ph = 18 + list.size()*31 + (extra == Extra::None ? 0 : extra == Extra::Endpoint ? 97 : 74);
        const bool below = y + 24 + ph <= screenBottom() - 6;
        SetNextWindowPos({right - pw - 11, popupY(below ? y+24 : y-ph-24,ph)});
        SetNextWindowSize({pw, ph});
        if (BeginPopup("choices", ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove)) {
            shadow(below ? right-field/2-11 : 0);
            auto pos = GetWindowPos();
            float py = pos.y + 10, x = pos.x + 12;
            auto apply = [&] {
                if (opt.control == video::TargetBitrate && opt.maxMbps && opt.maxMbps < opt.mbps)
                    opt.maxMbps = opt.mbps;
                p.persist();
                CloseCurrentPopup();
            };
            for (auto [id, text] : list) {
                SetCursorScreenPos({x, py});
                const bool selected = value == id && (extra != Extra::Size || opt.width() == id * 16/9);
                if (Selectable(text, selected, ImGuiSelectableFlags_NoAutoClosePopups, {pw-24,27})) {
                    value = id;
                    if (extra == Extra::Size) opt.customWidth = 0;
                    apply();
                }
                py += 31;
            }
            if (extra != Extra::None) {
                stroke(x,py+1,x+pw-24,py+1);
                py += 10;
                if (extra == Extra::Endpoint) {
                    for (int i = 0; i < 2; ++i) {
                        PushID(i);
                        int n = 0;
                        label(x,py+6,i ? "Duration (s)" : "Extra time (s)",15,ink,true);
                        bool enter = numberInput("##seconds",p.renderDraft[i],x+111,py,70,n);
                        const bool valid = n > 0 && n <= (i ? 86400 : 600);
                        if ((button("applyTime",x+189,py,65,smallH,"Apply",None,blue,onAccent,false,valid) || enter) && valid) {
                            if (i) { opt.durationSeconds = n; value = video::Duration; }
                            else { opt.tailSeconds = n; value = video::Tail; }
                            apply();
                        }
                        hint(i ? "Stop after 1–86400 seconds of video." : "Add 1–600 seconds after the last input.");
                        PopID();
                        py += 37;
                    }
                } else {
                    int n = -1, h = -1;
                    const bool size = extra == Extra::Size;
                    bool enter = numberInput("##customValue", p.renderDraft[0],x,py,size ? 76.f : 173.f,n);
                    if (size) {
                        label(x+81,py+6,"×",15,muted,true);
                        enter |= numberInput("##customHeight",p.renderDraft[1],x+98,py,75,h);
                    }
                    const bool valid = size ? video::Options::validSize(n,h) : n >= min && n <= max;
                    if ((button("applyValue",x+181,py,73,smallH,"Apply",None,blue,onAccent,false,valid) || enter) && valid) {
                        if (size) { opt.customWidth = n; opt.height = h; }
                        else value = n;
                        apply();
                    }
                    label(x,py+36,description,13,valid ? muted : red,false,pw-24);
                }
            }
            endFlyout();
        }
        PopID();
    }
};
}

void Recorder::renderPage() {
    auto& v = video;
    auto& opt = v.options;
    const bool busy = v.busy();
    const float x = navW + inset, right = width - inset;
    const float mid = std::floor((width + navW) / 2);
    const float l = mid + inset, end = mid - inset;
    const bool compact = bottom < 500;
    const float statusH = compact ? 84.f : 115.f, footerY = bottom - statusH;
    const float topY = titleH+14;
    if (button("renderProfiles",x+87,topY,96,controlH,"Presets",None,soft,ink,true,!busy)) {
        deleteProfile = false;
        profileName[0] = 0;
        OpenPopup("videoProfiles");
    }
    renderProfiles(x+87,topY+controlH+gap);
    ffmpegFiles(*this,right-421);
    if (button("rendersFolder", right - 309, titleH + 14, 147, controlH, "Open folder", Folder))
        v.openFolder = true;
    if (button("startRender", right - 152, titleH + 14, 152, controlH,
               busy ? (v.phase == video::Phase::Armed ? "Cancel" : "Stop render") : "Start render",
               busy ? Stop : Film, busy ? red : blue, onAccent, false,
               busy ? v.phase != video::Phase::Finishing :
                      canRender() && argumentError.empty() && activePicker == Picker::None)) {
        if (busy) v.stop = true;
        else { v.start = true; persist(); }
    }
    const float start = titleH+60, pitch = compact ? 39.f : 48.f, room=pitch*5;
    const float content = 10+28+room+18+29+pitch*4+16;
    SetCursorScreenPos({navW,start});
    SetNextWindowContentSize({0,content});
    BeginChild("renderSettings",{width-navW,footerY-start},0,ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(36);
    const float top=GetCursorScreenPos().y+10, body=top+28;
    stroke(mid,start,mid,footerY);
    label(x, top, "Video", 18, ink, true);
    rightLabel(end, top+2, opt.audio ? "MP4  ·  AAC" : "MP4  ·  Silent", 15, muted);
    label(l, top, "Encoding", 18, ink, true);
    rightLabel(right, top+2, "H.264", 15, muted);
    card(x,end,body,room);
    card(l,right,body,room);
    OptionsPanel videoPanel{*this,x,end,body,pitch}, encoding{*this,l,right,body,pitch};
    auto str = [](int v){ return std::to_string(v); };
    videoPanel.choice(0, "Resolution", opt.height, {{720,"1280 × 720"},{1080,"1920 × 1080"},
                      {1440,"2560 × 1440"},{2160,"3840 × 2160"}}, str(opt.width()) + " × " + str(opt.height),
                      Extra::Size,0,0,"Even sides 128–4096 · Up to 8.85 MP");
    videoPanel.choice(1, "Frame rate", opt.fps, {{30,"30 FPS"},{60,"60 FPS"},{120,"120 FPS"},{240,"240 FPS"}},
                      str(opt.fps) + " FPS", Extra::Number,1,480,"Custom frame rate · 1–480 FPS");
    videoPanel.choice(2, "Scaling", opt.scale, {{video::Fit,"Fit"},{video::Crop,"Fill and crop"},{video::Stretch,"Stretch"}});
    string finish;
    if (opt.end == video::Tail) finish = "Last input + " + str(opt.tailSeconds) + "s";
    if (opt.end == video::Duration) finish = str(opt.durationSeconds) + "s duration";
    videoPanel.choice(3, "Finish at", opt.end, {{video::Level,"Level end"},{video::LastInput,"Last input"}},
                      finish, Extra::Endpoint);
    float y = std::floor(body + pitch*4);
    divider(x,end,y);
    if (optionSwitch("fastStart","Fast start",x+13,end-13,y+pitch/2,opt.fastStart,!busy)) {
        opt.fastStart = !opt.fastStart;
        persist();
    }
    hint("Move MP4 metadata to the front for streaming. Adds a final file pass.");
    encoding.choice(0, "Encoder", opt.encoder, {{video::Auto,"Auto"},{video::Nvidia,"NVIDIA NVENC"},{video::Cpu,"CPU · x264"}});
    encoding.choice(1, "Preset", opt.preset, {{video::Fastest,"Fastest"},{video::Balanced,"Balanced"},{video::Quality,"Quality"}});
    encoding.choice(2, "Rate control", opt.control, {{video::ConstantQuality,"Quality"},{video::TargetBitrate,"Bitrate"}});
    if (opt.control == video::TargetBitrate)
        encoding.choice(3,"Bitrate",opt.mbps,{{8,"8 Mbps"},{16,"16 Mbps"},{24,"24 Mbps"},{50,"50 Mbps"}},
                        str(opt.mbps)+" Mbps",Extra::Number,1,500,"Target bitrate · 1–500 Mbps");
    else
        encoding.choice(3,"Quality",opt.qp,{{16,"Very high · 16"},{20,"High · 20"},{24,"Standard · 24"}},
                        str(opt.qp) + (opt.encoder == video::Nvidia ? " QP" : opt.encoder == video::Cpu ? " CRF" : " QP / CRF"),
                        Extra::Number,1,51,"1–51 · Lower gives higher quality");
    encoding.choice(4, "Keyframes",opt.keyframeSeconds,{{0,"Auto"},{1,"Every 1s"},{2,"Every 2s"},{5,"Every 5s"}},
                    opt.keyframeSeconds ? "Every " + str(opt.keyframeSeconds) + "s" : "Auto",
                    Extra::Number,0,60,"Interval · 1–60 seconds or 0 for auto");
    renderExtras(x,end,l,right,body+room+18,pitch);
    EndChild();
    renderStatus(*this, x, right, footerY, statusH);
}
}
