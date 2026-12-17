#include "d3d11_hook.hpp"
#include "esp.hpp"
#include "imgui/imgui.h"
#include "imgui/imgui_impl_win32.h"
#include "imgui/imgui_impl_dx11.h"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace d3d11_hook {

using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags);
using ResizeBuffersFn = HRESULT(__stdcall*)(IDXGISwapChain* swapChain, UINT bufferCount, UINT width, UINT height, DXGI_FORMAT newFormat, UINT swapChainFlags);

static void** g_SwapChainVTable = nullptr;
static PresentFn g_OrigPresent = nullptr;
static ResizeBuffersFn g_OrigResizeBuffers = nullptr;

static ID3D11Device* g_Device = nullptr;
static ID3D11DeviceContext* g_Context = nullptr;
static ID3D11RenderTargetView* g_RTV = nullptr;
static HWND g_GameHwnd = nullptr;
static WNDPROC g_OrigWndProc = nullptr;
static float g_ScreenW = 0.0f;
static float g_ScreenH = 0.0f;
static bool g_ImGuiReady = false;

static LRESULT CALLBACK HookedWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_INSERT && !(lParam & 0x40000000)) {
        esp::ToggleMenu();
        return TRUE;
    }

    if (g_ImGuiReady && esp::IsMenuOpen()) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
        const ImGuiIO& io = ImGui::GetIO();
        if (io.WantCaptureMouse || io.WantCaptureKeyboard) {
            if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) return TRUE;
            if (msg == WM_INPUT || msg == WM_CHAR) return TRUE;
        }
    }

    return CallWindowProcW(g_OrigWndProc, hWnd, msg, wParam, lParam);
}

static void CreateRenderTarget(IDXGISwapChain* swapChain) {
    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer))) && backBuffer) {
        D3D11_TEXTURE2D_DESC desc{};
        backBuffer->GetDesc(&desc);
        g_ScreenW = static_cast<float>(desc.Width);
        g_ScreenH = static_cast<float>(desc.Height);
        g_Device->CreateRenderTargetView(backBuffer, nullptr, &g_RTV);
        backBuffer->Release();
    }
}

static void ReleaseRenderTarget() {
    if (g_RTV) {
        g_RTV->Release();
        g_RTV = nullptr;
    }
}

static void InitImGui(IDXGISwapChain* swapChain) {
    DXGI_SWAP_CHAIN_DESC sd{};
    if (FAILED(swapChain->GetDesc(&sd)) || !sd.OutputWindow) return;

    g_GameHwnd = sd.OutputWindow;
    g_OrigWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_GameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&HookedWndProc)));

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    if (GetFileAttributesW(L"C:\\Windows\\Fonts\\seguisb.ttf") != INVALID_FILE_ATTRIBUTES) {
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 15.0f);
    } else {
        io.Fonts->AddFontDefault();
    }

    ImGui_ImplWin32_Init(g_GameHwnd);
    ImGui_ImplDX11_Init(g_Device, g_Context);
    g_ImGuiReady = true;
}

static HRESULT __stdcall HookedPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    if (!g_Device) {
        if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_Device)))) {
            return g_OrigPresent(swapChain, syncInterval, flags);
        }
        g_Device->GetImmediateContext(&g_Context);
        CreateRenderTarget(swapChain);
        InitImGui(swapChain);
    }

    if (!g_RTV && g_Device) {
        CreateRenderTarget(swapChain);
    }

    if (g_ImGuiReady && g_RTV && g_ScreenW > 0.0f && g_ScreenH > 0.0f) {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImGui::GetIO().MouseDrawCursor = esp::IsMenuOpen();

        esp::Render(g_ScreenW, g_ScreenH);
        if (esp::IsMenuOpen()) {
            esp::RenderMenu();
        }

        ImGui::Render();
        g_Context->OMSetRenderTargets(1, &g_RTV, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    return g_OrigPresent(swapChain, syncInterval, flags);
}

static HRESULT __stdcall HookedResizeBuffers(
    IDXGISwapChain* swapChain, UINT bufferCount, UINT width, UINT height,
    DXGI_FORMAT newFormat, UINT swapChainFlags) {
    if (g_ImGuiReady) ImGui_ImplDX11_InvalidateDeviceObjects();
    ReleaseRenderTarget();
    HRESULT hr = g_OrigResizeBuffers(swapChain, bufferCount, width, height, newFormat, swapChainFlags);
    if (SUCCEEDED(hr) && g_ImGuiReady) ImGui_ImplDX11_CreateDeviceObjects();
    return hr;
}

static bool PatchVTableEntry(void** vtable, size_t index, void* hookFn, void** origFn) {
    DWORD oldProtect = 0;
    if (!VirtualProtect(&vtable[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    if (origFn) {
        *origFn = vtable[index];
    }
    vtable[index] = hookFn;
    VirtualProtect(&vtable[index], sizeof(void*), oldProtect, &oldProtect);
    return true;
}

bool Initialize() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"OARDummyWnd";
    RegisterClassExW(&wc);

    HWND dummyWnd = CreateWindowExW(
        0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
        0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);

    if (!dummyWnd) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* swapChain = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    D3D_FEATURE_LEVEL featureLevel{};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION,
        &sd, &swapChain, &device, &featureLevel, &context);

    if (FAILED(hr) || !swapChain) {
        if (device) device->Release();
        if (context) context->Release();
        DestroyWindow(dummyWnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    g_SwapChainVTable = *reinterpret_cast<void***>(swapChain);

    swapChain->Release();
    device->Release();
    context->Release();
    DestroyWindow(dummyWnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    if (!PatchVTableEntry(g_SwapChainVTable, 8, reinterpret_cast<void*>(&HookedPresent), reinterpret_cast<void**>(&g_OrigPresent))) {
        return false;
    }
    if (!PatchVTableEntry(g_SwapChainVTable, 13, reinterpret_cast<void*>(&HookedResizeBuffers), reinterpret_cast<void**>(&g_OrigResizeBuffers))) {
        PatchVTableEntry(g_SwapChainVTable, 8, reinterpret_cast<void*>(g_OrigPresent), nullptr);
        return false;
    }

    return true;
}

void Shutdown() {
    if (g_GameHwnd && g_OrigWndProc) {
        SetWindowLongPtrW(g_GameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_OrigWndProc));
        g_OrigWndProc = nullptr;
    }

    if (g_SwapChainVTable) {
        if (g_OrigPresent) {
            PatchVTableEntry(g_SwapChainVTable, 8, reinterpret_cast<void*>(g_OrigPresent), nullptr);
        }
        if (g_OrigResizeBuffers) {
            PatchVTableEntry(g_SwapChainVTable, 13, reinterpret_cast<void*>(g_OrigResizeBuffers), nullptr);
        }
    }

    if (g_ImGuiReady) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_ImGuiReady = false;
    }

    ReleaseRenderTarget();
    if (g_Context) {
        g_Context->Release();
        g_Context = nullptr;
    }
    if (g_Device) {
        g_Device->Release();
        g_Device = nullptr;
    }
}

}
