#include "WindowFrame.h"
#include <d3dcompiler.h>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

namespace FrontEnd
{
    namespace
    {
        // 外圆角与内圆角相差一个物理像素。圆弧处在像素中心两侧平滑过渡，
        // 直边上的第一排像素则为纯黑。无需读回 GPU 图像或重新采样文字。
        constexpr char FrameShader[] = R"(
            cbuffer Frame : register(b0) { float2 halfSize; float radius; float unused; };

            float4 VS(uint id : SV_VertexID) : SV_POSITION
            {
                return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
            }

            float4 PS(float4 pos : SV_POSITION) : SV_TARGET
            {
                float2 p = abs(pos.xy - halfSize) - halfSize + radius;
                float distance = length(max(p, 0)) + min(max(p.x, p.y), 0) - radius;
                float aa = 0.5 * max(fwidth(distance), 1.0);
                float outer = saturate(0.5 - distance / (2.0 * aa));
                float inner = saturate(0.5 - (distance + 1.0) / (2.0 * aa));
                return float4(inner, inner, inner, outer);
            }
        )";

        void Require(HRESULT result)
        {
            if (FAILED(result))
                throw std::runtime_error("无法初始化窗口圆角渲染");
        }

        ComPtr<ID3DBlob> Compile(const char* entry, const char* profile)
        {
            ComPtr<ID3DBlob> blob;
            Require(D3DCompile(FrameShader, sizeof(FrameShader) - 1, nullptr, nullptr, nullptr,
                               entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, nullptr));
            return blob;
        }
    }

    void WindowFrame::Init(ID3D11Device* device)
    {
        auto vs = Compile("VS", "vs_5_0");
        auto ps = Compile("PS", "ps_5_0");
        Require(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &Vertex));
        Require(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &Pixel));

        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth = 16;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        Require(device->CreateBuffer(&buffer, nullptr, &Parameters));

        // 颜色乘以内轮廓覆盖率，Alpha 乘以外轮廓覆盖率，二者之间即为黑边。
        D3D11_BLEND_DESC desc{};
        auto& rt = desc.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
        rt.DestBlend = D3D11_BLEND_SRC_COLOR;
        rt.DestBlendAlpha = D3D11_BLEND_SRC_ALPHA;
        rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        Require(device->CreateBlendState(&desc, &Blend));
    }

    void WindowFrame::Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                           int width, int height, float scale) const
    {
        const float data[]{width * .5f, height * .5f, Radius * scale, 0};
        context->UpdateSubresource(Parameters.Get(), 0, nullptr, data, 0, 0);
        const D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->RSSetState(nullptr);
        context->OMSetRenderTargets(1, &target, nullptr);
        context->OMSetBlendState(Blend.Get(), nullptr, UINT_MAX);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(Vertex.Get(), nullptr, 0);
        context->PSSetShader(Pixel.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, Parameters.GetAddressOf());
        context->Draw(3, 0);
        context->OMSetBlendState(nullptr, nullptr, UINT_MAX);
        context->OMSetRenderTargets(0, nullptr, nullptr);
    }
}
