#include "recorder.hpp"

namespace trbot::ui {
void Recorder::eventList(Draft &draft, float x, float y, float w) {
    auto &inputs = draft.inputs;
    label(x, y, row(editorId)->file()+(draft.dirty ? " *" : ""), 17, ink, true, w-190);
    const float counterY = y+2;
    y += bottom < 500 ? 27 : 34;
    const float lower = bottom - (bottom < 500 ? 12 : 22);
    card(x,x+w,y,lower-y);
    box(x+1,y+1,w-2,27,soft,8);
    x += 6;
    w -= 12;
    float frameX = x + w * .16f, timeX = x + w * .36f, playerX = x + w * .61f,
          actionX = x + w * .80f;
    label(x + 12, y + 6, "#", 13, muted, true);
    label(frameX, y + 6, "FRAME", 13, muted, true);
    label(timeX, y + 6, "TIME", 13, muted, true);
    label(playerX, y + 6, "PLAYER", 13, muted, true);
    label(actionX, y + 6, "ACTION", 13, muted, true);
    y += 30;
    constexpr float itemH = 26;
    float listH = lower-y-5;
    SetCursorScreenPos({x, y});
    const bool reposition = draft.reveal;
    if (draft.reveal) {
        SetNextWindowScroll({0, std::max(0.f, (draft.index + .5f) * itemH - listH / 2)});
        draft.reveal = false;
    }
    PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    BeginChild("eventRows", {w,listH},0,ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(itemH,reposition);
    const int first = std::min(int(inputs.size()),int(GetScrollY()/itemH)+1);
    const int last = std::min(int(inputs.size()),int(std::ceil((GetScrollY()+listH)/itemH)));
    if (inputs.empty())
        label(x + 12, y + 14, "Use Add to create the first input.", 16, muted);
    ImGuiListClipper clip;
    clip.Begin(int(inputs.size()), itemH);
    while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            const auto &e = inputs[i];
            float top = GetCursorScreenPos().y;
            PushID(i);
            hit("input", x, top, w - 11, itemH);
            if (IsItemActivated() && draft.textError.empty()) {
                draft.select(i,GetIO().KeyShift);
                draft.reveal = false;
            }
            bool selected = draft.selected(i);
            box(x, top, w - 11, itemH, selected ? selectedBg : IsItemHovered() ? soft : i % 2 ? 0 : alpha(surface,94), 4);
            if (selected)
                box(x, top + 3, 3, itemH - 6, blue, 2);
            char timestamp[36];
            auto ms = uint64_t(std::round(double(e.frame) * 1000 / row(editorId)->rate));
            snprintf(timestamp, sizeof timestamp, "%02llu:%02llu.%03llu", ms / 60000, ms / 1000 % 60, ms % 1000);
            label(x + 12, top + 6, std::to_string(i + 1), 14, muted);
            label(frameX, top + 5, std::to_string(e.frame), 16, selected ? darkBlue : ink, selected);
            label(timeX, top + 6, timestamp, 15, muted);
            auto color = e.p2 ? teal : blue;
            GetWindowDrawList()->AddCircleFilled({playerX + 4, top + 14}, 3.5f, color);
            label(playerX + 15, top + 5, e.p2 ? "P2" : "P1", 16, color, true);
            label(actionX, top + 5, e.button == 2 ? (e.down ? "Left +" : "Left -") :
                  e.button == 3 ? (e.down ? "Right +" : "Right -") : e.down ? "Press" : "Release",
                  16, e.down ? ink : muted, e.down);
            PopID();
        }
    }
    EndChild();
    PopStyleVar();
    rightLabel(x+w+6,counterY,number(first)+"–"+number(last)+"  /  "+number(int(inputs.size())),15,muted);
}

