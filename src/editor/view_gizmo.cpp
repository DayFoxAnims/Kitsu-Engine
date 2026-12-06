#include "editor/view_gizmo.h"

#include "editor/camera.h"
#include "editor/editor_ui.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace kitsu {
namespace {

struct CompassAxis {
    int request = -1;
    Vec3 direction{0.0f};
    const char* label = "";
    ImU32 color = 0;
    const char* tooltip = "";
    f32 depth = 0.0f;
    ImVec2 screen{};
};

ImU32 axis_color(int index, bool hot) {
    switch (index) {
    case 0: // +X
        return hot ? IM_COL32(255, 108, 108, 255) : IM_COL32(223, 76, 76, 255);
    case 1: // -X
        return hot ? IM_COL32(220, 120, 120, 255) : IM_COL32(150, 62, 66, 255);
    case 2: // +Y
        return hot ? IM_COL32(120, 236, 150, 255) : IM_COL32(78, 196, 108, 255);
    case 3: // -Y
        return hot ? IM_COL32(120, 190, 140, 255) : IM_COL32(52, 128, 76, 255);
    case 4: // +Z
        return hot ? IM_COL32(132, 182, 255, 255) : IM_COL32(74, 132, 235, 255);
    default: // -Z
        return hot ? IM_COL32(110, 140, 205, 255) : IM_COL32(56, 82, 152, 255);
    }
}

ImVec2 to_imgui(const Vec2& v) {
    return ImVec2(v.x, v.y);
}

} // namespace

