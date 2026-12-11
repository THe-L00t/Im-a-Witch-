// Shader.h — HLSL 런타임 컴파일, 루트 시그니처·그래픽 파이프라인 생성 도우미.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    // 실패하면 컴파일러 메시지를 담아 예외를 던진다. target 예: "vs_5_1", "ps_5_1".
    ComPtr<ID3DBlob> CompileShader(const std::wstring& path, const char* entry, const char* target);

    ComPtr<ID3D12RootSignature> CreateRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc);

    struct GraphicsPipelineDesc
    {
        ID3D12RootSignature* rootSignature = nullptr;
        ID3DBlob* vs = nullptr;
        ID3DBlob* ps = nullptr;
        const D3D12_INPUT_ELEMENT_DESC* inputLayout = nullptr;
        UINT inputLayoutCount = 0;
        D3D12_CULL_MODE cullMode = D3D12_CULL_MODE_BACK;
        D3D12_FILL_MODE fillMode = D3D12_FILL_MODE_SOLID;
        bool depthTest = true;
        bool depthWrite = true;
        bool alphaBlend = false;
    };

    ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(ID3D12Device* device, const GraphicsPipelineDesc& desc);
}