void Recorder::eventControls(Draft &draft, float x, float y, float w) {
    auto &inputs = draft.inputs;
    bool changed = false;
    int i = draft.index;
    label(x, y, "Selected inputs", 18, ink, true);
    const bool compact = bottom < 500;
    const float body = y+(compact ? 27 : 34), pitch = compact ? 48.f : 56.f;
    const bool validText = draft.textError.empty();
    if (button("selectedText",x+w-58,y-4,58,24,"Text",None,
               draft.textSelection ? selectedBg : soft,draft.textSelection ? blue : muted,false,validText && !inputs.empty(),14)) {
        draft.textSelection = !draft.textSelection;
        draft.text.clear();
    }
    hint("Edit the selected rows as plain text.");
    const auto count = draft.selectionSize();
    rightLabel(x+w-66,y+2,count>1 ? number(count) : "#"+std::to_string(i+1),14,blue,true);
    if (draft.textSelection) {
        textEditor(draft,x,body,w,5*pitch);
        return;
    }
    card(x,x+w,body,5*pitch);
    for (int j=1;j<=4;++j) divider(x,x+w,body+j*pitch);
    auto at = [&](int row){ return body+row*pitch+(pitch-controlH)/2; };
    x += 13;
    w -= 26;
    if (!inputs.empty()) {
        auto &e = inputs[i];
        BeginDisabled(draft.selectionSize()>1);
        const float fieldW = std::min(w-68,190.f), left = x+w-fieldW, half = (fieldW-gap)/2;
        label(x,at(0)+8,"Frame",16,ink,true);
        SetCursorScreenPos({left,at(0)});
        SetNextItemWidth(fieldW);
        PushStyleColor(ImGuiCol_FrameBg,surface);
        PushStyleVar(ImGuiStyleVar_FramePadding, {9, (controlH - GetFontSize()) / 2});
        uint64_t value = e.frame;
        if (InputScalar("##frame", ImGuiDataType_U64, &value, nullptr, nullptr, nullptr,
                        ImGuiInputTextFlags_AutoSelectAll)) {
            auto first = i ? inputs[i - 1].frame : 0;
            auto last = i + 1 < int(inputs.size()) ? inputs[i + 1].frame : UINT64_C(99999999);
            auto next = std::clamp(value, first, std::max(first, last));
            changed = next != e.frame;
            e.frame = next;
        }
        PopStyleVar();
        PopStyleColor();
        auto choice = [&](float top, const char *caption, const char *a, const char *b, bool &second) {
            label(x,top+8,caption,16,ink,true);
            bool old = second;
            if (button(a, left, top, half, controlH, a, None, second ? surface : selectedBg, second ? muted : blue))
                second = false;
            if (button(b, left + half + gap, top, half, controlH, b, None, second ? selectedBg : surface,
                       second ? blue : muted))
                second = true;
            changed |= second != old;
        };
        choice(at(1), "Player", "P1", "P2", e.p2);
        bool release = !e.down;
        choice(at(2), "Action", "Press", "Release", release);
        e.down = !release;
        EndDisabled();
    } else {
        label(x, at(0)+8,"No inputs yet",16,muted);
    }
    label(x,at(3)+8,"Shift frames",16,ink,true);
    if (button("offsetEdit",x+w-120,at(3),120,controlH,"Offset",None,selectedBg,blue,true,!inputs.empty())) {
        draft.shift = 0;
        draft.shiftPlayer = 3;
        draft.shiftError.clear();
        OpenPopup("offsetFrames");
    }
    hint("Shift-click to select a range. Offset can also move either track or both.");
    offsetPopup(draft,x+w-60,at(3)+controlH+gap);
    float half = (w - 10) / 2;
    if (button("insert", x, at(4), half, controlH, "Add", Plus, selectedBg, blue, false, draft.selectionSize()==1)) {
        if (inputs.empty())
            inputs.push_back({0, true, false});
        else {
            auto copy = inputs[i];
            copy.down = !copy.down;
            inputs.insert(inputs.begin() + i + 1, copy);
            draft.select(i + 1);
        }
        changed = true;
    }
    if (button("erase", x + half + 10, at(4), half, controlH, "Remove", Close, soft, red,
               false, inputs.size() > 1 && draft.selectionSize()==1)) {
        inputs.erase(inputs.begin() + i);
        draft.select(std::min(i, int(inputs.size()) - 1));
        changed = true;
    }
    if (changed) changeDraft(draft);
    bool live = editingLive();
    const float statusY = body+5*pitch+22;
    GetWindowDrawList()->AddCircleFilled({x+4,statusY},3.5f,live ? teal : handle);
    label(x+16,statusY-8,live ? "Live playback" : "Draft only",15,live ? teal : muted,true);
    if (error && until > uiTime) label(x,statusY+15,notice,14,red,false,w);
}

void Recorder::prepareEditorSave(const Row& r, const Draft& draft) {
    saveAsNew = !(r.imported() && canUpdate(r, r.rate) && draft.dirty);
    saveError.clear();
    snprintf(copyName, sizeof copyName, "%s", unique(local, r.name, copyExtension(r)).c_str());
}

