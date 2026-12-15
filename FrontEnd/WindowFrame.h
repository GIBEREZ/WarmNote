#pragma once
#include <d3d11.h>
#include <wrl/client.h>

namespace FrontEnd
{
    // 将窗口轮廓的像素覆盖率写到预乘 Alpha 交换链，供桌面合成器使用。
    class WindowFrame final
    {
      public:
        static constexpr float Radius = 18.f;
        void Init(ID3D11Device* device);
        void Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, int width, int height,
                  float scale) const;

      private:
        Microsoft::WRL::ComPtr<ID3D11VertexShader> Vertex;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> Pixel;
        Microsoft::WRL::ComPtr<ID3D11BlendState> Blend;
        Microsoft::WRL::ComPtr<ID3D11Buffer> Parameters;
    };
}
