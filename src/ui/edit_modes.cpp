#include "recorder.hpp"
#include <sstream>

namespace trbot::ui {
void Recorder::changeDraft(Draft& d, bool fromText) {
    d.previewIndex.invalidate();
    d.cpsReady = false;
    if (!fromText) d.text.clear();
    d.dirty = d.inputs != timeline(*row(editorId));
    if (editingLive()) replacePlayback(d.inputs);
}

bool Recorder::Draft::offsetInputs() {
    shiftError.clear();
    if (!shift) return false;
    const auto distance = uint64_t(std::abs(int64_t(shift)));
    auto applies = [&](const Event& e) {
        if (shiftPlayer == 3) return selected(int(&e-inputs.data()));
        return !shiftPlayer || shiftPlayer == 1+int(e.p2);
    };
    bool any = false;
    for (const auto& e : inputs) {
        if (!applies(e)) continue;
        any = true;
        if (shift < 0 ? e.frame < distance : e.frame >= UINT64_MAX-distance) {
            shiftError = shift < 0 ? "This would move an input before frame 0." : "Frame number too large.";
            return false;
        }
    }
    if (!any) {
        shiftError = "No inputs for this player.";
        return false;
    }
    for (auto& e : inputs) if (applies(e))
        e.frame = shift < 0 ? e.frame-distance : e.frame+distance;
    if (shiftPlayer) {
        auto newIndex = [&](int old) {
            const auto frame = inputs[old].frame;
            int next = 0;
            for (int i=0; i<int(inputs.size()); ++i)
                next += inputs[i].frame < frame || (i < old && inputs[i].frame == frame);
            return next;
        };
        const int next = newIndex(index);
        int start = anchor < 0 ? -1 : newIndex(anchor);
        if (start >= 0 && (shiftPlayer != 3 || std::abs(start-next)+1 != selectionSize())) start=-1;
        std::stable_sort(inputs.begin(),inputs.end(),[](auto& a, auto& b){return a.frame < b.frame;});
        index = next;
        anchor = start;
    }
    reveal = true;
    return true;
}

void Recorder::offsetPopup(Draft& d, float x, float y) {
    const float left = std::min(x-156,GetMainViewport()->Pos.x+GetMainViewport()->Size.x-320);
    SetNextWindowPos({left,popupY(y,208)});
    SetNextWindowSize({312,208});
    if (!BeginPopup("offsetFrames",ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) return;
    shadow(x);
    auto pos = GetWindowPos();
    x = pos.x+14; y = pos.y;
    label(x,y+13,"Offset frames",18,ink,true);
    if (button("dismiss",x+260,y+9,24,24,"",Close,panel,muted)) CloseCurrentPopup();
    const char* names[] = {"Selected","Both","P1","P2"};
    for (int i=0;i<4;i++) {
        const int target = i ? i-1 : 3;
        bool on = target==d.shiftPlayer;
        if (button(names[i],x+(i ? 96+(i-1)*64 : 0),y+45,i ? 58 : 90,30,names[i],None,on ? selectedBg : panel,on ? blue : muted)) {
            d.shiftPlayer=target;
            d.shiftError.clear();
        }
    }
    label(x,y+93,"Frames",16,ink,true);
    SetCursorScreenPos({x+92,y+86});
    SetNextItemWidth(192);
    if (IsWindowAppearing()) SetKeyboardFocusHere();
    if (InputInt("##offset", &d.shift,1,10,ImGuiInputTextFlags_AutoSelectAll)) d.shiftError.clear();
    label(x,y+128,d.shiftError.empty() ? "Negative moves earlier, positive moves later." : d.shiftError,
          14,d.shiftError.empty() ? muted : red,false,284);
    if (button("cancelOffset",x,y+162,88,32,"Cancel")) CloseCurrentPopup();
    if ((button("applyOffset",x+184,y+162,100,32,"Apply",Check,blue,onAccent,false,d.shift != 0)
          || IsKeyPressed(ImGuiKey_Enter,false)) && d.offsetInputs()) {
        changeDraft(d);
        CloseCurrentPopup();
    }
    EndPopup();
}

void Recorder::Draft::buildText(int rate) {
    text = textSelection ? "" : std::to_string(rate)+"\n";
    const int begin = textSelection && anchor>=0 ? std::min(index,anchor) : textSelection ? index : 0;
    const int end = textSelection ? begin+selectionSize() : int(inputs.size());
    for (int i=begin;i<end;++i) {
        auto& e=inputs[i];
        text += std::to_string(e.frame);
        text += e.down ? " 1" : " 0";
        text += e.p2 ? " 1" : " 0";
        if (e.button != 1) text += e.button == 2 ? " 2" : " 3";
        text += '\n';
    }
}
bool Recorder::Draft::readText(int rate, bool slc) {
    std::istringstream input(textSelection ? std::to_string(rate)+"\n"+text : text);
    auto result = parseMacro(input,slc,false);
    if (auto* error = std::get_if<string>(&result)) textError = *error;
    else {
        auto& next = std::get<Macro>(result);
        if (next.fps != rate) textError = "Keep the first line at "+std::to_string(rate)+" TPS.";
        else if (textSelection) {
            const int first = anchor<0 ? index : std::min(anchor,index), last = first+selectionSize();
            if ((first && inputs[first-1].frame>next.events.front().frame) ||
                (last<int(inputs.size()) && inputs[last].frame<next.events.back().frame)) {
                textError = "Keep frames between adjacent inputs.";
            } else {
                inputs.erase(inputs.begin()+first,inputs.begin()+last);
                inputs.insert(inputs.begin()+first,next.events.begin(),next.events.end());
                index = first+int(next.events.size())-1;
                anchor = first==index ? -1 : first;
                textError.clear();
            }
        } else {
            inputs = std::move(next.events);
            select(std::min(index,int(inputs.size())-1));
            textError.clear();
        }
    }
    return textError.empty();
}

void Recorder::textEditor(Draft& d, float x, float top, float w, float h) {
    const auto& file = *row(editorId);
    if (d.text.empty() && d.textError.empty()) d.buildText(file.rate);
    card(x,x+w,top,h);
    x += 12;
    w -= 24;
    label(x,top+12,file.silicate() ? "Frame   Down   Player   [Button]" : "Frame   Down   Player",15,muted,true);
    SetCursorScreenPos({x,top+38});
    auto resize = [](ImGuiInputTextCallbackData* event) -> int {
        auto& buffer = *static_cast<string*>(event->UserData);
        buffer.resize(event->BufTextLen);
        event->Buf = buffer.data();
        return 0;
    };
    PushID(editorId);
    PushStyleVar(ImGuiStyleVar_FramePadding,{12,9});
    PushStyleColor(ImGuiCol_FrameBg,surface);
    if (InputTextMultiline("##macroText",d.text.data(),d.text.capacity()+1,{w,h-103},
                           ImGuiInputTextFlags_CallbackResize,resize,&d.text) && d.readText(file.rate,file.silicate()))
        changeDraft(d,true);
    PopStyleColor();
    PopStyleVar();
    PopID();
    if (d.textError.empty()) {
        label(x,top+h-51,"Down    1 press, 0 release",15,muted);
        label(x,top+h-30,"Player   0 P1, 1 P2",15,muted);
    } else {
        label(x,top+h-59,d.textError,14,red,true,w);
        if (button("restoreText",x,top+h-37,104,smallH,"Revert",Reset)) {
            d.textError.clear();
            d.buildText(file.rate);
        }
    }
}
}
