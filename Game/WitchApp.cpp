#include "WitchApp.h"
#include "../Engine/Graphics/Shader.h"

#include <cmath>
#include <cstring>
#include <iterator>

using namespace DirectX;

namespace witch
{
    namespace
    {
        struct FrameConstants
        {
            XMFLOAT4X4 viewProj;
            XMFLOAT3   lightDir;  float time;
            XMFLOAT3   lightColor; float pad0;
            XMFLOAT3   ambient;   float pad1;
        };

        struct ObjectConstants
        {
            XMFLOAT4X4 world;
            XMFLOAT4   tint;
        };
        static_assert(sizeof(ObjectConstants) % 4 == 0);
        constexpr UINT kObjectConstantCount = sizeof(ObjectConstants) / 4;

        // 기획안 7장 팔레트 (sRGB)
        constexpr uint32_t kSkyClear   = 0x91B2F7; // 맑은 하늘
        constexpr uint32_t kSoil       = 0x563E37; // 짙은 서가목
        constexpr uint32_t kSoilLight  = 0x8A6450; // 오래된 참나무
        constexpr uint32_t kGrass      = 0x909773; // 세이지 잎
        constexpr uint32_t kViolet     = 0x8367AE; // 제비꽃 꽃잎
    }

    WitchApp::WitchApp()
        : Application(AppDesc{ L"I'm a Witch — 프레임워크", 1600, 900, true })
    {
        XMFLOAT3 sky = SrgbToLinear(kSkyClear);
        m_clearColor[0] = sky.x;
        m_clearColor[1] = sky.y;
        m_clearColor[2] = sky.z;
        m_clearColor[3] = 1.0f;
    }

    void WitchApp::OnInit()
    {
        ID3D12Device* device = Gfx().Device();

        // 루트 시그니처: b0 = 프레임 상수(루트 CBV), b1 = 오브젝트 상수(루트 상수)
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants.ShaderRegister = 1;
        params[1].Constants.Num32BitValues = kObjectConstantCount;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

        D3D12_ROOT_SIGNATURE_DESC rsd{};
        rsd.NumParameters = 2;
        rsd.pParameters = params;
        rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        m_rootSignature = CreateRootSignature(device, rsd);

        const std::wstring shaderPath = AssetPath(L"Shaders\\Basic.hlsl");
        auto vs = CompileShader(shaderPath, "VSMain", "vs_5_1");
        auto ps = CompileShader(shaderPath, "PSMain", "ps_5_1");

        GraphicsPipelineDesc pd;
        pd.rootSignature = m_rootSignature.Get();
        pd.vs = vs.Get();
        pd.ps = ps.Get();
        pd.inputLayout = Vertex::kLayout;
        pd.inputLayoutCount = static_cast<UINT>(std::size(Vertex::kLayout));
        m_pipeline = CreateGraphicsPipeline(device, pd);

        // 디오라마 받침: 흙 덩어리 + 얇은 풀 윗면 (큐브 한 칸 = 가로세로 8)
        MeshData diorama = MeshGen::Box({ 0.0f, -1.6f, 0.0f }, { 4.0f, 1.5f, 4.0f }, SrgbToLinear(kSoil));
        diorama.Append(MeshGen::Box({ 0.0f, -0.05f, 0.0f }, { 4.0f, 0.06f, 4.0f }, SrgbToLinear(kGrass)));
        diorama.Append(MeshGen::Box({ 0.0f, -3.2f, 0.0f }, { 4.1f, 0.12f, 4.1f }, SrgbToLinear(kSoilLight)));
        m_diorama.Create(Gfx(), diorama);

        m_testCube.Create(Gfx(), MeshGen::Box({ 0, 0, 0 }, { 0.6f, 0.6f, 0.6f }, SrgbToLinear(kViolet)));

        m_camera.target = { 0.0f, -0.5f, 0.0f };
        m_camera.distance = 16.0f;
        LogLine(L"[witch] 시험 장면 준비 완료");
    }

    void WitchApp::OnUpdate(float dt)
    {
        Input& in = GetInput();
        if (in.WasPressed(VK_ESCAPE))
            RequestQuit();

        // 오른쪽 드래그 = 궤도 회전, Q/E = 45도 돌리기, 휠 = 확대
        if (in.IsMouseDown(MouseButton::Right))
            m_camera.Orbit(in.MouseDeltaX() * 0.006f, in.MouseDeltaY() * 0.006f);
        if (in.WasPressed('Q')) m_camera.Orbit(-XM_PIDIV4, 0.0f);
        if (in.WasPressed('E')) m_camera.Orbit(XM_PIDIV4, 0.0f);
        if (in.Wheel() != 0.0f)
            m_camera.Zoom(std::pow(0.9f, in.Wheel()));

        m_spin += dt;
    }

    void WitchApp::DrawMesh(ID3D12GraphicsCommandList* cl, const Mesh& mesh, FXMMATRIX world, const XMFLOAT4& tint)
    {
        ObjectConstants oc;
        XMStoreFloat4x4(&oc.world, XMMatrixTranspose(world));
        oc.tint = tint;
        cl->SetGraphicsRoot32BitConstants(1, kObjectConstantCount, &oc, 0);
        mesh.Draw(cl);
    }

    void WitchApp::OnRender(ID3D12GraphicsCommandList* cl)
    {
        GraphicsDevice& gfx = Gfx();

        FrameConstants fc{};
        XMMATRIX viewProj = m_camera.View() * m_camera.Projection(gfx.AspectRatio());
        XMStoreFloat4x4(&fc.viewProj, XMMatrixTranspose(viewProj));
        XMVECTOR light = XMVector3Normalize(XMVectorSet(-0.4f, -1.0f, 0.55f, 0.0f));
        XMStoreFloat3(&fc.lightDir, light);
        fc.time = static_cast<float>(GetTimer().Total());
        fc.lightColor = { 1.0f, 0.93f, 0.82f };
        fc.ambient = { 0.18f, 0.2f, 0.26f };

        auto cb = gfx.AllocateUpload(sizeof(FrameConstants));
        memcpy(cb.cpu, &fc, sizeof(fc));

        cl->SetGraphicsRootSignature(m_rootSignature.Get());
        cl->SetPipelineState(m_pipeline.Get());
        cl->SetGraphicsRootConstantBufferView(0, cb.gpu);

        const XMFLOAT4 white{ 1, 1, 1, 1 };
        DrawMesh(cl, m_diorama, XMMatrixIdentity(), white);

        XMMATRIX cube = XMMatrixRotationRollPitchYaw(m_spin * 0.7f, m_spin, 0.0f)
                      * XMMatrixTranslation(0.0f, 1.4f + 0.2f * std::sin(m_spin * 1.5f), 0.0f);
        DrawMesh(cl, m_testCube, cube, white);
    }
}
