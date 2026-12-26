#include "recorder.hpp"
#include <limits>

namespace trbot::ui {
namespace {
string seconds(double t) {
    char text[48];
    snprintf(text,sizeof text,"%.2fs",t);
    return text;
}
string metric(double n) {
    if (!std::isfinite(n)) return "Inf";
    char text[48];
    if (n>=100000) snprintf(text,sizeof text,"%.3g",n);
    else snprintf(text,sizeof text,std::abs(n-std::round(n))<1e-8 ? "%.0f" : "%.2f",n);
    return text;
}
}

void Recorder::Draft::zoomGraph(double factor, double focus) {
    const double duration=inputs.empty() ? 1. : double(inputs.back().frame)+1;
    const auto span=std::clamp(graphSpan*factor,std::min(1.,4./duration),1.);
    graphStart=std::clamp(graphStart+(graphSpan-span)*std::clamp(focus,0.,1.),0.,1.-span);
    graphSpan=span;
}

void Recorder::Draft::sampleGraph() {
    cachedStart=graphStart;
    cachedSpan=graphSpan;
    const double total=clock.seconds(inputs.empty() ? 1 : inputs.back().frame+1);
    const double left=total*graphStart, span=total*graphSpan;
    const int steps=std::clamp(int(std::min(720.,span*30)),40,720);
    graph.assign(steps+1,{});
    auto first=std::lower_bound(inputs.begin(),inputs.end(),clock.frameAt(left-1.)-1.,
        [](auto& e,double tick){return double(e.frame)<tick;});
    auto end=first;
    int running[2]{};
    auto expire=[&](double t) {
        while (first!=end && t-clock.seconds(first->frame)>=1.-1e-11) {
            if (first->down) --running[first->p2];
            ++first;
        }
    };
    auto burst=std::lower_bound(bursts.begin(),bursts.end(),left,[&](auto& b,double t){
        return clock.seconds(inputs[b.index].frame)<t;
    });
    for (int i=0;i<=steps;++i) {
        const double t=left+span*i/steps;
        auto& point=graph[i];
        auto record=[&] {
            for (int p=0;p<2;++p) point.clicks[p]=std::max(point.clicks[p],running[p]);
            point.clicks[2]=std::max(point.clicks[2],running[0]+running[1]);
        };
        while (end!=inputs.end() && clock.seconds(end->frame)<=t+1e-12) {
            expire(clock.seconds(end->frame));
            if (end->down) {
                ++running[end->p2];
                if (i>0) record();
            }
            ++end;
        }
        while (burst!=bursts.end() && clock.seconds(inputs[burst->index].frame)<=t+1e-12) {
            auto& value=point.bursts[inputs[burst->index].p2];
            value=std::max(value,burst++->value);
        }
        expire(t);
        record();
    }
    for (int p=0;p<2;++p) {
        int previous=-1;
        for (int i=0;i<=steps;++i) {
            double value=graph[i].bursts[p];
            if (!value) continue;
            if (previous>=0 && span*(i-previous)<=steps) {
                double a=graph[previous].bursts[p];
                if (std::isfinite(a) && std::isfinite(value))
                    for (int k=previous+1;k<i;++k)
                        graph[k].bursts[p]=std::lerp(a,value,double(k-previous)/(i-previous));
            }
            previous=i;
        }
    }
}

void Recorder::timewarpPopup(Draft& d,Row& file,float x,float y) {
    auto& track=file.warps;
    if (button("warps",x,y,132,controlH,"Timewarps  "+number(int(track.active().size())),None,
               track.active().empty() ? soft : selectedBg,track.active().empty() ? ink : blue,true)) {
        warpFrame=d.inputs.empty() ? 0 : d.inputs[d.index].frame;
        warpFactor=1;
        warpError.clear();
        OpenPopup("cpsWarps");
    }
    hint("Inspect detected timewarps or add a frame and factor for CPS analysis.");
    constexpr float w=394, h=356;
    SetNextWindowPos({x-55,popupY(y+controlH+8,h)});
    SetNextWindowSize({w,h});
    if (!BeginPopup("cpsWarps",ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) return;
    shadow(x+50);
    const auto pos=GetWindowPos();
    x=pos.x+15; y=pos.y;
    const float r=pos.x+w-15;
    label(x,y+13,"Timewarps",18,ink,true);
    auto sourceName=track.edited ? "Custom" : track.embedded.empty() ? "Detected" : "From file";
    label(x+111,y+15,sourceName,15,muted);
    if (button("closeWarps",r-25,y+9,25,25,"",Close,panel,muted)) CloseCurrentPopup();
    stroke(x,y+45,r,y+45);
    label(x,y+55,"Frame",15,muted,true);
    label(x+145,y+55,"Factor",15,muted,true);
    PushStyleVar(ImGuiStyleVar_FramePadding,{8,(controlH-GetFontSize())/2});
    SetCursorScreenPos({x,y+77});
    SetNextItemWidth(135);
    InputScalar("##warpFrame",ImGuiDataType_U64,&warpFrame,nullptr,nullptr,nullptr,ImGuiInputTextFlags_AutoSelectAll);
    SetCursorScreenPos({x+145,y+77});
    SetNextItemWidth(100);
    InputDouble("##warpFactor",&warpFactor,0,0,"%.6g",ImGuiInputTextFlags_AutoSelectAll);
    bool enter=IsItemDeactivatedAfterEdit() && (IsKeyPressed(ImGuiKey_Enter) || IsKeyPressed(ImGuiKey_KeypadEnter));
    PopStyleVar();
    const auto& points=track.active();
    auto at=std::lower_bound(points.begin(),points.end(),warpFrame,[](auto& w,uint64_t f){return w.frame<f;});
    const bool match=at!=points.end() && at->frame==warpFrame;
    auto save=[&](std::optional<cps::Warps> values) {
        track.edited=std::move(values);
        storeWarps(file);
        persist();
        warpError.clear();
    };
    bool apply=button("applyWarp",x+255,y+77,r-x-255,controlH,match ? "Update" : "Add",match ? Check : Plus,blue,onAccent);
    card(x,r,y+123,142);
    SetCursorScreenPos({x+4,y+127});
    BeginChild("warpList",{r-x-8,134},0,ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(32);
    if (points.empty()) {
        label(x+12,y+156,"No timewarps yet",16,ink,true);
        label(x+12,y+182,"Play the macro or add a marker above.",15,muted);
    }
    int remove=-1;
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
    ImGuiListClipper clip;
    clip.Begin(int(points.size()),32);
    while (clip.Step()) for(int i=clip.DisplayStart;i<clip.DisplayEnd;++i) {
        auto& w=points[i];
        PushID(i);
        const auto top=GetCursorScreenPos().y;
        if (hit("editWarp",x+4,top,r-x-57,31)) {
            warpFrame=w.frame;
            warpFactor=w.factor;
            warpError.clear();
        }
        if (IsItemHovered() || w.frame==warpFrame) box(x+4,top,r-x-57,31,selectedBg,5);
        label(x+11,top+7,"#"+std::to_string(w.frame),15,ink,true,125);
        label(x+151,top+7,metric(w.factor)+"×",15,teal,true,90);
        const auto time=d.clock.rate ? d.clock.seconds(w.frame) : double(w.frame)/file.rate;
        rightLabel(r-64,top+7,seconds(time),14,muted);
        if (button("removeWarp",r-49,top+3,26,26,"",Close,soft,red)) remove=i;
        SetCursorScreenPos({x+4,top+32});
        PopID();
    }
    PopStyleVar();
    EndChild();
    if (apply || enter) {
        if (!std::isfinite(warpFactor) || warpFactor<=0 || warpFactor>1000000. || warpFrame==UINT64_MAX)
            warpError="Use a valid frame and a factor in (0, 1000000].";
        else {
            auto next=points;
            if (match) next[at-points.begin()].factor=warpFactor;
            else next.insert(next.begin()+(at-points.begin()),{warpFrame,warpFactor});
            save(std::move(next));
        }
    } else if (remove>=0) {
        auto next=points;
        next.erase(next.begin()+remove);
        save(std::move(next));
    }
    label(x,y+274,warpError.empty() ? "Factors below 1 count as 1×. Set 1× to end." : warpError,
          14,warpError.empty() ? muted : red,false,r-x);
    label(x,y+313,"CPS analysis only",15,muted);
    if (button("restoreWarps",r-177,y+305,97,controlH,"Restore",Reset,soft,ink,false,track.edited.has_value()))
        save(std::nullopt);
    hint("Restore the timewarps found in this macro or detected in the level.");
    if (button("clearWarps",r-71,y+305,71,controlH,"Clear",None,soft,red,false,!track.active().empty()))
        save(cps::Warps{});
    EndPopup();
}

void Recorder::cpsPage(Draft& d, float x, float right, float top) {
    auto& file=*row(editorId);
    const auto rate=file.rate;
    const float span=right-x, cw=(span-3*gap)/4;
    const bool compact=bottom<500;
    const float h=compact ? 65 : 75;
    auto* draw=GetWindowDrawList();
    const ImU32 colors[]={blue,teal,themes[currentTheme].dark ? rgb(0xffcb74) : rgb(0xa06610)};
    const float toolbar=titleH+14;
    timewarpPopup(d,file,x+232,toolbar);
    if (button("resetCps",x+372,toolbar,80,controlH,"Reset",Reset,soft,ink)) {
        cpsLimits={};
        persist();
    }
    hint("Restore ILL limits (16 CPS, 3 per frame, 48 CPS for 5+ clicks). Keep timewarps.");
    const char* names[]={"Max CPS (1s)","Max clicks / frame","Max burst CPS","Burst clicks"};
    const char* ids[]={"##cpsLimit","##frameLimit","##burstLimit","##burstClicks"};
    int* fields[]={&cpsLimits.second,&cpsLimits.frame,&cpsLimits.burst,&cpsLimits.clicks};
    for (int i=0;i<4;i++) {
        const float left=x+i*(cw+gap);
        card(left,left+cw,top,h);
        label(left+11,top+7,names[i],15,muted,true);
        SetCursorScreenPos({left+10,top+h-35});
        SetNextItemWidth(std::min(cw*.43f,86.f));
        PushStyleColor(ImGuiCol_FrameBg,surface);
        if (InputInt(ids[i],fields[i],0,0,ImGuiInputTextFlags_AutoSelectAll))
            *fields[i]=std::max(i==3 ? 2 : 1,*fields[i]);
        if (IsItemDeactivatedAfterEdit()) persist();
        PopStyleColor();
    }
    auto& warps=file.warps.active();
    if (!d.cpsReady || d.limits!=cpsLimits || d.clock.rate!=rate || d.clock.warps!=warps)
        d.countClicks(rate,cpsLimits,warps);
    const double peaks[]={double(std::max(d.peak[0],d.peak[1])),double(d.maxPerFrame),
                          std::max(d.peakBurst[0],d.peakBurst[1])};
    for (int i=0;i<3;i++) {
        const auto value=peaks[i];
        const string text=metric(value);
        rightLabel(x+(i+1)*cw+i*gap-11,top+h-29,(widthOf(text,15,true)<40 ? "Peak " : "")+text,
                   15,value>*fields[i]+1e-8 ? red : ink,true);
    }
    const bool ill=cpsLimits==cps::Limits{};
    rightLabel(right-12,top+h-29,ill ? "ILL" : "Custom",15,ill ? teal : gold,true);
    const double duration=d.clock.seconds(d.inputs.empty()?1:d.inputs.back().frame+1);
    const float plotTop=top+h+9,base=bottom-57;
    const float l=x+49,r=right-37,a=plotTop+53,b=base-30;
    card(x,right,plotTop,base-plotTop);
    const float cy=plotTop+21;
    if (button("chartSecond",x+9,cy-13,48,26,"CPS",None,burstChart ? panel : selectedBg,burstChart ? muted : blue))
        burstChart=false;
    if (button("chartBurst",x+60,cy-13,56,26,"Burst",None,burstChart ? selectedBg : panel,burstChart ? blue : muted))
        burstChart=true;
    hint("Highest rate of any qualifying series ending at each click.");
    auto toggleLine = [&](const char* id, const char* text, float offset, float w, ImU32 color, bool& on) {
        const float left=x+offset;
        if (hit(id,left,cy-13,w,26)) on=!on;
        if (IsItemHovered()) box(left,cy-13,w,26,soft,5);
        if (on) draw->AddCircleFilled({left+10,cy},4,color);
        else draw->AddCircle({left+10,cy},4,muted,12,1.2f);
        label(left+20,cy-8,text,15,on ? ink : muted,true);
    };
    toggleLine("cpsP1","P1",125,48,colors[0],cpsLines[0]);
    hint(("P1   "+number(d.presses[0])+" clicks   ·   "+number(d.peak[0])+" CPS").c_str());
    toggleLine("cpsP2","P2",173,48,colors[1],cpsLines[1]);
    hint(("P2   "+number(d.presses[1])+" clicks   ·   "+number(d.peak[1])+" CPS").c_str());
    if (!burstChart) toggleLine("cpsSum","Sum",221,60,colors[2],cpsLines[2]);
    toggleLine("cpsThreshold","Limit",burstChart ? 221 : 281,63,red,cpsShowLimit);
    const bool zoomed = d.graphSpan<1.;
    if (button("cpsOut",right-161,cy-13,30,26,"",Minus,soft,ink,false,zoomed)) d.zoomGraph(1.5,.5);
    char zoomText[24];
    snprintf(zoomText,sizeof zoomText,"%.2g×",1./d.graphSpan);
    if (button("cpsFit",right-125,cy-13,78,26,zoomed ? zoomText : "Fit",Expand,
               zoomed ? selectedBg : soft,zoomed ? blue : muted)) {
        d.graphSpan=1.;
        d.graphStart=0.;
    }
    hint("Reset horizontal zoom");
    if (button("cpsIn",right-41,cy-13,30,26,"",Plus,soft,ink)) d.zoomGraph(1/1.5,.5);
    const auto& io=GetIO();
    const float t=std::clamp((io.MousePos.x-l)/(r-l),0.f,1.f);
    const bool clicked=hit("cpsGraph",l,a,r-l,b-a);
    const bool hover=IsItemHovered();
    if (hover && io.MouseWheel) {
        if (io.KeyShift) d.graphStart=std::clamp(d.graphStart-io.MouseWheel*d.graphSpan*.1,0.,1.-d.graphSpan);
        else d.zoomGraph(std::pow(1.4,-io.MouseWheel),t);
    }
    if (IsItemActivated()) d.panning=false;
    if (IsItemActive() && IsMouseDragging(0,3) && d.graphSpan<1.) {
        d.panning=true;
        d.graphStart=std::clamp(d.graphStart-io.MouseDelta.x/(r-l)*d.graphSpan,0.,1.-d.graphSpan);
        SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (d.graphStart!=d.cachedStart || d.graphSpan!=d.cachedSpan) d.sampleGraph();
    const auto limit=burstChart ? cpsLimits.burst : cpsLimits.second;
    const auto lines=burstChart ? 2 : 3;
    auto value=[&](int i,int p)->double {
        return burstChart ? d.graph[i].bursts[p] : d.graph[i].clicks[p];
    };
    double high=cpsShowLimit ? limit : 1;
    for (int p=0;p<lines;++p) if (cpsLines[p]) {
        const auto peak=burstChart ? d.peakBurst[p] : p==2 ? d.combinedPeak : d.peak[p];
        if (std::isfinite(peak)) high=std::max(high,peak);
        else {
            high=std::max(high,2.*limit);
            for (auto& sample:d.graph) if (std::isfinite(sample.bursts[p])) high=std::max(high,sample.bursts[p]);
        }
    }
    const double step=std::max(1.,std::ceil((high+1.)/4));
    auto Y=[&](double v){return b-float(std::min(v/(4*step),1.))*(b-a);};
    for (int i=0;i<=4;++i) {
        float py=Y(i*step);
        stroke(l,py,r,py,line);
        rightLabel(l-9,py-7,metric(i*step),13,muted);
        float px=std::lerp(l,r,i/4.f);
        double tm=(d.graphStart+d.graphSpan*i/4)*duration;
        string text=seconds(tm);
        if (duration*d.graphSpan<.04)
            text="#"+std::to_string(uint64_t(std::min(d.clock.frameAt(tm),double(UINT64_MAX-2048))));
        const float room=(r-l)/4-4;
        label(std::clamp(px-widthOf(text,13)/2,x+6,right-6-std::min(room,widthOf(text,13))),b+8,text,13,muted,false,room);
    }
    hint("Wheel to zoom, drag to pan, click to jump to the nearest input.");
    float previousMarker=l-12;
    for (size_t j=0;j<warps.size();++j) {
        const auto ratio=(d.clock.starts[j]/duration-d.graphStart)/d.graphSpan;
        if (ratio<0 || ratio>1) continue;
        const auto px=std::lerp(l,r,float(ratio));
        if (px<previousMarker+3) continue;
        previousMarker=px;
        stroke(px,a,px,b,alpha(violet,140));
        draw->AddTriangleFilled({px-4,a},{px+4,a},{px,a+6},violet);
        if (hover && std::abs(io.MousePos.x-px)<5)
            tooltip("Timewarp   #"+std::to_string(warps[j].frame)+"   "+metric(warps[j].factor)+"x");
    }
    const int n=int(d.graph.size())-1;
    auto X=[&](int i){return std::lerp(l,r,float(i)/n);};
    for (int p=0;p<lines;++p) {
        if (!cpsLines[p] || !(p==2 ? d.combinedPeak : d.presses[p])) continue;
        auto color=colors[p];
        for (int i=1;i<=n;++i) {
            float x0=X(i-1), x1=X(i);
            float y0=Y(value(i-1,p)),y1=Y(value(i,p));
            draw->AddQuadFilled({x0,y0},{x1,y1},{x1,b},{x0,b},alpha(color,26));
            stroke(x0,y0,x1,y1,color,1.9f);
        }
    }
    if (cpsShowLimit)
        for (float j=l;j<r;j+=10) stroke(j,Y(limit),std::min(j+5,r),Y(limit),red,1.5f);
    if (d.graphSpan<1.) {
        box(l,base-5,r-l,3,line,1);
        box(l+float(d.graphStart)*(r-l),base-5,std::max(2.f,float(d.graphSpan)*(r-l)),3,blue,1);
    }
    const int index=int(std::round(n*t));
    const auto position=(d.graphStart+d.graphSpan*t)*duration;
    const float cx=X(index);
    string info=hover ? seconds(position) : "Peak";
    if (hover) stroke(cx,a,cx,b,handle);
    for (int p=0;p<lines;++p) if (cpsLines[p]) {
        const double count=hover ? value(index,p) : burstChart ? d.peakBurst[p] : p==2 ? d.combinedPeak : d.peak[p];
        if (hover) draw->AddCircleFilled({cx,Y(count)},4,colors[p]);
        info+=string(p==0 ? "   P1 " : p==1 ? "   P2 " : "   Sum ")+metric(count);
    }
    const float legend=burstChart ? 292 : 352;
    label(x+legend,cy-7,info,14,ink,true,span-legend-169);
    auto go=[&](int event) {
        d.select(event);
        d.mode=EditMode::Table;
    };
    if (clicked && !d.panning && !d.inputs.empty()) {
        auto it=std::lower_bound(d.inputs.begin(),d.inputs.end(),position,
            [&](const Event& e,double time){return d.clock.seconds(e.frame)<time;});
        if (it==d.inputs.end() || (it!=d.inputs.begin() &&
            position-d.clock.seconds((it-1)->frame)<d.clock.seconds(it->frame)-position)) --it;
        go(int(it-d.inputs.begin()));
    }
    const float y=base+13;
    if (d.breaks.empty()) {
        icon(Check,x+8,y+13,teal);
        label(x+24,y+5,ill ? "Within ILL CPS limits" : "Within custom limits",15,muted,true);
    } else {
        const auto& group=d.breaks[d.currentBreak];
        auto& e=d.inputs[group.index];
        const string rule=group.rule==cps::Rule::Burst ? "Burst" : group.rule==cps::Rule::FrameCount ? "Frame" : "CPS";
        const int cap=group.rule==cps::Rule::Burst ? cpsLimits.burst :
                      group.rule==cps::Rule::FrameCount ? cpsLimits.frame : cpsLimits.second;
        const auto description=rule+"   "+number(d.currentBreak+1)+" / "+number(int(d.breaks.size()))+
              (e.p2 ? "     P2" : "     P1")+"    "+seconds(d.clock.seconds(e.frame))+"   ·   #"+
              std::to_string(e.frame)+"   ·   "+metric(group.peak)+" > "+number(cap);
        label(x,y+5,description,15,red,true,span-187);
        if (IsMouseHoveringRect({x,y},{right-180,y+28}))
            tooltip("Frames "+std::to_string(d.inputs[group.first].frame)+"–"+std::to_string(d.inputs[group.last].frame)+
                    "   ·   "+number(group.hits)+(group.hits==1 ? " violation" : " violations"));
        if (button("prevBreak",right-172,y,34,smallH,"",StepLeft,soft,ink,false,d.currentBreak>0)) --d.currentBreak;
        if (button("nextBreak",right-130,y,34,smallH,"",StepRight,soft,ink,false,d.currentBreak+1<int(d.breaks.size()))) ++d.currentBreak;
        if (button("jumpBreak",right-88,y,88,smallH,"Jump",None,selectedBg,blue)) go(group.index);
    }
}
}
