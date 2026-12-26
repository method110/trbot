#include "recorder.hpp"

namespace trbot::ui {
namespace {
void bookmarkControls(Recorder& p, float x, float y, const BookmarkKey& key, int count) {
    button("addBookmark",x,y,34,smallH,"",BookmarkAdd,selectedBg,blue,false,p.canBookmark());
    if (IsItemActivated() && p.canBookmark()) p.request = Studio::SaveBookmark;
    hint(key.level.empty() ? "Enter a level to add a bookmark." :
         p.loaded && p.phase == Studio::Idle ? "Play the loaded macro to bookmark a frame." :
         "Bookmark this moment for the current game session.");
    if (button("bookmarks",x+38,y,50,smallH,std::to_string(count),None,surface,count ? ink : muted,true))
        OpenPopup("sessionBookmarks");
    hint("Jump to a bookmark or remove it.");
    constexpr float w = 366, row = 36;
    const float h = count ? 78 + row * std::min(count,6) : 94;
    SetNextWindowPos({x + 44 - w/2, popupY(y-h-8,h)});
    SetNextWindowSize({w,h});
    if (!BeginPopup("sessionBookmarks",ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) return;
    shadow();
    const auto pos = GetWindowPos();
    const float left = pos.x+14, right = pos.x+w-14;
    label(left,pos.y+13,"Bookmarks",18,ink,true);
    rightLabel(right-34,pos.y+15,"Session only",14,muted,true);
    if (button("closeBookmarks",right-23,pos.y+10,24,24,"",Close,panel,muted)) CloseCurrentPopup();
    stroke(left,pos.y+43,right,pos.y+43);
    if (!count) {
        label(left,pos.y+60,"No bookmarks for this run.",15,muted,true);
    } else {
        label(left,pos.y+51,"TIME",13,muted,true);
        label(left+84,pos.y+51,"FRAME",13,muted,true);
        label(left+164,pos.y+51,"LEVEL",13,muted,true);
        SetCursorScreenPos({left,pos.y+69});
        BeginChild("bookmarkRows",{w-28,h-78},0,ImGuiWindowFlags_NoScrollWithMouse);
        smoothScroll(row);
        int remove = 0, jump = 0;
        const auto start = GetCursorScreenPos();
        int i = 0;
        for (auto& mark : p.bookmarks.entries) {
            if (mark.key != key) continue;
            PushID(mark.id);
            const float top = start.y + row*i++;
            char progress[24];
            std::snprintf(progress,sizeof progress,"%.2f%%",mark.percent);
            label(left,top+10,clockText(double(mark.frame)/key.rate),15,ink,true,80);
            label(left+84,top+10,std::to_string(mark.frame),15,ink,true,76);
            label(left+164,top+10,progress,15,muted,true,62);
            if (button("jumpBookmark",left+229,top+4,58,smallH,mark.state ? "Jump" : "Seek",
                       None,selectedBg,blue,false,!p.waiting && p.request == Studio::NonePending))
                jump = mark.id;
            hint(mark.state ? "Restore the saved level state." : "Replay to this frame to rebuild its snapshot.");
            if (button("removeBookmark",left+294,top+4,26,smallH,"",Close,soft,muted)) remove = mark.id;
            hint("Remove this bookmark.");
            PopID();
        }
        EndChild();
        if (remove) p.bookmarks.remove(remove);
        if (jump && p.jumpToBookmark(jump)) CloseCurrentPopup();
    }
    endFlyout();
}
}

void Recorder::timelineToggle() {
    const float top = bottom-91, cy = top+16;
    if (hit("timelineToggle",9,top,navW-18,32)) {
        timelineHidden = !timelineHidden;
        persist();
    }
    if (IsItemHovered()) box(9,top,navW-18,32,soft,6);
    auto color = IsItemHovered() ? ink : muted;
    box(18,cy-5,10,3,color,1);
    box(23,cy+2,10,3,color,1);
    stroke(28,cy-7,28,cy+7,timelineHidden ? color : blue,1.5f);
    label(38,cy-8,"Timeline",15,color,true);
    float dy = 2-4*timelineProgress;
    stroke(101,cy-dy,105,cy+dy,color,1.5f);
    stroke(105,cy+dy,109,cy-dy,color,1.5f);
    hint(timelineHidden ? "Show the timeline." : "Hide the timeline.");
}

void Recorder::trackButtons(float y) {
    for (int p = 0; p < 2; ++p) {
        float top = y + laneTop + laneGap * p;
        auto color = p ? teal : blue;
        const float cy = top+laneHeight/2;
        label(15, cy-8, p ? "P2" : "P1", 16, color, true);
        if (video.busy()) {
            icon(Play, 55, cy, color);
            label(69, cy-8, "PLAY", 15, color, true);
        } else if (phase == Recording) {
            bool rec = writes(p);
            box(40, top - 1, 76, laneHeight+2, rec ? red : mix(surface, color, .16f), 5);
            icon(rec ? Rec : Play, 55, cy, rec ? onAccent : color);
            label(69, cy-8, rec ? "REC" : "PLAY", 15, rec ? onAccent : color, true);
        } else {
            button(p ? "recordP2" : "recordP1", 40, top - 1, 76, laneHeight+2, "Rec", Rec,
                   dangerBg, red, false, !events.empty() && !recovering, 15);
            Tracks target = p ? P2 : P1;
            if (IsItemHovered())
                previewTracks = target;
            if (IsItemActivated() && begin(FromHere, target))
                showRecorder();
        }
    }
}

void Recorder::footer(Draft *draft) {
    if (height <= bottom) return;
    box(0, bottom, width, height-bottom, backdrop(panel));
    box(0, bottom-1, width, 1, line);
    PushClipRect({0,bottom},{width,height},true);
    BeginDisabled(timelineProgress < 1.f);
    auto &offset = draft ? draft->offset : this->offset;
    auto &span = draft ? draft->span : this->span;
    auto &follow = draft ? draft->follow : this->follow;
    auto &fitLive = draft ? draft->fit : this->fitLive;
    float y = height-footerH, x = navW, end = width - 22, w = end - x;
    float controlsY = y + 4;
    const bool preview = draft && editingLive();
    if (draft) {
        for (int p = 0; p < 2; ++p) {
            float top = y + laneTop + laneGap * p;
            auto color = p ? teal : blue;
            bool selected = !draft->inputs.empty() && draft->inputs[draft->index].p2 == bool(p);
            if (selected)
                box(9, top, navW - 19, laneHeight, mix(surface, color, .13f), 5);
            label(16, top + 2, p ? "Player 2" : "Player 1", 16, color, true);
        }
        if (preview) {
            bool running = phase == Playing && !paused;
            if (button("previewPlay", end - 534, controlsY, 84, smallH,
                       frameAdvance ? "Step" : running ? "Pause" : "Play",
                       frameAdvance ? StepRight : running ? Pause : Play, running && !frameAdvance ? dangerBg : selectedBg,
                         running && !frameAdvance ? red : blue,
                       false, !events.empty(), 16)) {
                if (frameAdvance)
                    step(1);
                else if (running)
                    paused = true;
                else if (phase == Playing) {
                    paused = false;
                    pendingSteps = 0;
                } else
                    play();
            }
        }
        if (button("prevEvent", end - 442, controlsY, 45, smallH, "", StepLeft, surface, ink,
                   false, draft->index > 0))
            draft->select(draft->index - 1);
        if (button("nextEvent", end - 389, controlsY, 45, smallH, "", StepRight, surface, ink,
                   false, draft->index + 1 < int(draft->inputs.size())))
            draft->select(draft->index + 1);
    } else
        trackButtons(y);
    const auto &seq = draft ? draft->inputs : active();
    const int rate = draft ? row(editorId)->rate : this->rate;
    const bool live = !draft && phase == Recording;
    const bool showMarks = !draft && !live && !video.busy();
    const auto key = bookmarkKey();
    int markCount = 0;
    uint64_t lastMark = 0;
    if (showMarks) for (auto& mark : bookmarks.entries) {
        if (mark.key != key) continue;
        ++markCount;
        lastMark = mark.frame;
    }
    const bool manual = markCount && seq.empty();
    const double length = seq.empty() ? 0. : double(seq.back().frame + 1) / rate;
    const double total = live ? std::max(time, length) :
        std::max(length, double(manual ? std::max(lastMark,bookmarks.manualFrame) : lastMark) / rate);
    auto &io = GetIO();
    const bool showPlayback = !draft || (preview && (phase == Playing || frameAdvance));
    const bool seeking = showPlayback && recovering && destination;
    const uint64_t current = manual ? bookmarks.manualFrame :
        showPlayback ? playheadFrame() : seq.empty() ? 0 : seq[draft->index].frame;
    const double position = showPlayback && !seeking && !manual ? time : double(current) / rate;
    const double goal = double(destination) / rate;
    double shown = position;
    if (seeking) {
        int percent = recoveryPercent();
        label(15, y + 10, "Seeking " + std::to_string(percent) + "%", 15, darkBlue, true);
        if (!preview || w >= 835) {
            icon(StepRight, x + 208, y + 18, gold);
            label(x + 224, y + 10, clockText(goal), 16, gold, true, 74);
        }
    } else label(15, y + 11, "TRACKS", 14, muted, true);
    label(x, y + 10, clockText(shown), 16, seeking ? darkBlue : ink, true, 76);
    stroke(x + 78, y + 11, x + 78, y + 25, handle);
    label(x + 92, y + 10, "Frame " + std::to_string(current), 16, ink, true, 107);
    if (live && fromCursor && !seeking)
        label(x + 204, y + 10, "From " + std::to_string(recordStart), 15, muted, true, end - x - 654);
    if (showMarks && !seeking) bookmarkControls(*this,end-540,controlsY,key,markCount);
    if (!draft && button("pause", end - 442, controlsY, 98, smallH, paused ? "Resume" : "Pause",
               paused ? Play : Pause, paused ? selectedBg : surface, paused ? blue : ink, false,
               !video.busy() && phase != Idle && !stopAfterDeath && (!frameAdvance || paused))) {
        paused = !paused;
        pendingSteps = 0;
    }
    auto zoom = [&](double factor, double anchor) {
        fitLive = false;
        double old = span;
        span = std::clamp(span * factor, .125, std::max(600., total));
        offset = std::max(0., offset + (old - span) * anchor);
    };
    bool tracking = !draft && (phase != Idle || manual);
    float z = end - 232;
    if (optionSwitch("follow", "Follow", end - 328, end - 244, controlsY + smallH/2, follow, true, 15)) {
        fitLive = false;
        follow = !follow;
        if (follow)
            offset = std::max(0., position - span * .75);
    }
    hint("Keep the playhead in view");
    double anchor = std::clamp((position - offset) / span, 0., 1.);
    if (button("out", z, controlsY, controlH, smallH, "", Minus, surface, ink))
        zoom(2, anchor);
    hint("Zoom out");
    char scale[40];
    snprintf(scale, sizeof scale, "%.3gs", span);
    label(z + 68 - widthOf(scale, 15, true) / 2, y + 10, scale, 15, muted, true);
    if (button("in", z + 104, controlsY, controlH, smallH, "", Plus, surface, ink))
        zoom(.5, anchor);
    hint("Zoom in");
    if (button("fit", end - 86, controlsY, 86, smallH, "Fit", Expand,
               fitLive ? selectedBg : surface, fitLive ? blue : muted)) {
        fitLive = live || draft;
        span = std::max(.125, total * 1.03);
        offset = 0;
        follow = false;
    }
    hint("Show the full recording");
    if (fitLive)
        span = std::max(.125, total * 1.03);
    constexpr float laneEndY = laneTop+laneGap+laneHeight;
    hit("track", x, y + 34, w, laneEndY-33);
    if (IsItemHovered() && io.MouseWheel != 0) {
        if (io.KeyShift) {
            fitLive = false;
            offset -= span * io.MouseWheel * .12;
            follow = false;
        } else
            zoom(std::pow(1.25, -io.MouseWheel), (io.MousePos.x - x) / w);
    }
    int hoveredMark = 0;
    if (markCount && !seeking && IsItemHovered() && io.MousePos.y < y+laneTop) {
        float distance = 7.f;
        for (auto& mark : bookmarks.entries) {
            if (mark.key != key) continue;
            float delta = std::abs(io.MousePos.x - x - float((double(mark.frame)/rate-offset)/span)*w);
            if (delta < distance) { hoveredMark = mark.id; distance = delta; }
        }
    }
    const auto pinClick = GetID("##bookmarkClick");
    if (IsItemActivated()) {
        GetStateStorage()->SetBool(pinClick,hoveredMark != 0);
        if (hoveredMark) jumpToBookmark(hoveredMark);
    }
    if (IsItemActive() && !GetStateStorage()->GetBool(pinClick) && !video.busy() && !live && !seq.empty()) {
        double seconds = std::clamp(offset + (io.MousePos.x - x) / w * span, 0., total);
        if (draft) {
            float localY = io.MousePos.y - y - laneTop;
            int player = localY < 0 ? -1 : localY >= laneGap ? 1 : 0;
            double nearest = DBL_MAX;
            int next = draft->index;
            for (int i = 0; i < int(seq.size()); ++i) {
                if (player >= 0 && seq[i].p2 != bool(player))
                    continue;
                double distance = std::abs(double(seq[i].frame) - seconds * rate);
                if (distance < nearest) {
                    nearest = distance;
                    next = i;
                }
            }
            if (next != draft->index)
                draft->select(next);
            if (!showPlayback)
                shown = double(seq[next].frame) / rate;
        } else if (IsItemActivated() || io.MouseDelta.x != 0) {
            seek(uint64_t(std::round(seconds * rate)));
            if (phase != Playing) shown = time;
        }
    }
    double extent = std::max(span, total + (live && !fitLive ? span * .25 : 0.));
    double travel = extent - span;
    if (draft && follow && (shown < offset || shown > offset + span))
        offset = std::max(0., shown - span * .5);
    if (follow && tracking && (seeking || (!frameAdvance && !paused)) && (live || !IsItemActive()))
        offset = std::max(0., shown - span * .75);
    offset = std::clamp(offset, 0., travel);
    float thumb = std::clamp(float(w * span / extent), 24.f, w);
    auto thumbX = [&]() { return x + (travel > 0 ? float(offset / travel) * (w - thumb) : 0); };
    hit("scroll", x, y + 95, w, footerH-95);
    if (IsItemActive() && travel > 0 && thumb < w) {
        if (IsItemActivated()) {
            grab = io.MousePos.x - thumbX();
            if (grab < 0 || grab > thumb)
                grab = thumb / 2;
        }
        follow = false;
        offset = travel * std::clamp((io.MousePos.x - x - grab) / (w - thumb), 0., 1.);
    }
    box(x, y + 100, w, 7, line, 4);
    box(thumbX(), y + 99, thumb, 9, IsItemActive() || IsItemHovered() ? blue : handle, 5);
    auto overview = [&](double t) { return x + w * float(std::clamp(t / extent, 0., 1.)); };
    const float marker = overview(shown);
    if (seeking) {
        float target = overview(goal);
        const float origin = overview(double(recoveryStart) / rate);
        if (marker > origin) box(origin, y + 100, marker-origin, 7, alpha(blue, 145), 4);
        stroke(target, y + 98, target, y + 109, gold, 2);
    }
    stroke(marker, y + 98, marker, y + 109, seeking ? darkBlue : live ? red : blue, 2);
    auto X = [&](double t) { return x + float((t - offset) / span) * w; };
    if (markCount) for (auto& mark : bookmarks.entries) {
        if (mark.key != key) continue;
        const float at = overview(double(mark.frame)/rate);
        stroke(at,y+99,at,y+108,mark.state ? teal : muted,1.5f);
    }
    float cut = X(live ? double(recordStart) / rate : position);
    float boundary = std::clamp(cut, x, end);
    for (int p = 0; p < 2; ++p) {
        float a = y + laneTop + laneGap * p;
        box(x, a, w, laneHeight, lane, 4);
        if (live && writes(p) && boundary < end)
            box(boundary, a, end - boundary, laneHeight, dangerBg, 3);
    }
    double raw = span * 95 / w;
    double base = std::pow(10., std::floor(std::log10(raw)));
    double step = base * (raw <= base ? 1 : raw <= 2 * base ? 2 : raw <= 5 * base ? 5 : 10);
    double minor = step / 4;
    for (long long i = static_cast<long long>(std::ceil(offset / minor)); i * minor <= offset + span;
         i++) {
        float a = X(i * minor);
        stroke(a, y + laneTop-1, a, y + laneEndY+1, i % 4 ? alpha(handle, 72) : alpha(handle, 175));
        if (i % 4 == 0) {
            char t[48];
            snprintf(t, sizeof t, "%.*fs", step < .1 ? 2 : step < 1 ? 1 : 0, i * minor);
            if (a + widthOf(t, 14) < width - 3)
                label(a, y + 33, t, 14, muted);
        }
    }
    if (markCount) for (auto& mark : bookmarks.entries) {
        if (mark.key != key) continue;
        const float at = X(double(mark.frame)/rate);
        if (at < x || at > end) continue;
        const auto color = hoveredMark == mark.id ? ink : mark.state ? teal : muted;
        box(at-5,y+34,10,14,panel,2);
        box(at-4,y+35,8,11,color,1);
        GetWindowDrawList()->AddTriangleFilled({at-4,y+46},{at,y+43},{at+4,y+46},panel);
        stroke(at,y+laneTop,at,y+laneEndY,alpha(color,140));
    }
    auto drawHold = [&](int p, float left, float right) {
        float a = x + left, b = x + right;
        float top = y + laneTop + laneGap * p + 4;
        float radius = b - a < 6 ? 0.f : 3.f;
        if (!live || !writes(p) || a < boundary)
            box(a, top, b - a, laneHeight-8, p ? teal : blue, radius);
        if (live && writes(p) && b > boundary)
            box(std::max(a, boundary), top, b - std::max(a, boundary), laneHeight-8, red, radius);
    };
    auto& index = draft ? draft->previewIndex : previewIndex;
    auto laneEnd = [&](int p) { return live && writes(p) ? X(time) - x : w; };
    index.render(seq, offset * rate, span * rate, w, laneEnd(0), laneEnd(1), drawHold);
    for (int p = 0; p < 2; p++) {
        if (live ? !writes(p) : !(previewTracks & (1 << p)))
            continue;
        float top = y + laneTop + p * laneGap;
        if (!live && boundary < end)
            box(boundary, top, end - boundary, laneHeight, alpha(dangerBg, 178), 3);
        if ((!live || fromCursor) && cut >= x && cut <= end)
            stroke(cut, top, cut, top + laneHeight, red, 2);
    }
    if (preview && showPlayback && !seq.empty()) {
        float selected = X(double(seq[draft->index].frame) / rate);
        if (selected >= x && selected <= end)
            stroke(selected, y + laneTop-1, selected, y + laneEndY+1, darkBlue, 1.5f);
    }
    if (seeking && goal >= offset && goal <= offset + span) {
        const float a = X(goal), b = y + laneTop;
        for (float dy = 6; dy < laneEndY - laneTop; dy += 7)
            stroke(a, b + dy, a, std::min(b + dy + 4, y + laneEndY), gold, 2.f);
        GetWindowDrawList()->AddQuadFilled({a, b-3}, {a+4, b+1}, {a, b+5}, {a-4, b+1}, gold);
    }
    if (shown >= offset && shown <= offset + span) {
        float a = X(shown);
        ImU32 c = seeking ? darkBlue : live ? red : preview && showPlayback ? teal : darkBlue;
        if (seeking) stroke(a, y + laneTop, a, y + laneEndY, alpha(surface, 195), 4.f);
        stroke(a, y + laneTop-1, a, y + laneEndY+1, c, seeking ? 2.f : 1.6f);
        GetWindowDrawList()->AddTriangleFilled({a - 5, y + laneTop-1}, {a + 5, y + laneTop-1}, {a, y + laneTop+5}, c);
    }
    EndDisabled();
    PopClipRect();
}
}
