// WitchApp.h — 게임 실행 파일. 지금은 프레임워크 확인용 시험 장면(디오라마 받침 + 회전 상자)만 그린다.
#pragma once

#include "../Engine/Core/Application.h"
#include "../Engine/Graphics/Camera.h"
#include "../Engine/Graphics/Mesh.h"

namespace witch
{
    class WitchApp : public Application
    {
    public:
        WitchApp();

    protected:
        void OnInit() override;
        void OnUpdate(float dt) override;
        void OnRender(ID3D12GraphicsCommandList* cl) override;

    private:
        void DrawMesh(ID3D12GraphicsCommandList* cl, const Mesh& mesh,
                      DirectX::FXMMATRIX world, const DirectX::XMFLOAT4& tint);

        ComPtr<ID3D12RootSignature> m_rootSignature;
        ComPtr<ID3D12PipelineState> m_pipeline;

        Mesh m_diorama;   // 흙 받침 + 풀 윗면
        Mesh m_testCube;

        OrbitCamera m_camera;
        float       m_spin = 0.0f;
    };
}
