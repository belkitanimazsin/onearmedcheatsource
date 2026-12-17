#pragma once
#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include <unordered_map>
#include <string>

namespace gxd {

struct Gui {
    int tabIndex = 0;
    int subtabIndex = 0;
    bool darkTheme = true;
    float anim = 1.0f;
    ImVec4 accentColor = ImVec4(0.30f, 0.49f, 1.00f, 1.00f);

    void ApplyStyle() const {
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding = 8.0f;
        s.ChildRounding = 10.0f;
        s.FrameRounding = 3.0f;
        s.GrabRounding = 3.0f;
        s.ScrollbarRounding = 4.0f;
        s.WindowBorderSize = 0.0f;
        s.ChildBorderSize = 0.0f;
        s.FrameBorderSize = 1.0f;
        s.ItemSpacing = ImVec2(8.0f, 9.0f);
        s.FramePadding = ImVec2(8.0f, 5.0f);

        if (darkTheme) {
            s.Colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.08f, 0.10f, 1.00f);
            s.Colors[ImGuiCol_ChildBg] = ImVec4(0.12f, 0.12f, 0.13f, 1.00f);
            s.Colors[ImGuiCol_Border] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
            s.Colors[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
            s.Colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.56f, 0.60f, 1.00f);
            s.Colors[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.16f, 0.18f, 1.00f);
            s.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.21f, 0.24f, 1.00f);
            s.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.24f, 0.25f, 0.29f, 1.00f);
            s.Colors[ImGuiCol_Button] = ImVec4(0.16f, 0.17f, 0.20f, 1.00f);
            s.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.21f, 0.23f, 0.28f, 1.00f);
            s.Colors[ImGuiCol_ButtonActive] = accentColor;
            s.Colors[ImGuiCol_CheckMark] = accentColor;
            s.Colors[ImGuiCol_SliderGrab] = accentColor;
            s.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.45f, 0.62f, 1.00f, 1.00f);
            s.Colors[ImGuiCol_Header] = ImVec4(accentColor.x, accentColor.y, accentColor.z, 0.35f);
            s.Colors[ImGuiCol_HeaderHovered] = ImVec4(accentColor.x, accentColor.y, accentColor.z, 0.50f);
            s.Colors[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.12f, 0.14f, 0.98f);
        } else {
            s.Colors[ImGuiCol_WindowBg] = ImVec4(0.96f, 0.96f, 0.97f, 1.00f);
            s.Colors[ImGuiCol_ChildBg] = ImVec4(0.94f, 0.94f, 0.94f, 1.00f);
            s.Colors[ImGuiCol_Border] = ImVec4(0.80f, 0.80f, 0.82f, 1.00f);
            s.Colors[ImGuiCol_Text] = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
            s.Colors[ImGuiCol_TextDisabled] = ImVec4(0.45f, 0.47f, 0.52f, 1.00f);
            s.Colors[ImGuiCol_FrameBg] = ImVec4(0.87f, 0.87f, 0.89f, 1.00f);
            s.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.82f, 0.83f, 0.86f, 1.00f);
            s.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.77f, 0.79f, 0.83f, 1.00f);
            s.Colors[ImGuiCol_Button] = ImVec4(0.87f, 0.87f, 0.89f, 1.00f);
            s.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.80f, 0.82f, 0.87f, 1.00f);
            s.Colors[ImGuiCol_ButtonActive] = accentColor;
            s.Colors[ImGuiCol_CheckMark] = accentColor;
            s.Colors[ImGuiCol_SliderGrab] = accentColor;
            s.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.20f, 0.39f, 0.90f, 1.00f);
            s.Colors[ImGuiCol_PopupBg] = ImVec4(0.94f, 0.94f, 0.95f, 0.98f);
        }
    }

    void GroupTitle(const char* name) const {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10.0f);
        ImVec4 col = darkTheme ? ImVec4(1.0f, 1.0f, 1.0f, 0.55f) : ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(name);
        ImGui::PopStyleColor();
    }

    bool Tab(const char* icon, const char* label, bool selected) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;

        ImGuiID id = window->GetID(label);
        ImVec2 pos = window->DC.CursorPos;
        ImVec2 size(ImGui::GetWindowWidth() - 10.0f, 30.0f);
        ImRect bb(pos, pos + size);

        ImGui::ItemSize(bb, ImGui::GetStyle().FramePadding.y);
        if (!ImGui::ItemAdd(bb, id)) return false;

        bool hovered = false, held = false;
        bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

        static std::unordered_map<ImGuiID, float> animMap;
        float& a = animMap[id];
        a = ImLerp(a, selected ? 1.0f : (hovered ? 0.28f : 0.0f), 0.14f);

        ImDrawList* draw = window->DrawList;
        draw->AddRectFilled(bb.Min, bb.Max,
            ImGui::GetColorU32(ImVec4(accentColor.x, accentColor.y, accentColor.z, 0.28f * a)), 5.0f);

        ImU32 col = selected
            ? ImGui::GetColorU32(accentColor)
            : IM_COL32(150, 150, 155, 255);

        ImVec2 ls = ImGui::CalcTextSize(label);
        float cy = bb.GetCenter().y - ls.y * 0.5f;
        draw->AddText(ImVec2(bb.Min.x + 10.0f, cy), col, icon);
        draw->AddText(ImVec2(bb.Min.x + 35.0f, cy), col, label);

        return pressed;
    }

    bool Subtab(const char* label, bool selected, int count) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;

        ImGuiID id = window->GetID(label);
        ImVec2 pos = window->DC.CursorPos;
        float w = ImGui::GetWindowWidth() / static_cast<float>(count);
        ImRect bb(pos, pos + ImVec2(w, ImGui::GetWindowHeight()));

        ImGui::ItemSize(bb);
        if (!ImGui::ItemAdd(bb, id)) return false;

        bool hovered = false, held = false;
        bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

        static std::unordered_map<ImGuiID, float> animMap;
        float& a = animMap[id];
        a = ImLerp(a, selected ? 1.0f : 0.0f, 0.14f);

        ImDrawList* draw = window->DrawList;
        draw->AddRectFilled(bb.Min, bb.Max,
            ImGui::GetColorU32(ImVec4(accentColor.x, accentColor.y, accentColor.z, 0.30f * a)), 4.0f);

        ImU32 col = selected
            ? ImGui::GetColorU32(accentColor)
            : ImGui::GetColorU32(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImVec2 ts = ImGui::CalcTextSize(label);
        draw->AddText(bb.GetCenter() - ts * 0.5f, col, label);

        return pressed;
    }

    void BeginGroupBox(const char* name, ImVec2 sizeArg) const {
        ImGui::BeginChild((std::string(name) + ".main").c_str(), sizeArg, false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
        ImGuiWindow* win = ImGui::GetCurrentWindow();
        ImDrawList* dl = win->DrawList;
        ImVec2 p0 = win->DC.CursorPos;
        ImVec2 sz = ImFloor(sizeArg);
        ImVec2 p1 = p0 + sz;

        ImU32 bg = darkTheme ? IM_COL32(30, 30, 33, 255) : IM_COL32(240, 240, 242, 255);
        ImU32 border = darkTheme ? IM_COL32(48, 48, 54, 255) : IM_COL32(205, 205, 210, 255);
        dl->AddRectFilled(p0, p1, bg, 10.0f);
        dl->AddRect(p0, p1, border, 10.0f);

        ImVec2 ts = ImGui::CalcTextSize(name);
        ImVec2 tpos(p0.x + (sz.x - ts.x) * 0.5f, p0.y + 8.0f);
        ImU32 tcol = darkTheme ? IM_COL32(255, 255, 255, 240) : IM_COL32(30, 30, 35, 255);
        dl->AddText(tpos, tcol, name);
        dl->AddLine(ImVec2(p0.x + 12.0f, p0.y + 28.0f), ImVec2(p1.x - 12.0f, p0.y + 28.0f), border);

        ImGui::SetCursorPos(ImVec2(12.0f, 34.0f));
        ImGui::BeginChild(name, ImVec2(sz.x - 24.0f, sz.y - 42.0f), false, ImGuiWindowFlags_NoBackground);
    }

    void EndGroupBox() const {
        ImGui::EndChild();
        ImGui::EndChild();
    }
};

inline Gui g_Gui;

}