bool view_gizmo_draw(EditorUI& ui,
                     const EditorCamera& camera,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     bool imageHovered) {
    if (viewportSize.x < 140.0f || viewportSize.y < 140.0f) {
        return false;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    if (drawList == nullptr) {
        return false;
    }

    constexpr f32 kRadius = 52.0f;
    constexpr f32 kMargin = 14.0f;
    constexpr f32 kNodeRadius = 9.5f;
    constexpr f32 kHitRadius = 13.0f;
    constexpr f32 kCenterRadius = 12.0f;

    const Vec2 center(viewportMin.x + viewportSize.x - kMargin - kRadius -
                          kNodeRadius,
                      viewportMin.y + kMargin + kRadius + kNodeRadius);

    const Vec3 right = editor_camera_right(camera);
    const Vec3 up = editor_camera_up(camera);
    const Vec3 forward = editor_camera_forward(camera);

    std::array<CompassAxis, 6> axes{{
        {0, Vec3(1.0f, 0.0f, 0.0f), "X", 0, "Derecha", 0.0f, {}},
        {1, Vec3(-1.0f, 0.0f, 0.0f), "-X", 0, "Izquierda", 0.0f, {}},
        {2, Vec3(0.0f, 1.0f, 0.0f), "Y", 0, "Superior", 0.0f, {}},
        {3, Vec3(0.0f, -1.0f, 0.0f), "-Y", 0, "Inferior", 0.0f, {}},
        {4, Vec3(0.0f, 0.0f, 1.0f), "Z", 0, "Frontal", 0.0f, {}},
        {5, Vec3(0.0f, 0.0f, -1.0f), "-Z", 0, "Trasera", 0.0f, {}},
    }};

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool interactive = imageHovered && !camera.twoD;
    bool hovered = false;
    int hoverAxis = -1;
    f32 bestAxisDistance = 1e9f;

    for (CompassAxis& axis : axes) {
        axis.depth = glm::dot(axis.direction, forward);
        axis.color = axis_color(axis.request, false);
        const Vec2 offset(glm::dot(axis.direction, right) * kRadius,
                          -glm::dot(axis.direction, up) * kRadius);
        axis.screen = ImVec2(center.x + offset.x, center.y + offset.y);

        // Axes pointing straight at the viewer collapse into the center and are
        // left to the projection toggle to avoid overlapping hit targets.
        if (glm::length(offset) < 18.0f) {
            continue;
        }
        const f32 dx = mouse.x - axis.screen.x;
        const f32 dy = mouse.y - axis.screen.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);
        if (interactive && distance <= kHitRadius &&
            distance < bestAxisDistance) {
            bestAxisDistance = distance;
            hoverAxis = axis.request;
        }
    }

    const f32 centerDx = mouse.x - center.x;
    const f32 centerDy = mouse.y - center.y;
    const bool centerHovered =
        interactive && hoverAxis < 0 &&
        std::sqrt(centerDx * centerDx + centerDy * centerDy) <= kCenterRadius;

    if (hoverAxis >= 0) {
        axes[(size_t)hoverAxis].color = axis_color(hoverAxis, true);
    }

    // Back to front so axes facing the camera draw on top.
    std::array<size_t, 6> order{0, 1, 2, 3, 4, 5};
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return axes[a].depth > axes[b].depth;
    });

    drawList->AddCircleFilled(to_imgui(center), kRadius + 13.0f,
                              IM_COL32(14, 16, 20, 170), 40);
    drawList->AddCircle(to_imgui(center), kRadius + 13.0f,
                        IM_COL32(255, 255, 255, 30), 40, 1.2f);
    drawList->AddCircle(to_imgui(center), kRadius + 2.0f,
                        IM_COL32(255, 255, 255, 18), 40, 1.0f);

    // Center projection toggle.
    const ImU32 centerColor =
        centerHovered ? IM_COL32(255, 196, 92, 255)
                      : IM_COL32(52, 57, 66, 235);
    drawList->AddCircleFilled(to_imgui(center), kCenterRadius - 2.0f,
                              centerColor, 24);
    drawList->AddCircle(to_imgui(center), kCenterRadius - 2.0f,
                        IM_COL32(255, 255, 255, 60), 24, 1.0f);
    const char* centerLabel = camera.projectionBlend > 0.5f ? "O" : "P";
    const ImVec2 centerTextSize = ImGui::CalcTextSize(centerLabel);
    drawList->AddText(ImVec2(center.x - centerTextSize.x * 0.5f,
                             center.y - centerTextSize.y * 0.5f),
                      IM_COL32(235, 238, 244, 235), centerLabel);

    for (size_t i : order) {
        const CompassAxis& axis = axes[i];
        const Vec2 offset(axis.screen.x - center.x, axis.screen.y - center.y);
        if (glm::length(offset) < 18.0f) {
            continue;
        }

        const bool hot = axis.request == hoverAxis;
        drawList->AddCircleFilled(axis.screen, kNodeRadius + 2.5f,
                                  IM_COL32(0, 0, 0, hot ? 150 : 95), 20);
        drawList->AddCircleFilled(axis.screen, kNodeRadius, axis.color, 20);
        if (hot) {
            drawList->AddCircle(axis.screen, kNodeRadius + 2.0f,
                                IM_COL32(255, 255, 255, 235), 20, 1.8f);
        }

        const ImVec2 textSize = ImGui::CalcTextSize(axis.label);
        drawList->AddText(
            ImVec2(axis.screen.x - textSize.x * 0.5f,
                   axis.screen.y - textSize.y * 0.5f),
            IM_COL32(12, 14, 18, 235), axis.label);
    }

    if (hoverAxis >= 0) {
        hovered = true;
        ImGui::SetTooltip("%s", axes[(size_t)hoverAxis].tooltip);
        if (imageHovered &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ui.viewSnapRequest = hoverAxis;
        }
    } else if (centerHovered) {
        hovered = true;
        ImGui::SetTooltip("Perspectiva / Ortografica (Numpad 5)");
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ui.viewOrthoToggleRequest = true;
        }
    } else if (imageHovered) {
        // Hovering the empty area of the compass still blocks viewport picking.
        const f32 dx = mouse.x - center.x;
        const f32 dy = mouse.y - center.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);
        if (distance <= kRadius + 14.0f) {
            hovered = true;
        }
    }

    // Compact projection / mode indicator in the bottom-left corner.
    const bool orthographic = camera.projectionBlend > 0.5f;
    const char* mode = orthographic ? "Ortho" : "Persp";
    const char* suffix = camera.twoD ? "  |  2D" : "";
    char status[32];
    std::snprintf(status, sizeof(status), "%s%s", mode, suffix);
    const ImVec2 statusPos(viewportMin.x + 12.0f,
                           viewportMin.y + viewportSize.y - 26.0f);
    const ImVec2 statusSize = ImGui::CalcTextSize(status);
    drawList->AddRectFilled(ImVec2(statusPos.x - 7.0f, statusPos.y - 4.0f),
                            ImVec2(statusPos.x + statusSize.x + 7.0f,
                                   statusPos.y + statusSize.y + 4.0f),
                            IM_COL32(14, 16, 20, 150), 4.0f);
    drawList->AddText(statusPos, IM_COL32(214, 219, 228, 220), status);

    return hovered;
}

} // namespace kitsu
