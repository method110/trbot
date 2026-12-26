#include "recorder.hpp"

namespace trbot::ui {
void Recorder::rescanFolders(bool announce) {
    std::unordered_set<int> drafts;
    for (const auto& [id, draft] : editorDrafts)
        if (draft.dirty) drafts.insert(id);
    const auto result = refresh(drafts);
    if (!announce) return;
    scanStatus = result.added ? number(result.added) + " new" : "No new macros";
    if (result.hidden) scanStatus += "  ·  " + number(result.hidden) + " hidden by filters";
    if (result.skipped) scanStatus += "  ·  " + number(result.skipped) + " skipped";
    if (result.unavailable) scanStatus += "  ·  Folder unavailable";
    scanStatusUntil = uiTime + 4.;
}

void Recorder::libraryPanel() {
    const float margin = width-split < 474 ? 16 : inset;
    const float left = split+margin, right = width-margin, y = titleH+17;
    float x = left, end = right, w = end-x;
    constexpr float tabW = 90;
    const bool available = phase != Recording && activePicker == Picker::None;
    box(x, y - 5, 2 * tabW + 6, 34, panel, 8, line);
    auto tab = [&](const char* id, const char* text, bool temporary) {
        bool selected = temporary == sessionFiles;
        if (button(id, x + 3 + (temporary ? tabW : 0), y - 2, tabW, smallH, text, None,
                   selected ? selectedBg : panel, selected ? blue : muted, false, available, 17) && !selected) {
            showFiles(temporary);
            scanStatusUntil = 0;
        }
    };
    tab("macroLibrary", "Macros", false);
    tab("sessionFiles", "Session", true);
    hint("Files added individually stay here until you exit the game.");
    if (!sessionFiles) {
        if (button("rescan", end - 2*smallH - gap, y - 2, smallH, smallH, "", Rescan, panel, muted, false, available))
            rescanFolders(true);
        hint(phase == Recording ? "Finish recording before rescanning" : "Rescan macro folders");
    }
    auto count = number(int(visible.size())) + (visible.size() == 1 ? " file" : " files");
    float countEnd = end - (sessionFiles ? 1 : 2)*(smallH + gap);
    if (!sessionFiles && uiTime < scanStatusUntil) {
        const float start = x + 2 * tabW + 16;
        label(start, y + 4, scanStatus, 15, blue, false, countEnd - start);
        if (IsWindowHovered() && IsMouseHoveringRect({start, y - 2}, {countEnd, y + 26}))
            tooltip(scanStatus);
    } else rightLabel(countEnd, y + 4, count, 15, muted);
    if (button("wide", end - smallH, y - 2, smallH, smallH, "", expanded ? Collapse : Expand, panel, muted, false,
               phase != Recording))
        expanded = !expanded;
    hint(expanded ? "Show recorder" : "Expand library");
    BeginDisabled(!available);
    const float fields = titleH+54, searchY = fields+8;
    card(left,right,fields,bottom-12-fields);
    x += 10;
    end -= 10;
    w = end-x;
    box(x,searchY,w,smallH,surface,5,line);
    SetCursorPos({x+24,searchY+1});
    SetNextItemWidth(w - 54);
    PushStyleColor(ImGuiCol_FrameBg,surface);
    PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    PushStyleVar(ImGuiStyleVar_FramePadding, {6, (smallH - 2 - GetFontSize()) / 2});
    if (InputTextWithHint("##search", "Search macros or sources...", search, sizeof search,
                          ImGuiInputTextFlags_EscapeClearsAll))
        filter();
    PopStyleVar(2);
    PopStyleColor();
    icon(Search,x+16,searchY+smallH/2,muted);
    if (search[0]) {
        if (hit("clear",end-27,searchY+1,24,26)) {
            search[0] = 0;
            filter();
        }
        icon(Close,end-15,searchY+smallH/2,muted);
    }
    const float top = searchY+smallH+6;
    const float spare = std::floor(std::min(40.f,w-386)/4);
    const float sourceW = 104+spare, starW = 98+spare, formatW = 82+spare, orderW = 84+spare;
    const float starX = x+sourceW+6, formatX = starX+starW+6;
    bool open = IsPopupOpen("sources");
    if (sessionFiles) {
        if (button("sessionAdd", x, top, sourceW, smallH, "Add files", Plus, selectedBg, blue))
            requestPicker(Picker::AddFiles);
    } else if (button("folders", x, top, sourceW, smallH, "Sources", Folder, open ? selectedBg : soft, open ? blue : ink,
                      true)) {
        sourceView = Overview;
        OpenPopup("sources");
    }
    if (button("stars", starX, top, starW, smallH, "Favorites", Star, favorites ? selectedBg : surface,
               favorites ? blue : muted)) {
        favorites = !favorites;
        filter();
    }
    string formatLabel = extension.empty() || widthOf(extension, 15, true) > 62 ? "Format" : extension;
    if (button("ext", formatX, top, formatW, smallH, formatLabel, None, extension.empty() ? surface : selectedBg,
               extension.empty() ? muted : blue, true))
        OpenPopup("formats");
    if (!extension.empty())
        hint(extension.c_str());
    if (BeginPopup("formats")) {
        if (Selectable("All formats", extension.empty())) {
            extension.clear();
            filter();
        }
        vector<string> seen;
        for (auto &r : rows) {
            auto* src = source(r.source);
            if (!src->enabled || src->temporary != sessionFiles ||
                std::find(seen.begin(), seen.end(), r.ext) != seen.end())
                continue;
            seen.push_back(r.ext);
            if (Selectable(r.ext.c_str(), r.ext == extension)) {
                extension = r.ext;
                filter();
            }
        }
        endFlyout();
    }
    constexpr const char *orders[] = {"Recent", "Name", "Inputs", "Source"};
    if (button("order", end-orderW, top, orderW, smallH, orders[order], None, surface, muted, true))
        OpenPopup("sort");
    if (BeginPopup("sort")) {
        for (int i = 0; i < 4; i++)
            if (Selectable(orders[i], order == i)) {
                order = Order(i);
                filter();
            }
        endFlyout();
    }
    const float table = top+smallH+6, src = end-184, num = end-44;
    box(left+1,table,right-left-2,22,soft);
    label(x+31,table+4,"NAME",13,muted,true);
    label(src,table+4,sessionFiles ? "FOLDER" : "SOURCE",13,muted,true);
    rightLabel(num,table+4,"INPUTS",13,muted,true);
    const float listY = table+22, actionsY = bottom-56;
    const float listH = std::floor((actionsY-listY)/rowH)*rowH;
    SetCursorPos({x, listY});
    const bool resetList = resetScroll;
    if (resetScroll) {
        SetNextWindowScroll({0, 0});
        resetScroll = false;
    }
    PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    BeginChild("files", {w, listH}, 0, ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(rowH,resetList);
    int favoriteId = 0, menu = 0;
    if (visible.empty()) {
        const bool empty = std::none_of(rows.begin(), rows.end(), [&](const Row& entry) {
            return source(entry.source)->temporary == sessionFiles;
        });
        label(x + 14, listY + 14, !empty ? "No matching macros" : sessionFiles ? "No session files" :
              "No macros yet", 17, ink, true);
        if (empty && sessionFiles) {
            label(x + 14, listY + 40, "Added files stay here until you exit the game.", 15, muted);
        } else if (empty) {
            if (button("openFile", x + 14, listY + 44, 136, controlH, "Open macro", Folder))
                requestPicker(Picker::OpenMacro);
        } else if (button("showall", x + 14, listY + 44, 110, controlH, "Show all")) {
            for (auto &s : sources) if (s.temporary == sessionFiles) s.enabled = true;
            showFiles(sessionFiles);
        }
    }
    ImGuiListClipper clip;
    clip.Begin(int(visible.size()), rowH);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            int id = visible[i];
            auto &r = *row(id);
            auto &s = *source(r.source);
            PushID(id);
            float a = GetCursorScreenPos().y;
            const bool chosen = id == selected;
            bool clicked = hit("item", x, a, w - 11, rowH);
            bool hover = IsItemHovered();
            float mx = GetIO().MousePos.x;
            if (hover && IsMouseReleased(ImGuiMouseButton_Right)) {
                selected = id;
                menu = id;
            }
            if (clicked) {
                if (mx < x + 28)
                    favoriteId = id;
                else if (mx > end - 37) {
                    selected = id;
                    menu = id;
                } else
                    selected = id;
            }
            if (hover && mx >= x + 28 && mx <= end - 37 && IsMouseDoubleClicked(0))
                load(id);
            if (hover && IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                tooltip(r.file() + "\n" + s.path);
            box(x, a, w - 11, rowH,
                chosen  ? selectedBg
                : hover ? soft
                : i % 2 ? 0
                        : alpha(surface,94),
                chosen ? 4 : 0);
            if (loaded == id)
                box(x, a + 3, 3, rowH - 6, blue, 1.5f);
            icon(Star, x + 16, a + 12,
                 r.star                 ? gold
                 : hover && mx < x + 28 ? muted
                                        : handle,
                 r.star);
            bool dirty = hasUnsavedEdits(id);
            float extW = widthOf(r.ext, 15), maxName = src - (x + 31) - extW - (dirty ? 26 : 12);
            label(x + 31, a + 3, r.name, 16, chosen ? darkBlue : ink, chosen, maxName);
            float extX = x + 31 + std::min(widthOf(r.name, 16, chosen), maxName);
            label(extX, a + 4, r.ext, 15, chosen ? blue : muted);
            if (dirty)
                label(extX + extW + 4, a + 3, "*", 17, blue, true);
            GetWindowDrawList()->AddCircleFilled({src + 4, a + 12}, 3.5f, sourceColor(s.id));
            label(src + 15, a + 4, s.name, 15, muted, false, num - src - 74);
            rightLabel(num, a + 4, number(r.count), 15, chosen ? darkBlue : ink);
            if (hover || chosen)
                icon(More, end - 24, a + 12, muted);
            PopID();
        }
    EndChild();
    PopStyleVar();
    if (favoriteId) {
        auto r = row(favoriteId);
        setStar(*r, !r->star);
        filter(false);
    }
    if (menu) {
        contextId = menu;
        OpenPopup("actions");
    }
    divider(left,right,actionsY);
    auto r = row(selected);
    if (r) {
        label(x,actionsY+4,r->file(),16,ink,true,w-108);
        bool dirty = hasUnsavedEdits(selected);
        const char *status = dirty ? "Unsaved edits" : selected == loaded ? "Loaded" : "Selected";
        label(x,actionsY+23,string(status) + (sessionFiles ? "  ·  Session only" : ""),
              14, dirty ? blue : muted, false, w - 108);
    } else
        label(x,actionsY+14,"No selection",15,muted);
    if (button("load",end-91,actionsY+6,91,32,r ? "Load" : "Open file",None,blue,onAccent,false,true,16)) {
        if (r) load(selected);
        else requestPicker(Picker::OpenMacro);
    }
    EndDisabled();
    sourcesPopup(x, top + 38);
    actions();
}

void Recorder::editSource(Source *s) {
    editingSource = s ? s->id : 0;
    sourceError.clear();
    sourceView = Form;
    snprintf(alias, sizeof alias, "%s", s ? s->name.c_str() : "");
    snprintf(path, sizeof path, "%s", s ? s->path.c_str() : "");
    snprintf(formats, sizeof formats, "%s", s ? s->formats.c_str() : "");
}

void Recorder::applySource() {
    auto n = trim(alias), p = trim(path);
    if (p.empty()) {
        sourceError = "Enter a folder path or browse.";
        return;
    }
    if (n.empty()) {
        auto pos = p.find_last_not_of("\\/");
        if (pos != string::npos)
            n = p.substr(0, pos + 1).substr(p.find_last_of("\\/", pos) + 1);
        if (n.empty())
            n = "Folder";
    }
    if (n.size() >= sizeof alias) {
        sourceError = "Choose a shorter label.";
        return;
    }
    for (auto &s : sources)
        if (!s.temporary && s.id != editingSource && (fold(s.path) == fold(p) || fold(s.name) == fold(n))) {
            sourceError = "That name or path is already in use.";
            return;
        }
    string list = trim(formats), normalized;
    vector<string> exts;
    while (!list.empty()) {
        auto comma = list.find(',');
        auto ext = trim(list.substr(0, comma));
        if (!ext.starts_with('.'))
            ext = "." + ext;
        if (ext.size() < 2 || ext.size() > 12 ||
            ext.find_first_not_of(".0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") !=
                string::npos) {
            sourceError = "Enter extensions such as .txt, .slc";
            return;
        }
        if (!normalized.empty())
            normalized += ", ";
        normalized += ext;
        exts.push_back(ext);
        if (comma == string::npos)
            break;
        list = trim(list.substr(comma + 1));
    }
    if (exts.empty()) {
        exts.push_back(".txt");
        normalized = ".txt, .slc";
    }
    std::error_code ec;
    auto folder = fs::canonical(fs::path(toWide(p)), ec);
    if (ec || !fs::is_directory(folder, ec)) {
        sourceError = "Choose an existing folder.";
        return;
    }
    p = utf8(folder);
    for (auto& item : sources)
        if (!item.temporary && item.id != editingSource && fold(item.path) == fold(p)) {
            sourceError = "This folder is already in the list.";
            return;
        }
    if (auto s = source(editingSource)) {
        s->temporary = false;
        if (fold(s->path) != fold(p)) {
            for (auto& r : rows)
                if (r.source == editingSource) forgetDraft(r.id);
            if (auto* active = row(loaded); active && active->source == editingSource) clearLoaded();
            std::erase_if(rows, [&](auto& r) { return r.source == editingSource; });
        }
        s->name = n;
        s->path = p;
        s->formats = normalized;
    } else {
        editingSource = nextSource++;
        sources.push_back({editingSource, n, p, normalized});
    }
    rescanFolders();
    persist();
    sourceView = Overview;
}

void Recorder::sourcesPopup(float x, float y) {
    if (std::exchange(restoreFolderForm, false) && sourceView == Form && !IsPopupOpen("sources"))
        OpenPopup("sources");
    const auto folders = std::count_if(sources.begin(), sources.end(), [](const auto& s){ return !s.temporary; });
    float listHeight = std::min(5.f, float(folders)) * 50;
    float ph = sourceView == Overview ? listHeight + 105 : sourceView == Form ? 290.f : 155.f;
    const bool anchored = y+ph+8<=screenBottom();
    if (!anchored) y = popupY(y,ph);
    SetNextWindowPos({x, y});
    SetNextWindowSize({362, ph});
    popupStyle();
    if (BeginPopup("sources", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) {
        shadow(anchored ? x+55 : 0);
        BeginDisabled(activePicker != Picker::None);
        float l = x + 14, rr = x + 348;
        label(l, y + 13,
              sourceView == Overview ? "Macro sources"
              : sourceView == Remove ? "Remove folder?"
              : editingSource        ? "Edit source"
                                     : "Add folder",
              18, ink, true);
        if (button("close", rr - 24, y + 10, 24, 24, "", Close, panel, muted))
            CloseCurrentPopup();
        stroke(l, y + 43, rr, y + 43);
        if (sourceView == Overview) {
            SetCursorScreenPos({l, y + 46});
            PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            BeginChild("dirs", {334, ph - 105},0,ImGuiWindowFlags_NoScrollWithMouse);
            smoothScroll(38);
            for (auto &s : sources) {
                if (s.temporary) continue;
                PushID(s.id);
                float a = GetCursorScreenPos().y;
                int count = int(
                    std::count_if(rows.begin(), rows.end(), [&](auto &r) { return r.source == s.id; }));
                if (hit("source", l, a, 242, 50)) {
                    s.enabled = !s.enabled;
                    filter();
                }
                if (IsItemHovered())
                    box(l, a, 242, 49, panel, 5);
                hint(s.path.c_str());
                switchTrack(l + 241, a + 24, s.enabled);
                label(l + 4, a + 5, s.name, 16, s.enabled ? ink : muted, true, 147);
                label(l + 4, a + 25, s.formats, 14, muted, false, 190);
                rightLabel(l + 198, a + 16, number(count), 15, muted);
                if (s.id != local) {
                    if (button("edit", l + 255, a + 11, 28, 28, "", Pen, panel, muted))
                        editSource(&s);
                    hint("Edit name, path and formats");
                    if (button("remove", l + 289, a + 11, 28, 28, "", Close, panel, muted)) {
                        editingSource = s.id;
                        sourceView = Remove;
                    }
                    hint("Remove source");
                } else
                    label(l + 258, a + 16, "Default", 14, muted);
                stroke(l, a + 49, l + 317, a + 49);
                SetCursorScreenPos({l, a + 50});
                PopID();
            }
            EndChild();
            PopStyleVar();
            if (button("add", l, y + ph - 45, 163, 32, "Add folder", Folder, selectedBg, blue))
                editSource(nullptr);
            if (button("addFiles", l + 171, y + ph - 45, 163, 32, "Add files", Plus, soft, ink)) {
                if (requestPicker(Picker::AddFiles)) CloseCurrentPopup();
            }
            hint("Add individual macros to Session without registering a folder.");
        } else if (sourceView == Form) {
            label(l, y + 54, "Short name", 15, muted, true);
            SetCursorScreenPos({l, y + 74});
            SetNextItemWidth(334);
            InputTextWithHint("##alias", "Optional", alias, sizeof alias);
            label(l, y + 108, "Folder", 15, muted, true);
            SetCursorScreenPos({l, y + 128});
            SetNextItemWidth(296);
            InputTextWithHint("##path", "Folder path", path, sizeof path);
            if (button("pick", rr - 32, y + 128, 32, 28, "", Folder, soft, blue))
                requestPicker(Picker::Folder);
            hint("Browse for a folder");
            label(l, y + 162, "File extensions", 15, muted, true);
            SetCursorScreenPos({l, y + 182});
            SetNextItemWidth(334);
            InputTextWithHint("##formats", ".txt, .slc", formats, sizeof formats);
            label(l, y + 217,
                  sourceError.empty() ? "Supports TRBot TXT and Silicate SLC3." : sourceError, 14,
                  sourceError.empty() ? muted : red, false, 334);
            if (button("cancelFolder", l, y + 245, 96, 31, "Cancel"))
                sourceView = Overview;
            if (button("apply", rr - 122, y + 245, 122, 31, editingSource ? "Save changes" : "Add source",
                       None, blue, onAccent))
                applySource();
        } else if (auto s = source(editingSource)) {
            label(l, y + 53, s->name, 16, ink, true, 330);
            label(l, y + 76, "Files in this folder will stay on disk.", 15, muted);
            if (button("back", l, y + 109, 96, 31, "Cancel"))
                sourceView = Overview;
            if (button("confirm", rr - 98, y + 109, 98, 31, "Remove", None, red, onAccent)) {
                for (auto &r : rows)
                    if (r.source == editingSource)
                        forgetDraft(r.id);
                removeSource(editingSource);
                sourceView = Overview;
            }
        }
        EndDisabled();
        endFlyout(sourceView == Overview && activePicker == Picker::None);
    }
    PopStyleVar(2);
}

void Recorder::actions() {
    popupStyle();
    SetNextWindowSize({231, 0});
    if (BeginPopup("actions")) {
        shadow();
        if (auto r = row(contextId)) {
            auto pos = GetCursorScreenPos();
            label(pos.x, pos.y, r->file(), 15, muted, true, 206);
            Dummy({206, 17});
            Separator();
            if (MenuItem("Load"))
                load(r->id);
            if (MenuItem("Play")) {
                if (load(r->id, false)) { expanded = false; play(); }
            }
            if (MenuItem("Continue recording")) {
                if (load(r->id, false)) { expanded = false; begin(Append); }
            }
            if (MenuItem(r->imported() && canUpdate(*r, r->rate) ? "Re-record macro" : "Record new version")) {
                if (load(r->id, false)) { expanded = false; begin(); }
            }
            if (MenuItem("Edit"))
                openEditor(r->id);
            Separator();
            if (MenuItem(r->star ? "Remove from favorites" : "Add to favorites")) {
                setStar(*r, !r->star);
                filter(false);
            }
            const bool temporary = source(r->source)->temporary;
            if (!temporary && MenuItem("Rename...")) {
                snprintf(title, sizeof title, "%s", r->name.c_str());
                dialog = Rename;
            }
            const bool hasDestination = std::any_of(sources.begin(), sources.end(), [&](const Source& s) {
                return !s.temporary && s.id != r->source && allows(s, r->ext);
            });
            if (!temporary && MenuItem("Move to folder...", nullptr, false, hasDestination))
                dialog = Move;
            bool copy = MenuItem(temporary ? "Save to TRBot" : "Duplicate");
            if (MenuItem("Convert...")) {
                outputFormat = r->imported() ? 0 : 1;
                snprintf(title, sizeof title, "%s", unique(local, r->name, outputs[outputFormat].ext).c_str());
                dialog = Convert;
            }
            Separator();
            PushStyleColor(ImGuiCol_Text, red);
            if (MenuItem(temporary ? "Remove from session..." : "Delete..."))
                dialog = Delete;
            PopStyleColor();
            if (copy && temporary) keepFile(r->id);
            else if (copy) {
                saveNew(r->source, unique(r->source, r->name + " copy", r->ext), r->ext,
                        r->recorded, r->rate, r->slcMeta);
            }
        }
        endFlyout();
    }
    PopStyleVar(2);
}
}
