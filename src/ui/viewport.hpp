#pragma once
#include <imgui_internal.h>

namespace trbot::ui {
inline void positionViewport(ImGuiContext& ctx, ImVec2 origin, float scale) {
    auto* viewport = ctx.Viewports[0];
    viewport->Pos = {-origin.x/scale,-origin.y/scale};
    viewport->UpdateWorkRect();
    ctx.DrawListSharedData.ClipRectFullscreen = viewport->GetMainRect().ToVec4();
}
}
