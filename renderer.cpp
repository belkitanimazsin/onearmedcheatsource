#include "renderer.hpp"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d3dcompiler.h>
#include <cmath>
#include <vector>

namespace renderer {

struct Vertex {
    float x, y;
    float u, v;
    float r, g, b, a;
};

struct ScreenCB {
    float width;
    float height;
    float pad[2];
};

struct GlyphInfo {
    float u0, v0, u1, v1;
    float w, h;
};

static constexpr size_t kMaxVertices = 32768;
static constexpr int kFirstChar = 32;
static constexpr int kLastChar = 126;
static constexpr int kAtlasW = 512;
static constexpr int kAtlasH = 128;

static ID3D11Device* g_Device = nullptr;
static ID3D11DeviceContext* g_Context = nullptr;
static ID3D11VertexShader* g_VS = nullptr;
static ID3D11PixelShader* g_PS = nullptr;
static ID3D11InputLayout* g_InputLayout = nullptr;
static ID3D11Buffer* g_VB = nullptr;
static ID3D11Buffer* g_CB = nullptr;
static ID3D11BlendState* g_BlendState = nullptr;
static ID3D11RasterizerState* g_RastState = nullptr;
static ID3D11DepthStencilState* g_DepthState = nullptr;
static ID3D11SamplerState* g_Sampler = nullptr;
static ID3D11ShaderResourceView* g_FontSRV = nullptr;

static std::vector<Vertex> g_Vertices;
static GlyphInfo g_Glyphs[kLastChar - kFirstChar + 1]{};
static float g_ScreenW = 1920.0f;
static float g_ScreenH = 1080.0f;

static const char* kShaderSrc = R"(
cbuffer ScreenCB : register(b0) {
    float2 ScreenSize;
    float2 Pad;
};

struct VS_IN {
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

struct PS_IN {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

PS_IN VSMain(VS_IN input) {
    PS_IN o;
    float x = (input.pos.x / ScreenSize.x) * 2.0f - 1.0f;
    float y = 1.0f - (input.pos.y / ScreenSize.y) * 2.0f;
    o.pos = float4(x, y, 0.0f, 1.0f);
    o.uv = input.uv;
    o.col = input.col;
    return o;
}

Texture2D FontTex : register(t0);
SamplerState FontSamp : register(s0);

float4 PSMain(PS_IN input) : SV_TARGET {
    if (input.uv.x < 0.0f) {
        return input.col;
    }
    float alpha = FontTex.Sample(FontSamp, input.uv).a;
    return float4(input.col.rgb, input.col.a * alpha);
}
)";

static bool BuildFontAtlas() {
    HDC hdc = CreateCompatibleDC(nullptr);
    if (!hdc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kAtlasW;
    bmi.bmiHeader.biHeight = -kAtlasH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (!bmp || !bits) {
        DeleteDC(hdc);
        return false;
    }

    HFONT font = CreateFontW(
        15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Consolas");

    HGDIOBJ oldBmp = SelectObject(hdc, bmp);
    HGDIOBJ oldFont = SelectObject(hdc, font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    ZeroMemory(bits, static_cast<size_t>(kAtlasW) * kAtlasH * 4);

    int penX = 2;
    int penY = 2;
    int rowH = 18;

    for (int c = kFirstChar; c <= kLastChar; ++c) {
        char ch = static_cast<char>(c);
        SIZE sz{};
        GetTextExtentPoint32A(hdc, &ch, 1, &sz);

        if (penX + sz.cx + 2 >= kAtlasW) {
            penX = 2;
            penY += rowH + 2;
        }

        TextOutA(hdc, penX, penY, &ch, 1);

        auto& g = g_Glyphs[c - kFirstChar];
        g.u0 = static_cast<float>(penX) / kAtlasW;
        g.v0 = static_cast<float>(penY) / kAtlasH;
        g.u1 = static_cast<float>(penX + sz.cx) / kAtlasW;
        g.v1 = static_cast<float>(penY + sz.cy) / kAtlasH;
        g.w = static_cast<float>(sz.cx);
        g.h = static_cast<float>(sz.cy);

        penX += sz.cx + 3;
    }

    // Convert grayscale brightness into alpha channel
    std::vector<uint32_t> rgba(static_cast<size_t>(kAtlasW) * kAtlasH);
    for (size_t i = 0; i < rgba.size(); ++i) {
        uint32_t px = bits[i];
        uint8_t lum = static_cast<uint8_t>(px & 0xFF);
        rgba[i] = (static_cast<uint32_t>(lum) << 24) | 0x00FFFFFFu;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = kAtlasW;
    td.Height = kAtlasH;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = rgba.data();
    initData.SysMemPitch = kAtlasW * 4;

    ID3D11Texture2D* tex = nullptr;
    HRESULT hr = g_Device->CreateTexture2D(&td, &initData, &tex);
    if (SUCCEEDED(hr) && tex) {
        g_Device->CreateShaderResourceView(tex, nullptr, &g_FontSRV);
        tex->Release();
    }

    SelectObject(hdc, oldFont);
    SelectObject(hdc, oldBmp);
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(hdc);

    return g_FontSRV != nullptr;
}

bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context) {
    g_Device = device;
    g_Context = context;
    g_Vertices.reserve(4096);

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    ID3DBlob* errBlob = nullptr;

    if (FAILED(D3DCompile(kShaderSrc, strlen(kShaderSrc), nullptr, nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vsBlob, &errBlob))) {
        if (errBlob) errBlob->Release();
        return false;
    }
    if (FAILED(D3DCompile(kShaderSrc, strlen(kShaderSrc), nullptr, nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &psBlob, &errBlob))) {
        vsBlob->Release();
        if (errBlob) errBlob->Release();
        return false;
    }

    g_Device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_VS);
    g_Device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_PS);

    D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    g_Device->CreateInputLayout(layout, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_InputLayout);

    vsBlob->Release();
    psBlob->Release();

    D3D11_BUFFER_DESC vbd{};
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.ByteWidth = static_cast<UINT>(kMaxVertices * sizeof(Vertex));
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    g_Device->CreateBuffer(&vbd, nullptr, &g_VB);

    D3D11_BUFFER_DESC cbd{};
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.ByteWidth = sizeof(ScreenCB);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    g_Device->CreateBuffer(&cbd, nullptr, &g_CB);

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    g_Device->CreateBlendState(&bd, &g_BlendState);

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.ScissorEnable = FALSE;
    rd.DepthClipEnable = FALSE;
    g_Device->CreateRasterizerState(&rd, &g_RastState);

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = FALSE;
    dsd.StencilEnable = FALSE;
    g_Device->CreateDepthStencilState(&dsd, &g_DepthState);

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    g_Device->CreateSamplerState(&sd, &g_Sampler);

    return BuildFontAtlas() && g_VS && g_PS && g_InputLayout && g_VB && g_CB;
}

void Shutdown() {
    auto safeRelease = [](auto*& p) {
        if (p) { p->Release(); p = nullptr; }
    };
    safeRelease(g_FontSRV);
    safeRelease(g_Sampler);
    safeRelease(g_DepthState);
    safeRelease(g_RastState);
    safeRelease(g_BlendState);
    safeRelease(g_CB);
    safeRelease(g_VB);
    safeRelease(g_InputLayout);
    safeRelease(g_PS);
    safeRelease(g_VS);
    g_Device = nullptr;
    g_Context = nullptr;
}

void BeginFrame(float width, float height) {
    g_ScreenW = width;
    g_ScreenH = height;
    g_Vertices.clear();
}

static void PushQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color col) {
    if (g_Vertices.size() + 6 > kMaxVertices) return;
    Vertex vtx[6] = {
        {x0, y0, u0, v0, col.r, col.g, col.b, col.a},
        {x1, y0, u1, v0, col.r, col.g, col.b, col.a},
        {x1, y1, u1, v1, col.r, col.g, col.b, col.a},
        {x0, y0, u0, v0, col.r, col.g, col.b, col.a},
        {x1, y1, u1, v1, col.r, col.g, col.b, col.a},
        {x0, y1, u0, v1, col.r, col.g, col.b, col.a},
    };
    g_Vertices.insert(g_Vertices.end(), vtx, vtx + 6);
}

void DrawFilledRect(float x, float y, float w, float h, Color col) {
    PushQuad(x, y, x + w, y + h, -1.0f, -1.0f, -1.0f, -1.0f, col);
}

void DrawRect(float x, float y, float w, float h, float thickness, Color col) {
    DrawFilledRect(x, y, w, thickness, col);
    DrawFilledRect(x, y + h - thickness, w, thickness, col);
    DrawFilledRect(x, y, thickness, h, col);
    DrawFilledRect(x + w - thickness, y, thickness, h, col);
}

void DrawLine(float x1, float y1, float x2, float y2, float thickness, Color col) {
    if (g_Vertices.size() + 6 > kMaxVertices) return;
    float dx = x2 - x1;
    float dy = y2 - y1;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) return;