bool Recorder::saveEditorPopup(const Row &r, const Draft &draft, float right, float top) {
    constexpr float w = 344, h = 236;
    SetNextWindowPos({right - w, top});
    SetNextWindowSize({w, h});
    if (!BeginPopup("saveEditor", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar))
        return false;
    shadow(right - 22);
    auto pos = GetWindowPos();
    float x = pos.x + 16, y = pos.y, inner = w - 32;
    label(x, y + 13, "Save as", 18, ink, true);
    if (r.imported() && importSwitch(x + inner - 36, y + 22))
        prepareEditorSave(r, draft);
    const bool currentAllowed = canUpdate(r, r.rate);
    if (!currentAllowed) saveAsNew = true;
    const auto ext = copyExtension(r);
    if (button("dismiss", x + inner - 24, y + 10, 24, 24, "", Close, panel, muted))
        CloseCurrentPopup();
    float half = (inner - 8) / 2;
    if (button("asNew", x, y + 48, half, controlH, "New macro", Plus,
               saveAsNew ? selectedBg : panel, saveAsNew ? blue : muted))
        saveAsNew = true;
    if (button("asCurrent", x + half + 8, y + 48, half, controlH, "Current macro", Pen,
               saveAsNew ? panel : selectedBg, saveAsNew ? muted : blue, false, currentAllowed))
        saveAsNew = false;
    if (!currentAllowed) hint(!r.canRewrite ? "Save a new file to preserve the original metadata."
                                            : "Enable Replace imports to update the original.");
    bool confirm = false;
    if (saveAsNew) {
        label(x, y + 94, "Macro name", 15, muted, true);
        rightLabel(x + inner, y + 94, "TRBot  /  " + ext, 14, muted);
        SetCursorScreenPos({x, y + 116});
        SetNextItemWidth(inner);
        if (IsWindowAppearing())
            SetKeyboardFocusHere();
        confirm = InputText("##copyName", copyName, sizeof copyName,
                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (IsItemEdited())
            saveError.clear();
        const char *info = ext == ".txt" && r.movement ? "Jumps only. The original stays unchanged."
                                                     : "The original macro stays unchanged.";
        label(x, y + 156, saveError.empty() ? info : saveError,
              15, saveError.empty() ? muted : red, false, inner);
    } else {
        label(x, y + 94, "Update in place", 15, muted, true);
        auto s = source(r.source);
        float sw = std::min(130.f, widthOf(s->name, 14, true));
        label(x + inner - sw, y + 94, s->name, 14, sourceColor(r.source), true, sw);
        box(x, y + 116, inner, 31, panel, 5);
        label(x + 10, y + 123, r.file(), 16, ink, true, inner - 20);
        label(x, y + 156, draft.dirty ? "This replaces the saved inputs." : "No changes to save.", 15, muted);
    }
    if (button("cancel", x, y + 188, 86, controlH, "Cancel"))
        CloseCurrentPopup();
    confirm |= button("save", x + inner - 145, y + 188, 145, controlH,
                      saveAsNew ? "Create macro" : "Update macro", Check, !saveAsNew && r.imported() ? red : blue, onAccent,
                      false, saveAsNew || draft.dirty);
    if (confirm && saveAsNew) {
        saveError.clear();
        auto n = cleanName(copyName);
        if (n.empty())
            saveError = "Enter a valid macro name.";
        else if (hasName(local, n + ext))
            saveError = "A macro with this name already exists.";
        confirm = saveError.empty();
    }
    if (confirm)
        CloseCurrentPopup();
    EndPopup();
    return confirm;
}

void Recorder::editor() {
    float x = navW + 22, y = titleH + 14, right = width - 22;
    label(x, y + 4, "Edit", 22, ink, true);
    auto r = row(editorId);
    if (!r) {
        label(x, y + 52, "Select a macro on the Record tab to start editing.", 16, muted);
        if (button("toRecorder", x, y + 84, 146, controlH, "Go to Record", Back))
            showRecorder(true);
        footer();
        return;
    }
    auto &draft = editorDrafts.at(editorId);
    const bool valid = draft.textError.empty();
    float tabX = x+58;
    box(tabX-3,y-2,166,36,panel,8,line);
    auto tab = [&](const char* name, EditMode mode, float w) {
        const bool current = draft.mode == mode;
        if (button(name,tabX,y+1,w,30,name,None,current ? selectedBg : panel,current ? blue : muted,
                   false,valid || current) && !current) {
            draft.mode = mode;
            draft.reveal = true;
        }
        tabX += w+3;
    };
    tab("Table",EditMode::Table,81);
    tab("CPS",EditMode::CPS,76);
    if (toggle("liveEdit", right - 196, y + 16, "Live", editingLive(),valid))
        toggleLive(draft);
    hint(loaded != editorId ? "Load this macro and preview edits without saving."
                            : "Switch between the draft and the saved inputs during playback.");
    bool close = button("cancelEdit", right-176, y, 80, controlH, draft.dirty || !valid ? "Discard" : "Close");
    if (button("saveEdit",right-88,y,88,controlH,"Save",None,blue,onAccent,true,valid && !draft.inputs.empty())) {
        prepareEditorSave(*r, draft);
        OpenPopup("saveEditor");
    }
    bool save = saveEditorPopup(*r, draft, right, y + controlH + 10);
    stroke(navW, y + 47, width, y + 47);
    float separator = width - std::clamp(std::floor((width - navW) * .36f), 320.f, 365.f);
    const float top = titleH + (bottom < 500 ? 71 : 76);
    if (draft.mode == EditMode::CPS) cpsPage(draft,x,right,top);
    else {
        stroke(separator, y+47, separator, bottom);
        eventControls(draft,separator+inset,top,right-separator-inset);
        eventList(draft,x,top,separator-x-inset);
    }
    BeginDisabled(!draft.textError.empty());
    footer(&draft);
    EndDisabled();
    if (save) {
        if (saveAsNew)
            save = saveCopy(cleanName(copyName), draft.inputs, r->rate, copyExtension(*r), r->slcMeta,true,r->warps);
        else {
            save = updateMacro(*r, draft.inputs, r->rate);
            if (save) message("Saved changes to " + r->file());
        }
    } else if (close && editingLive())
        toggleLive(draft);
    if (save || close)
        showRecorder(true);
}
}
