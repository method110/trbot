#include "recorder.hpp"

namespace trbot::ui {
void Recorder::renderExtras(float x, float end, float l, float right, float y, float pitch) {
    auto& o = video.options;
    BeginDisabled(video.busy() || activePicker!=Picker::None);
    const float top=y+29, field=std::min(190.f,std::floor((end-x)*.53f));
    auto cy = [&](int row){return std::floor(top+pitch*(row+.5f));};
    label(x,y,"Audio",18,ink,true);
    if (toggle("includeAudio",end,y+9,"Include audio",o.audio)) {
        o.audio = !o.audio;
        persist();
    }
    label(l,y,"Bitrate limits",18,ink,true);
    bool target = o.control == video::TargetBitrate;
    if (toggle("useBitrate",right,y+9,"Target bitrate",target)) {
        target=!target;
        o.control = target ? video::TargetBitrate : video::ConstantQuality;
        persist();
    }
    card(x,end,top,pitch*4);
    for (int i=1;i<4;i++) divider(x,end,top+pitch*i);
    label(x+13,cy(0)-8,"Source",16,ink,true);
    string name = o.audioFile.empty() ? "Level song" : utf8(fs::path(toWide(o.audioFile)).filename());
    if (button("audioSource",end-11-field,cy(0)-14,field-36,smallH,name,Folder,surface,ink)) {
        audioError.clear();
        requestPicker(Picker::Audio);
    }
    hint(o.audioFile.empty() ? "Choose a local track instead of the level song." : o.audioFile.c_str());
    if (button("defaultAudio",end-39,cy(0)-14,28,smallH,"",Reset,soft,muted,false,!o.audioFile.empty())) {
        o.audioFile.clear();
        audioError.clear();
        persist();
    }
    hint("Use the level song.");
    BeginDisabled(!o.audio);
    label(x+13,cy(1)-8,"Volume",16,ink,true);
    if (valueSlider("audioVolume",end-field-11,cy(1),field,o.volume,0,200,0,"%")) persist();
    label(x+13,cy(2)-8,"Audio bitrate",16,ink,true);
    if (valueSlider("audioBitrate",end-field-11,cy(2),field,o.audioKbps,32,512,0," kbps")) persist();
    auto number = [&](float left,float edge,float center,const char* id,const char* title,int& v,int low,int high) {
        label(left+13,center-8,title,16,ink,true);
        SetCursorScreenPos({edge-field-11,center-14});
        SetNextItemWidth(field);
        PushStyleColor(ImGuiCol_FrameBg,surface);
        if (InputInt(id,&v,0,0,ImGuiInputTextFlags_AutoSelectAll)) v=std::clamp(v,low,high);
        if (IsItemDeactivatedAfterEdit()) {
            if (v && &v==&o.maxMbps) v=std::max(v,o.mbps);
            persist();
        }
        PopStyleColor();
    };
    number(x,end,cy(3),"##audioDelay","Delay (ms)",o.delayMs,-600000,600000);
    hint("Negative starts audio earlier.");
    EndDisabled();
    card(l,right,top,pitch*2);
    divider(l,right,top+pitch);
    BeginDisabled(!target);
    number(l,right,cy(0),"##videoMax","Max Mbps",o.maxMbps,0,1000);
    hint("0 uses automatic rate control. The maximum cannot be below the target.");
    number(l,right,cy(1),"##videoBuffer","Buffer (Mb)",o.bufferMb,0,2000);
    hint("0 sets the buffer automatically.");
    EndDisabled();
    const float lineY = top+2*pitch;
    label(l,lineY+9,"FFmpeg arguments",16,ink,true);
    if (lastArguments != o.arguments) {
        snprintf(argumentDraft,sizeof argumentDraft,"%s",o.arguments.c_str());
        lastArguments=o.arguments;
        argumentError.clear();
    }
    auto updateArguments = [&] {
        argumentError=video::argumentsError(argumentDraft);
        if (argumentError.empty()) lastArguments=o.arguments=argumentDraft;
    };
    if (button("clearArguments",right-59,lineY+5,59,23,"Clear",None,soft,muted,false,argumentDraft[0]!=0,14)) {
        argumentDraft[0]=0;
        updateArguments();
        persist();
    }
    SetCursorScreenPos({l,lineY+31});
    SetNextItemWidth(right-l);
    if (InputTextWithHint("##arguments","-preset fast -bf 2 -pix_fmt yuv420p",argumentDraft,sizeof argumentDraft))
        updateArguments();
    if (IsItemDeactivatedAfterEdit() && argumentError.empty()) persist();
    hint("Custom output options override encoder defaults.");
    auto& problem=argumentError.empty() ? audioError : argumentError;
    if (!problem.empty()) label(l,lineY+62,problem,13,red,false,right-l);
    EndDisabled();
}

void Recorder::renderProfiles(float x, float y) {
    constexpr float w = 436, h = 366;
    SetNextWindowPos({x-48,popupY(y,h)});
    SetNextWindowSize({w,h});
    if (!BeginPopup("videoProfiles",ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) return;
    shadow(x+48);
    auto pos = GetWindowPos();
    x = pos.x+16; y = pos.y;
    float r = x+w-32;
    label(x,y+13,"Render presets",18,ink,true);
    if (button("dismiss",r-24,y+10,24,24,"",Close,panel,muted)) CloseCurrentPopup();
    auto& list = video.profiles;
    auto& current = video.options;
    card(x,r,y+48,199);
    SetCursorScreenPos({x+5,y+54});
    BeginChild("profileList",{r-x-10,187},0,ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(36);
    if (list.empty()) {
        label(x+14,y+66,"No presets yet",16,ink,true);
        label(x+14,y+92,"Name your current render settings below.",15,muted);
    }
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
    for (int i=0; i<int(list.size()); ++i) {
        const auto& profile = list[i];
        const auto& o = profile.options;
        float top = GetCursorScreenPos().y;
        PushID(i);
        if (hit("profile",x+5,top,r-x-24,46)) {
            snprintf(profileName,sizeof profileName,"%s",profile.name.c_str());
            deleteProfile = false;
        }
        bool chosen = profile.name == profileName;
        if (chosen || IsItemHovered()) box(x+5,top,r-x-24,46,chosen ? selectedBg : soft,5);
        label(x+14,top+5,profile.name,16,chosen ? blue : ink,true,r-x-70);
        if (o == current) icon(Check,r-36,top+22,teal);
        label(x+14,top+25,std::to_string(o.width())+" × "+std::to_string(o.height)+"   ·   "+
                std::to_string(o.fps)+" FPS   ·   "+(o.audio ? "AAC" : "Silent")+
                (o.arguments.empty() ? "" : "   ·   Custom"),14,muted);
        PopID();
    }
    PopStyleVar();
    EndChild();
    SetCursorScreenPos({x,y+260});
    SetNextItemWidth(r-x);
    if (InputTextWithHint("##profileName","Preset name",profileName,sizeof profileName)) deleteProfile = false;
    string name = trim(profileName);
    auto found = std::find_if(list.begin(),list.end(),[&](auto& p){return fold(p.name)==fold(name);});
    bool exists = found != list.end();
    if (button("removeProfile",x,y+317,96,32,deleteProfile ? "Confirm" : "Delete",None,soft,red,false,exists)) {
        if (deleteProfile) {
            list.erase(found);
            profileName[0] = 0;
            deleteProfile = exists = false;
            persist();
        } else deleteProfile = true;
    }
    if (button("loadProfile",r-246,y+317,100,32,"Load",None,soft,ink,false,exists)) {
        current = found->options;
        argumentError.clear();
        audioError.clear();
        snprintf(argumentDraft,sizeof argumentDraft,"%s",current.arguments.c_str());
        persist();
        CloseCurrentPopup();
    }
    if (button("storeProfile",r-136,y+317,136,32,exists ? "Update preset" : "Save preset",None,blue,onAccent,
               false,!name.empty() && current.valid() && argumentError.empty())) {
        if (exists) found->options = current;
        else list.push_back({name,current});
        persist();
        CloseCurrentPopup();
    }
    EndPopup();
}
}
