#include "recorder.hpp"

namespace trbot::ui {
void Recorder::convertFields(const Row& r, float x, float y, float inner) {
    label(x, y + 52, "Source", 15, muted, true);
    label(x + 76, y + 52, r.file(), 15, ink, true, inner - 76);
    label(x, y + 89, "Format", 15, muted, true);
    PushStyleVar(ImGuiStyleVar_FramePadding, {9, (controlH - GetFontSize()) / 2});
    SetCursorScreenPos({x + 76, y + 81});
    SetNextItemWidth(inner - 76);
    if (BeginCombo("##format", outputs[outputFormat].label)) {
        for (int i = 0; i < int(std::size(outputs)); ++i) {
            const bool current = i == outputFormat;
            bool same = fold(r.ext) == outputs[i].ext && r.source == local;
            BeginDisabled(same);
            if (Selectable(outputs[i].label, current) && !current) {
                outputFormat = i;
                auto base = cleanName(title);
                snprintf(title, sizeof title, "%s", unique(local, base.empty() ? r.name : base, outputs[i].ext).c_str());
                dialogError.clear();
            }
            EndDisabled();
            if (current) SetItemDefaultFocus();
        }
        EndCombo();
    }
    label(x, y + 133, "File name", 15, muted, true);
    SetCursorScreenPos({x + 76, y + 125});
    SetNextItemWidth(inner - 116);
    if (InputText("##output", title, sizeof title, ImGuiInputTextFlags_AutoSelectAll))
        dialogError.clear();
    PopStyleVar();
    auto ext = outputs[outputFormat].ext;
    rightLabel(x + inner, y + 133, ext, 15, blue, true);
    label(x, y + 171, "Creates a copy in TRBot. The original stays unchanged.", 15, muted, false, inner);
    if (dialogError.empty() && r.movement && outputFormat == 0)
        label(x, y + 192, "TXT keeps jumps only. Left and right will be omitted.", 14, red, false, inner);
}

void Recorder::dialogs() {
    if (dialog == Closed)
        return;
    if (!dialogShown) {
        dialogError.clear();
        OpenPopup("dialog");
        dialogShown = true;
    }
    float w = dialog == Convert ? 422 : dialog == ResetAll ? 392 : 366;
    float h = dialog == Convert ? 264 : dialog == Move ? 282 : dialog == Rename ? 177 : 153;
    SetNextWindowSize({w, h});
    SetNextWindowPos({width / 2, height / 2}, ImGuiCond_Always, {.5f, .5f});
    popupStyle();
    if (BeginPopup("dialog", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) {
        shadow();
        auto pos = GetWindowPos();
        float x = pos.x + 14, y = pos.y;
        auto r = row(contextId);
        const bool detach = dialog == Delete && r && source(r->source)->temporary;
        const char *heading = dialog == Convert  ? "Convert macro"
                              : dialog == Move     ? "Move to folder"
                              : detach             ? "Remove from session?"
                              : dialog == Delete   ? "Delete macro?"
                              : dialog == ResetAll ? "Reset settings?"
                                                   : "Rename macro";
        label(x, y + 12, heading, 18, ink, true);
        if (dialog == Convert && button("close", x + w - 52, y + 8, 24, 24, "", Close, panel, muted))
            CloseCurrentPopup();
        stroke(x, y + 40, x + w - 28, y + 40);
        bool confirm = false;
        if (dialog == ResetAll) {
            label(x, y + 54, string("Restore defaults for ") + resetLabels[int(resetScope)] + "?", 16);
            label(x, y + 76, "Your macro files and folders will stay intact.", 16);
        } else if (r) {
            if (dialog == Convert) {
                convertFields(*r, x, y, w - 28);
            } else if (dialog == Rename) {
                SetCursorScreenPos({x, y + 53});
                SetNextItemWidth(w - 28);
                if (IsWindowAppearing())
                    SetKeyboardFocusHere();
                confirm =
                    InputText("##new", title, sizeof title,
                              ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                label(x, y + 92, dialogError.empty() ? "Extension stays " + r->ext : dialogError, 15,
                      dialogError.empty() ? muted : red);
            } else if (dialog == Move) {
                SetCursorScreenPos({x, y + 49});
                BeginChild("destinations", {w - 28, 169},0,ImGuiWindowFlags_NoScrollWithMouse);
                smoothScroll(26);
                for (auto &s : sources) {
                    if (s.temporary || !allows(s, r->ext)) continue;
                    PushID(s.id);
                    auto pt = GetCursorScreenPos();
                    bool picked = Selectable("##move", s.id == r->source,
                                             ImGuiSelectableFlags_NoAutoClosePopups, {0, 27});
                    label(pt.x + 5, pt.y + 4, s.name, 16, ink, false, w - 66);
                    if (picked && s.id != r->source) {
                        confirm = relocate(*r, s.id, unique(s.id, r->name, r->ext));
                        if (!confirm) dialogError = notice;
                    }
                    PopID();
                }
                EndChild();
            } else {
                label(x, y + 53, r->file(), 16, ink, true, w - 28);
                label(x, y + 77, detach ? "The original file will stay on disk." :
                      "Move this file to the TRBot trash folder.", 15, muted);
            }
        }
        if (!dialogError.empty() && dialog != Rename)
            label(x, y + h - 68, dialogError, 14, red, false, w - 32);
        if (button("cancelDlg", x, y + h - 45, 92, 31, "Cancel"))
            CloseCurrentPopup();
        if (dialog != Move) {
            const char *action = detach               ? "Remove"
                                 : dialog == Convert  ? "Convert"
                                 : dialog == Delete     ? "Delete"
                                 : dialog == ResetAll ? "Reset"
                                                      : "Rename";
            confirm |= button("confirmDlg", x + w - 142, y + h - 45, 114, 31, action, None,
                              dialog == Delete ? red : blue, onAccent);
        }
        if (confirm) {
            dialogError.clear();
            if (dialog == ResetAll) {
                resetSection();
            } else if (r) {
                if (dialog == Convert) {
                    if (!convertMacro(contextId, cleanName(title), outputs[outputFormat].ext)) dialogError = notice;
                } else if (dialog == Rename) {
                    auto n = trim(title);
                    if (n.ends_with(r->ext))
                        n = trim(n.substr(0, n.size() - r->ext.size()));
                    if (n.empty() || n.back() == '.' || n.find_first_of("\\/:*?\"<>|") != n.npos)
                        dialogError = "Enter a valid name.";
                    else if (hasName(r->source, n + r->ext, r->id))
                        dialogError = "This name is already in use.";
                    else {
                        if (!relocate(*r, r->source, n)) dialogError = notice;
                    }
                } else if (dialog == Delete) {
                    auto id = r->id;
                    if (removeRow(id)) forgetDraft(id);
                    else dialogError = notice;
                }
            }
            if (dialogError.empty())
                CloseCurrentPopup();
        }
        EndPopup();
    }
    PopStyleVar(2);
    if (!IsPopupOpen("dialog")) {
        dialog = Closed;
        dialogShown = false;
    }
}
}
