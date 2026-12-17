#pragma once
#include <d3d11.h>
#include <cstdint>
#include <string_view>

namespace renderer {

struct Color {
    float r, g, b, a;
    constexpr Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
};

bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);
void Shutdown();

void BeginFrame(float width, float height);
void EndFrame();

void DrawFilledRect(float x, float y, float w, float h, Color col);
void DrawRect(float x, float y, float w, float h, float thickness, Color col);
void DrawLine(float x1, float y1, float x2, float y2, float thickness, Color col);
void DrawText(float x, float y, Color col, std::string_view text);

}
