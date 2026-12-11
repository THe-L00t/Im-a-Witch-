#include "Shader.h"
#include "GraphicsDevice.h"

namespace witch
{
    ComPtr<ID3DBlob> CompileShader(const std::wstring& path, const char* entry, const char* target)
    {
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
        ComPtr<ID3DBlob> code, errors;
        HRESULT hr = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                        entry, target, flags, 0, &code, &errors);
        if (FAILED(hr))
        {
            std::string msg = "Shader compile failed: " + WideToUtf8(path) + " (" + entry + ", " + target + ")";
            if (errors)
                msg += "\n" + std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            throw HrError(hr, msg);
        }
        return code;
    }

    ComPtr<ID3D12RootSignature> CreateRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc)
    {
        ComPtr<ID3DBlob> blob, errors;
        HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr))
        {
            std::string msg = "Root signature serialize failed";
            if (errors)
                msg += "\n" + std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            throw HrError(hr, msg);
        }
        ComPtr<ID3D12RootSignature> rs;
        WITCH_CHECK(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rs)));
        return rs;
    }

    ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(ID3D12Device* device, const GraphicsPipelineDesc& d)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = d.rootSignature;
        p.VS = { d.vs->GetBufferPointer(), d.vs->GetBufferSize() };
        if (d.ps)
            p.PS = { d.ps->GetBufferPointer(), d.ps->GetBufferSize() };
        p.InputLayout = { d.inputLayout, d.inputLayoutCount };

        auto& rt = p.BlendState.RenderTarget[0];
        rt.BlendEnable = d.alphaBlend ? TRUE : FALSE;
        rt.SrcBlend = d.alphaBlend ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_ONE;
        rt.DestBlend = d.alphaBlend ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO;
        rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE;
        rt.DestBlendAlpha = d.alphaBlend ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO;
        rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.LogicOp = D3D12_LOGIC_OP_NOOP;
        rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

        p.RasterizerState.FillMode = d.fillMode;
        p.RasterizerState.CullMode = d.cullMode;
        p.RasterizerState.FrontCounterClockwise = FALSE; // 시계 방향이 앞면 (왼손 좌표계)
        p.RasterizerState.DepthBias = 0;
        p.RasterizerState.DepthClipEnable = TRUE;

        p.DepthStencilState.DepthEnable = d.depthTest ? TRUE : FALSE;
        p.DepthStencilState.DepthWriteMask = d.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = GraphicsDevice::kRenderTargetFormat;
        p.DSVFormat = GraphicsDevice::kDepthFormat;
        p.SampleDesc.Count = 1;

        ComPtr<ID3D12PipelineState> pso;
        WITCH_CHECK(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)));
        return pso;
    }
}
