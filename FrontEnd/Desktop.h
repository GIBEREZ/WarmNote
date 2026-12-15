#pragma once
#include <RmlUi/Core.h>
#include <RmlUi_Platform_Win32.h>
#include <RmlUi_Renderer_DX11.h>
#include <dcomp.h>
#include <wrl/client.h>
#include "WindowFrame.h"

#include <chrono>
#include <filesystem>
#include <functional>

namespace FrontEnd
{
    namespace fs = std::filesystem;

    // 一个原生窗口对应一个 RmlUi 文档和一条交换链，两者共用 D3D 设备。
    class Desktop;
    class Panel final
    {
      public:
        HWND Handle = nullptr;
        Rml::Context* Context = nullptr;
        Rml::ElementDocument* Document = nullptr;
        bool Floating = false;
        bool Dirty = true;
        float Scale = 1;
        std::function<void()> OnClose;
        std::function<void(const std::filesystem::path&)> OnDrop;
        std::function<void(int, bool)> OnSeek;

        void Create(Desktop& desktop, const wchar_t* title, const char* name, int width, int height, bool floating,
                    Rml::EventListener& listener);
        void Draw();
        void Show();
        static void WaitAndDraw(Panel& player, Panel& editor, DWORD timeout);
        void SetDesignSize(Rml::Vector2i size);
        Rml::Element& Get(const std::string& id) const;
        void Text(const std::string& id, const std::string& value);
        bool Pin(bool enabled) const;
        ~Panel();

      private:
        static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
        void Resize();
        void Place(HMONITOR monitor, const RECT* suggested);

        Desktop* Host = nullptr;
        Rml::Vector2i Design{};
        Rml::Vector2i Size{};
        Microsoft::WRL::ComPtr<IDXGISwapChain1> Chain;
        HANDLE FrameEvent = nullptr;
        std::chrono::steady_clock::time_point NextFallbackFrame{};
        UINT ChainFlags = 0;
        Microsoft::WRL::ComPtr<IDCompositionTarget> CompositionTarget;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> Target;
        std::unique_ptr<RenderInterface_DX11> Renderer;
        TextInputMethodEditor_Win32 Ime;
        bool NewSize = false;
        bool Seeking = false;
    };

    class Desktop final
    {
      public:
        void Init(HINSTANCE instance);
        ~Desktop();
        HINSTANCE Instance = nullptr;
        Microsoft::WRL::ComPtr<ID3D11Device> Device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> Immediate;
        Microsoft::WRL::ComPtr<IDCompositionDevice> Composition;
        WindowFrame Frame;
        SystemInterface_Win32 System;
        std::filesystem::path Base;
        bool Ready = false;
    };
}