    float nx = (-dy / len) * (thickness * 0.5f);
    float ny = (dx / len) * (thickness * 0.5f);

    Vertex vtx[6] = {
        {x1 + nx, y1 + ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
        {x2 + nx, y2 + ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
        {x2 - nx, y2 - ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
        {x1 + nx, y1 + ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
        {x2 - nx, y2 - ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
        {x1 - nx, y1 - ny, -1.0f, -1.0f, col.r, col.g, col.b, col.a},
    };
    g_Vertices.insert(g_Vertices.end(), vtx, vtx + 6);
}

void DrawText(float x, float y, Color col, std::string_view text) {
    auto drawPass = [&](float ox, float oy, Color c) {
        float cx = x + ox;
        float cy = y + oy;
        for (char ch : text) {
            if (ch == '\n') {
                cx = x + ox;
                cy += 16.0f;
                continue;
            }
            if (ch < kFirstChar || ch > kLastChar) {
                cx += 7.0f;
                continue;
            }
            const auto& g = g_Glyphs[ch - kFirstChar];
            PushQuad(cx, cy, cx + g.w, cy + g.h, g.u0, g.v0, g.u1, g.v1, c);
            cx += g.w;
        }
    };

    drawPass(1.0f, 1.0f, Color(0.0f, 0.0f, 0.0f, col.a * 0.85f));
    drawPass(0.0f, 0.0f, col);
}

void EndFrame() {
    if (g_Vertices.empty() || !g_Context) return;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(g_Context->Map(g_VB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, g_Vertices.data(), g_Vertices.size() * sizeof(Vertex));
        g_Context->Unmap(g_VB, 0);
    }

    if (SUCCEEDED(g_Context->Map(g_CB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = reinterpret_cast<ScreenCB*>(mapped.pData);
        cb->width = g_ScreenW;
        cb->height = g_ScreenH;
        g_Context->Unmap(g_CB, 0);
    }

    D3D11_VIEWPORT vp{};
    vp.Width = g_ScreenW;
    vp.Height = g_ScreenH;
    vp.MaxDepth = 1.0f;
    g_Context->RSSetViewports(1, &vp);

    UINT stride = sizeof(Vertex);
    UINT offset = 0;
    float blendFactor[4] = {0, 0, 0, 0};

    g_Context->IASetInputLayout(g_InputLayout);
    g_Context->IASetVertexBuffers(0, 1, &g_VB, &stride, &offset);
    g_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    g_Context->VSSetShader(g_VS, nullptr, 0);
    g_Context->VSSetConstantBuffers(0, 1, &g_CB);
    g_Context->PSSetShader(g_PS, nullptr, 0);
    g_Context->PSSetShaderResources(0, 1, &g_FontSRV);
    g_Context->PSSetSamplers(0, 1, &g_Sampler);

    g_Context->OMSetBlendState(g_BlendState, blendFactor, 0xFFFFFFFF);
    g_Context->OMSetDepthStencilState(g_DepthState, 0);
    g_Context->RSSetState(g_RastState);

    g_Context->Draw(static_cast<UINT>(g_Vertices.size()), 0);
}

}
