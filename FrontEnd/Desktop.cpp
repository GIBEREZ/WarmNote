#include "Desktop.h"
#include "PathText.h"
#include "WarmNoteResource.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <wincodec.h>
#include <algorithm>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

namespace FrontEnd
{
    namespace
    {
        void Check(HRESULT result)
        {
            if (FAILED(result))
                throw std::runtime_error("无法初始化图形资源");
        }

        // WIC 解码 PNG 和 JPEG，并给 RmlUi 提供预乘 Alpha 的 RGBA 像素。
        class RendererWin final : public RenderInterface_DX11
        {
        public:
            using RenderInterface_DX11::RenderInterface_DX11;
            Rml::TextureHandle LoadTexture(Rml::Vector2i& size, const Rml::String& path) override
            {
                ComPtr<IWICImagingFactory> factory;
                ComPtr<IWICBitmapDecoder> decoder;
                ComPtr<IWICBitmapFrameDecode> frame;
                ComPtr<IWICFormatConverter> converter;
                const auto file = RmlWin32::ConvertToUTF16(path);
                UINT width = 0, height = 0;
                if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
                    FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) ||
                    FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) ||
                    !width || !height || width > 8192 || height > 8192 ||
                    FAILED(factory->CreateFormatConverter(&converter)) ||
                    FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone,
                                                 nullptr, 0, WICBitmapPaletteTypeCustom)))
                    return {};
                std::vector<Rml::byte> pixels(width * height * 4);
                if (FAILED(converter->CopyPixels(nullptr, width * 4, UINT(pixels.size()), pixels.data())))
                    return {};
                size = {int(width), int(height)};
                return GenerateTexture({pixels.data(), pixels.size()}, size);
            }
        };
    }

    void Desktop::Init(HINSTANCE instance)
    {
        Instance = instance;
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        wchar_t path[32768]{};
        GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
        Base = fs::path(path).parent_path();
        // RML 路径保持相对，Windows 原生工作目录可包含中文。
        fs::current_path(Base);
        constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
        for (auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        {
            if (SUCCEEDED(D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1, D3D11_SDK_VERSION,
                                            &Device, nullptr, &Immediate)))
                break;
        }
        if (!Device)
            throw std::runtime_error("无法启动 Direct3D 11");
        ComPtr<IDXGIDevice> dxgi;
        Check(Device.As(&dxgi));
        Check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&Composition)));
        Frame.Init(Device.Get());
        Rml::SetSystemInterface(&System);
        Ready = Rml::Initialise();
        if (!Ready)
            throw std::runtime_error("无法初始化 RmlUi");

        GetWindowsDirectoryW(path, UINT(std::size(path)));
        const auto fonts = BackEnd::Utf8(fs::path(path) / L"Fonts") + "/";
        using namespace Rml::Style;
        auto font = [&](const char* file, const char* family, FontWeight weight) {
            return Rml::LoadFontFace(fonts + file, family, FontStyle::Normal, weight);
        };
        if (!font("msyh.ttc", "yahei", FontWeight::Normal) && !font("simhei.ttf", "yahei", FontWeight::Normal))
            throw std::runtime_error("请在系统中安装中文字体（微软雅黑或黑体）");
        font("msyhbd.ttc", "yahei", FontWeight::Bold);
        font("segoeui.ttf", "segoe", FontWeight::Normal);
        font("seguisb.ttf", "segoe", FontWeight::Bold);
        if (!font("SegoeIcons.ttf", "icons", FontWeight::Normal))
            font("segmdl2.ttf", "icons", FontWeight::Normal);
    }

    Desktop::~Desktop()
    {
        if (Ready)
            Rml::Shutdown();
    }

    void Panel::Create(Desktop& desktop, const wchar_t* title, const char* name,
                       int width, int height, bool floating, Rml::EventListener& listener)
    {
        Host = &desktop;
        Design = {width, height};
        Floating = floating;
        const wchar_t* className = floating ? L"WarmNote.Mini" : L"WarmNote.Studio";
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = desktop.Instance;
        wc.lpszClassName = className;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        // 任务栏和窗口切换器按系统尺寸从同一组图标资源中选取。
        const auto icon = [&](int width, int height) {
            return static_cast<HICON>(LoadImageW(desktop.Instance, MAKEINTRESOURCEW(IDI_WARMNOTE),
                IMAGE_ICON, GetSystemMetrics(width), GetSystemMetrics(height), LR_SHARED));
        };
        wc.hIcon = icon(SM_CXICON, SM_CYICON);
        wc.hIconSm = icon(SM_CXSMICON, SM_CYSMICON);
        wc.lpfnWndProc = Proc;
        if (!RegisterClassExW(&wc))
            throw std::runtime_error("无法注册窗口");
        const DWORD style = WS_EX_APPWINDOW | WS_EX_NOREDIRECTIONBITMAP |
                            (floating ? WS_EX_NOACTIVATE : WS_EX_ACCEPTFILES);
        Handle = CreateWindowExW(style, className, title, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX,
                                 0, 0, width, height, nullptr, nullptr, wc.hInstance, this);
        if (!Handle)
            throw std::runtime_error("无法创建窗口");
        Place(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), nullptr);

        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        Check(desktop.Device.As(&dxgi));
        Check(dxgi->GetAdapter(&adapter));
        Check(adapter->GetParent(IID_PPV_ARGS(&factory)));
        RECT client{};
        GetClientRect(Handle, &client);
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = client.right;
        desc.Height = client.bottom;
        desc.BufferCount = 2;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.SampleDesc.Count = 1;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        // 播放器和工坊各自等待合成器接收下一帧，避免滚动时积压旧画面。
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        if (SUCCEEDED(factory->CreateSwapChainForComposition(desktop.Device.Get(), &desc, nullptr, &Chain)))
        {
            ComPtr<IDXGISwapChain2> chain2;
            if (SUCCEEDED(Chain.As(&chain2)) && SUCCEEDED(chain2->SetMaximumFrameLatency(1)))
                FrameEvent = chain2->GetFrameLatencyWaitableObject();
            if (FrameEvent)
                ChainFlags = desc.Flags;
            else
                Chain.Reset();
        }
        if (!Chain)
        {
            desc.Flags = 0;
            Check(factory->CreateSwapChainForComposition(desktop.Device.Get(), &desc, nullptr, &Chain));
        }
        ComPtr<IDCompositionVisual> visual;
        Check(desktop.Composition->CreateTargetForHwnd(Handle, TRUE, &CompositionTarget));
        Check(desktop.Composition->CreateVisual(&visual));
        Check(visual->SetContent(Chain.Get()));
        Check(CompositionTarget->SetRoot(visual.Get()));
        Check(desktop.Composition->Commit());

        Renderer = std::make_unique<RendererWin>(desktop.Device.Get());
        Context = Rml::CreateContext(name, Design, Renderer.get(), &Ime);
        if (!Context)
            throw std::runtime_error("无法创建 RmlUi 上下文");
        Resize();
        Document = Context->LoadDocument(std::string("ui/") + name + ".rml");
        if (!Document)
            throw std::runtime_error("找不到界面文件，请保留程序旁的 ui 文件夹");
        Document->AddEventListener("click", &listener);
        Document->Show();
    }

    Panel::~Panel()
    {
        if (FrameEvent)
            CloseHandle(FrameEvent);
        if (Context)
        {
            Rml::RemoveContext(Context->GetName());
            Context = nullptr;
            Rml::ReleaseRenderManagers();
        }
        if (Handle)
        {
            DestroyWindow(Handle);
            UnregisterClassW(Floating ? L"WarmNote.Mini" : L"WarmNote.Studio", Host->Instance);
        }
    }

    void Panel::SetDesignSize(Rml::Vector2i size)
    {
        if (Design == size)
            return;
        RECT rect{};
        GetWindowRect(Handle, &rect);
        Design = size;
        Place(MonitorFromWindow(Handle, MONITOR_DEFAULTTONEAREST), &rect);
        Draw();
    }

    void Panel::Place(HMONITOR monitor, const RECT* suggested)
    {
        MONITORINFO info{sizeof(MONITORINFO)};
        GetMonitorInfoW(monitor, &info);
        const RECT& r = info.rcWork;
        UINT dpi = 96, dy = 96;
        GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi, &dy);
        Scale = std::min({dpi / 96.f, (r.right - r.left - 32.f) / Design.x, (r.bottom - r.top - 32.f) / Design.y});
        const int w = int(std::lround(Design.x * Scale)), h = int(std::lround(Design.y * Scale));
        const int margin = std::min(int(22 * Scale), int(r.bottom - r.top - h) / 2);
        int x = Floating ? r.right - w - margin : (r.left + r.right - w) / 2;
        int y = Floating ? r.top + margin : (r.top + r.bottom - h) / 2;
        if (suggested)
        {
            x = std::clamp(suggested->left, r.left, r.right - w);
            y = std::clamp(suggested->top, r.top, r.bottom - h);
        }
        SetWindowPos(Handle, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        NewSize = Dirty = true;
    }

    void Panel::Resize()
    {
        RECT client{};
        GetClientRect(Handle, &client);
        Size = {client.right, client.bottom};
        Host->Immediate->OMSetRenderTargets(0, nullptr, nullptr);
        Target.Reset();
        Check(Chain->ResizeBuffers(0, Size.x, Size.y, DXGI_FORMAT_UNKNOWN, ChainFlags));
        ComPtr<ID3D11Texture2D> buffer;
        Check(Chain->GetBuffer(0, IID_PPV_ARGS(&buffer)));
        Check(Host->Device->CreateRenderTargetView(buffer.Get(), nullptr, &Target));
        Renderer->SetViewport(Size.x, Size.y);
        Context->SetDensityIndependentPixelRatio(Scale);
        Context->SetDimensions(Size);
        NewSize = false;
    }

    void Panel::Draw()
    {
        if (!Dirty || !Context || IsIconic(Handle))
            return;
        Dirty = false;
        if (NewSize)
            Resize();
        Host->System.SetWindow(Handle);
        Context->Update();
        Renderer->Clear(Target.Get());
        Renderer->BeginFrame();
        Context->Render();
        Renderer->EndFrame(Target.Get());
        Host->Frame.Draw(Host->Immediate.Get(), Target.Get(), Size.x, Size.y, Scale);
        Check(Chain->Present(FrameEvent ? 1 : 0, 0));
        Dirty = Context->GetNextUpdateDelay() < 0.05;
    }

    void Panel::WaitAndDraw(Panel& player, Panel& editor, DWORD timeout)
    {
        using namespace std::chrono;
        HANDLE frames[2]{};
        Panel* panels[2]{};
        DWORD count = 0;
        for (auto* panel : {&player, &editor})
        {
            if (!panel->Dirty || !panel->Handle || !IsWindowVisible(panel->Handle) || IsIconic(panel->Handle))
                continue;
            if (panel->FrameEvent)
            {
                frames[count] = panel->FrameEvent;
                panels[count++] = panel;
                continue;
            }

            // 旧驱动不提供帧信号时，每个窗口单独定时，静止后停止刷新。
            const auto now = steady_clock::now();
            if (now >= panel->NextFallbackFrame)
            {
                panel->NextFallbackFrame = now + milliseconds(16);
                panel->Draw();
            }
            if (panel->Dirty)
            {
                const auto left = ceil<milliseconds>(panel->NextFallbackFrame - steady_clock::now());
                timeout = std::min(timeout, left.count() > 0 ? DWORD(left.count()) : 0UL);
            }
        }

        const DWORD result = MsgWaitForMultipleObjectsEx(count, count ? frames : nullptr, timeout,
                                                        QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED)
            throw std::runtime_error("等待窗口刷新失败");
        if (result < WAIT_OBJECT_0 + count)
        {
            // 首个信号已由消息等待消耗，同时检查另一个窗口，避免它一直等到下一轮。
            for (DWORD i = 0; i < count; ++i)
                if (result == WAIT_OBJECT_0 + i || WaitForSingleObject(frames[i], 0) == WAIT_OBJECT_0)
                    panels[i]->Draw();
        }
    }

    void Panel::Show()
    {
        Dirty = true;
        Draw();
        ShowWindow(Handle, Floating ? SW_SHOWNOACTIVATE : SW_RESTORE);
        if (!Floating)
            SetForegroundWindow(Handle);
    }

    bool Panel::Pin(bool enabled) const
    {
        return SetWindowPos(Handle, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE;
    }

    Rml::Element& Panel::Get(const std::string& id) const
    {
        auto* element = Document->GetElementById(id);
        if (!element)
            throw std::runtime_error("界面缺少控件 " + id);
        return *element;
    }

    void Panel::Text(const std::string& id, const std::string& value)
    {
        Get(id).SetInnerRML(Rml::StringUtilities::EncodeRml(value));
        Dirty = true;
    }

    LRESULT CALLBACK Panel::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        auto* self = reinterpret_cast<Panel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE)
        {
            self = static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self)
            return DefWindowProcW(hwnd, msg, wp, lp);

        if (msg == WM_MOUSEACTIVATE && self->Floating)
            return MA_NOACTIVATE;
        if (msg == WM_NCHITTEST)
        {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &p);
            const float x = p.x / self->Scale, y = p.y / self->Scale;
            constexpr float radius = WindowFrame::Radius;
            const float dx = std::max(0.f, radius - std::min(x, self->Design.x - x));
            const float dy = std::max(0.f, radius - std::min(y, self->Design.y - y));
            if (dx * dx + dy * dy > radius * radius)
                return HTTRANSPARENT;
            // 按实际布局区分拖动区与按钮，缩放和切换小窗后仍能点到每个控件。
            if (self->Context && self->Document)
            {
                auto* element = self->Context->GetElementAtPoint({float(p.x), float(p.y)});
                for (; element; element = element->GetParentNode())
                {
                    if (element->GetTagName() == "button" || element->GetId() == "seek" || element->GetId() == "tracks")
                        return HTCLIENT;
                    if (element->IsClassSet("topbar") || element->IsClassSet("draggable"))
                        return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        if (msg == WM_DPICHANGED && self->Handle)
        {
            auto* rect = reinterpret_cast<RECT*>(lp);
            self->Place(MonitorFromRect(rect, MONITOR_DEFAULTTONEAREST), rect);
            return 0;
        }
        if (msg == WM_SIZE && wp != SIZE_MINIMIZED)
            self->NewSize = self->Dirty = true;
        if (msg == WM_PAINT)
        {
            ValidateRect(hwnd, nullptr);
            self->Dirty = true;
            return 0;
        }
        if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE && !self->Floating))
        {
            if (self->OnClose)
                self->OnClose();
            return 0;
        }
        if (msg == WM_DROPFILES)
        {
            auto drop = reinterpret_cast<HDROP>(wp);
            wchar_t path[32768]{};
            const auto length = DragQueryFileW(drop, 0, path, UINT(std::size(path)));
            DragFinish(drop);
            if (length && self->OnDrop)
                self->OnDrop(path);
            return 0;
        }
        if (self->Context && ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
            msg == WM_MOUSELEAVE || msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR))
        {
            self->Dirty = true;
            self->Host->System.SetWindow(hwnd);
            auto* context = self->Context;
            if (msg == WM_LBUTTONDOWN)
            {
                context->ProcessMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 0);
                auto* target = context->GetHoverElement();
                // 用当前位置替换未走完的滚轮目标，避免拖动滑块时列表继续滑动。
                if (auto* list = target ? target->GetClosestScrollableContainer() : nullptr)
                    list->ScrollTo({list->GetScrollLeft(), list->GetScrollTop()}, Rml::ScrollBehavior::Smooth);
                if (target && target->GetId() == "seek" && self->OnSeek)
                {
                    self->Seeking = true;
                    SetCapture(hwnd);
                }
            }
            if (self->Seeking && (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP))
            {
                self->Seeking = msg != WM_LBUTTONUP;
                self->OnSeek(GET_X_LPARAM(lp), !self->Seeking);
                if (!self->Seeking)
                    ReleaseCapture();
                return 0;
            }
            if (!RmlWin32::WindowProcedure(context, self->Ime, hwnd, msg, wp, lp))
                return 0;
        }
        if (msg == WM_CAPTURECHANGED && self->Seeking)
        {
            self->Seeking = false;
            self->OnSeek(-1, true);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}
