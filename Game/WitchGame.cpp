#include "WitchGame.h"
#include "../Engine/Core/CommandLine.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>

using namespace DirectX;

namespace witch
{
    namespace
    {
        // 마녀 재질 (scene_s1.py MAT·OLC). 외곽선 0.6cm.
        gpu::GpuMaterial WitchMaterial(uint32_t baseHex, XMFLOAT3 tint, uint32_t outlineHex, float rim = 0.35f)
        {
            gpu::GpuMaterial m{};
            m.baseColor = SrgbToLinear(baseHex);
            m.baseColor2 = m.baseColor;
            m.shadowTint = tint;
            m.flags = MATERIAL_SOLID | (outlineHex ? MATERIAL_OUTLINE : 0u);
            m.rimStrength = rim;
            m.aoStrength = 1.0f;
            m.sectionColor = m.baseColor;
            m.outlineWidth = 0.006f;
            m.outlineColor = SrgbToLinear(outlineHex);
            m.noiseStretch = { 1, 1, 1 };
            m.noiseScale = 1.0f;
            m.aoDistance = 0.9f;
            m.hueShiftLit = XMConvertToRadians(10.0f);     // 회화풍 툰: 색상 이동은 소품과 같게
            m.hueShiftShade = XMConvertToRadians(10.0f);
            m.bandSoftness = 0.5f;                         // 인물은 명암 경계를 더 또렷하게 (전이 폭 절반)
            m.bounceColor = m.baseColor;
            m.brushScale = 6.0f;                           // 붓결은 약하게 (0.3), 물체 좌표에 붙는다
            m.brushAmount = 0.3f;
            m.strokeScale = 14.0f;                         // 붓 면: 인물은 작은 칸 (약 7cm)
            m.strokeAmount = 0.6f;
            m.baseColor3 = m.baseColor;
            return m;
        }
    }

    WitchGame::WitchGame()
        : Application(AppDesc{ L"I'm a Witch", 1600, 900, true })
    {
    }

    void WitchGame::OnInit()
    {
        m_renderer.Initialize(GetDevice(), AssetPath(L"Shaders\\"));
        WorldGen::Build(m_renderer, m_world, m_cube.halfSize);

        // ── 주인공
        m_witch = BuildWitch();
        const XMFLOAT3 cool{ 0.50f, 0.52f, 0.82f }, earth{ 0.66f, 0.50f, 0.72f }, skin{ 0.95f, 0.66f, 0.72f }, white{ 0.62f, 0.64f, 0.86f };
        std::map<std::string, gpu::GpuMaterial> mats;
        // 망토·모자는 팔레트의 저녁 자두 #5A4558 ("모자·망토"), 선은 먹빛 잉크 #30292D (이전 #4B3E52 / #3F3547)
        mats["cloak"]   = WitchMaterial(0x5A4558, cool, 0x30292D);
        mats["cloakin"] = WitchMaterial(0x6C5A78, cool, 0x2E2436);
        mats["hat"]     = WitchMaterial(0x503E50, cool, 0x30292D);
        mats["band"]    = WitchMaterial(0xA88462, earth, 0x4E3A2A);
        mats["skin"]    = WitchMaterial(0xF2DDCB, skin, 0x8A5A50);
        mats["hair"]    = WitchMaterial(0x5A3F3B, cool, 0x2A1C1B);
        mats["hair"].specThreshold = 0.93f;                                // 머리 하이라이트는 끊긴 점
        mats["blouse"]  = WitchMaterial(0xF1E8DC, white, 0x7A6E66);
        mats["boots"]   = WitchMaterial(0x4A3631, earth, 0x231915);
        mats["bag"]     = WitchMaterial(0x8A6248, earth, 0x3E2A20);
        mats["eye"]     = WitchMaterial(0x3A2A2E, cool, 0x1A1214, 0.0f);
        mats["lav"]     = WitchMaterial(0xA18BC9, cool, 0x4A3A66);
        mats["blush"]   = WitchMaterial(0xF2A9A0, skin, 0, 0.0f);
        mats["eyelight"] = WitchMaterial(0xFFFFFF, white, 0, 0.0f);
        mats["eyelight"].flags |= MATERIAL_EMISSIVE;
        // 붓 면: 얼굴의 작은 부위에는 넣지 않고, 피부는 약하게
        mats["eye"].strokeScale = mats["blush"].strokeScale = mats["eyelight"].strokeScale = 0.0f;
        mats["skin"].strokeAmount = 0.35f;
        mats["eyelight"].emissive = 1.0f;
        std::map<std::string, uint32_t> matIds;
        for (auto& [name, m] : mats) matIds[name] = m_renderer.AddMaterial(m);
        for (const WitchPart& p : m_witch.parts)
            m_witchParts.push_back({ m_renderer.AddMesh(p.mesh), matIds.at(p.material) });
        m_animator.SetSkeleton(&m_witch.skeleton);
        m_animator.Play(&m_witch.idle, 0.0f);

        // ── 자동 확인용 인자
        //   --time 10.7 --yaw-step 7 --pos 0.35,-0.55 --pitch 35 --distance 21 --fov 28.4 --lock-cube 0,0
        //   --anim idle|walk|gather|talk --anim-time 0.9 (그 자세로 멈춤)
        m_clock.SetHour(float(CommandLine::GetNumber(L"--time", 10.7)));
        m_camera.SetYawStep(int(CommandLine::GetNumber(L"--yaw-step", 7)));
        m_camera.pitchDeg = float(CommandLine::GetNumber(L"--pitch", m_camera.pitchDeg));
        m_camera.distance = float(CommandLine::GetNumber(L"--distance", m_camera.distance));
        m_camera.fovYDeg = float(CommandLine::GetNumber(L"--fov", m_camera.fovYDeg));
        m_renderer.settings.debugView = uint32_t(CommandLine::GetNumber(L"--debug-view", 0));
        m_renderer.settings.aoRays = uint32_t(CommandLine::GetNumber(L"--ao-rays", m_renderer.settings.aoRays));
        m_renderer.settings.useRayTracing = !CommandLine::Has(L"--no-rt");
        m_renderer.settings.outlineCrease = !CommandLine::Has(L"--no-crease");   // 안쪽 모서리 선 끄기 (비교용)
        // 셰이더 조정용: 기본값을 바꾸지 않고 시험한다
        m_renderer.settings.vividOverride = float(CommandLine::GetNumber(L"--vivid", -1.0));
        m_renderer.settings.sunEnergyOverride = float(CommandLine::GetNumber(L"--sun-energy", -1.0));
        m_renderer.settings.ambientScale = float(CommandLine::GetNumber(L"--amb-scale", 1.0));
        m_renderer.settings.bandT2Scale = float(CommandLine::GetNumber(L"--band-t2", m_renderer.settings.bandT2Scale));
        m_renderer.settings.bandSoft1 = float(CommandLine::GetNumber(L"--band-soft1", m_renderer.settings.bandSoft1));
        m_renderer.settings.bandSoft2 = float(CommandLine::GetNumber(L"--band-soft2", m_renderer.settings.bandSoft2));
        m_renderer.settings.sunSoftDeg = float(CommandLine::GetNumber(L"--sun-soft", m_renderer.settings.sunSoftDeg));
        // 그늘 표현 묶음: 기본은 밝기로 가르는 방식(아케인식). --style painterly = 색상 이동으로 가르던 이전 값 (비교용)
        if (CommandLine::Get(L"--style") == L"painterly")
        {
            m_renderer.settings.shadeDepth = 0.60f;
            m_renderer.settings.shadeChroma = 1.00f;
            m_renderer.settings.hueShiftScale = 1.0f;
            m_renderer.settings.bandTintScale = 1.0f;
            m_renderer.settings.strokeStrength = 0.0f;
            m_renderer.settings.edgeLight = 0.0f;
            m_renderer.settings.handLine = 0.0f;
            m_renderer.settings.skyPaint = 0.0f;
        }
        m_renderer.settings.shadeDepth = float(CommandLine::GetNumber(L"--shade-depth", m_renderer.settings.shadeDepth));
        m_renderer.settings.shadeChroma = float(CommandLine::GetNumber(L"--shade-chroma", m_renderer.settings.shadeChroma));
        m_renderer.settings.hueShiftScale = float(CommandLine::GetNumber(L"--hue-shift-scale", m_renderer.settings.hueShiftScale));
        m_renderer.settings.bandTintScale = float(CommandLine::GetNumber(L"--band-tint-scale", m_renderer.settings.bandTintScale));
        m_renderer.settings.strokeStrength = float(CommandLine::GetNumber(L"--stroke", m_renderer.settings.strokeStrength));
        m_renderer.settings.edgeLight = float(CommandLine::GetNumber(L"--edge-light", m_renderer.settings.edgeLight));
        m_renderer.settings.handLine = float(CommandLine::GetNumber(L"--hand-line", m_renderer.settings.handLine));
        m_renderer.settings.skyPaint = float(CommandLine::GetNumber(L"--sky-paint", m_renderer.settings.skyPaint));
        m_renderer.settings.bounceStrength = float(CommandLine::GetNumber(L"--bounce", m_renderer.settings.bounceStrength));
        m_renderer.settings.bleedStrength = float(CommandLine::GetNumber(L"--bleed", m_renderer.settings.bleedStrength));
        m_beamOverride = float(CommandLine::GetNumber(L"--beams", -1.0));   // 빛 기둥 세기 고정 (시험용, -1 = 숲 연출대로)   // 대체 경로(그림자 맵 + 화면공간 AO) 확인용
        m_camera.targetHeight = float(CommandLine::GetNumber(L"--target-height", m_camera.targetHeight));
        if (CommandLine::Has(L"--yaw-deg")) m_camera.SetYawDegrees(float(CommandLine::GetNumber(L"--yaw-deg", 0)));
        const std::wstring look = CommandLine::Get(L"--look");   // 근접 캡처: 바라보는 점을 큐브 중심에서 x,z만큼 옮김
        if (!look.empty())
            swscanf_s(look.c_str(), L"%f,%f", &m_camera.lookOffset.x, &m_camera.lookOffset.y);
        m_playerPos = { m_world.witchStart.x, 0, m_world.witchStart.y };
        m_playerYaw = m_world.witchYaw;
        const std::wstring pos = CommandLine::Get(L"--pos");
        if (!pos.empty())
            swscanf_s(pos.c_str(), L"%f,%f", &m_playerPos.x, &m_playerPos.z);
        const std::wstring lock = CommandLine::Get(L"--lock-cube");
        if (!lock.empty())
        {
            m_lockCube = true;
            swscanf_s(lock.c_str(), L"%f,%f", &m_lockedCenter.x, &m_lockedCenter.y);
        }
        const std::wstring anim = CommandLine::Get(L"--anim");
        if (!anim.empty())
        {
            const AnimationClip* c = anim == L"walk" ? &m_witch.walk : anim == L"gather" ? &m_witch.gather
                                   : anim == L"talk" ? &m_witch.talk : &m_witch.idle;
            m_animator.Play(c, 0.0f, 1.0f, true);
            if (CommandLine::Has(L"--anim-time"))
            {
                m_animator.SetTime(float(CommandLine::GetNumber(L"--anim-time", 0)));
                m_animator.Freeze(true);
            }
            m_action = c == &m_witch.gather ? Action::Gather : c == &m_witch.talk ? Action::Talk : Action::Free;
        }

        m_playerPos.y = m_world.heightfield.SampleHeight(m_playerPos.x, m_playerPos.z);
        m_cube.groundY = m_playerPos.y;
        const XMFLOAT3 focus = m_lockCube ? XMFLOAT3{ m_lockedCenter.x, m_playerPos.y, m_lockedCenter.y } : m_playerPos;
        m_cube.Follow(focus, 0.0f);
        m_camera.Update(m_cube, 1.0f);
    }

    void WitchGame::OnUpdate(float dt)
    {
        Input& in = GetInput();
        if (in.WasPressed(VK_ESCAPE)) RequestQuit();
        if (++m_frameCount > 60) m_frameTimeSum += dt;

        // 카메라: Q/E 45° 회전(8방향), 휠 확대, R/F 기울기 (30~45°)
        if (in.WasPressed('Q')) m_camera.RotateStep(-1);
        if (in.WasPressed('E')) m_camera.RotateStep(+1);
        if (in.Wheel() != 0.0f) m_camera.Zoom(std::pow(0.9f, in.Wheel()));
        if (in.IsDown('R')) m_camera.Tilt(30.0f * dt);
        if (in.IsDown('F')) m_camera.Tilt(-30.0f * dt);

        // 시간: T = 빨리 감기(×60) 켜고 끄기
        if (in.WasPressed('T')) m_timeSpeed = m_timeSpeed > 1.0f ? 1.0f : 60.0f;
        m_clock.Advance(dt, m_timeSpeed);

        // 동작: G 채집 (한 번), C 대화 (켜고 끄기)
        if (in.WasPressed('G') && m_action == Action::Free) { m_action = Action::Gather; m_animator.Play(&m_witch.gather, 0.2f, 1.0f, true); }
        if (in.WasPressed('C'))
        {
            if (m_action == Action::Talk) m_action = Action::Free;
            else if (m_action == Action::Free) { m_action = Action::Talk; m_animator.Play(&m_witch.talk, 0.3f); }
        }
        if (m_action == Action::Gather && m_animator.Finished()) m_action = Action::Free;

        // 이동: WASD (화면 기준), Shift 달리기. 채집 중에는 멈춘다.
        XMFLOAT2 move{ 0, 0 };
        const XMFLOAT2 f = m_camera.Forward(), r = m_camera.Right();
        if (in.IsDown('W')) { move.x += f.x; move.y += f.y; }
        if (in.IsDown('S')) { move.x -= f.x; move.y -= f.y; }
        if (in.IsDown('D')) { move.x += r.x; move.y += r.y; }
        if (in.IsDown('A')) { move.x -= r.x; move.y -= r.y; }
        const float len = std::sqrt(move.x * move.x + move.y * move.y);
        const bool moving = len > 0.001f && m_action != Action::Gather;
        if (moving)
        {
            if (m_action == Action::Talk) m_action = Action::Free;
            const float speed = in.IsDown(VK_SHIFT) ? 3.2f : 1.3f;
            const XMFLOAT2 ws = m_world.heightfield.WorldSize();
            const XMFLOAT2 org = m_world.heightfield.Origin();
            m_playerPos.x = std::clamp(m_playerPos.x + move.x / len * speed * dt, org.x + 5.0f, org.x + ws.x - 5.0f);
            m_playerPos.z = std::clamp(m_playerPos.z + move.y / len * speed * dt, org.y + 5.0f, org.y + ws.y - 5.0f);
            // 몸 돌리기는 부드럽게
            const float target = std::atan2(move.x, move.y);
            float d = std::remainder(target - m_playerYaw, XM_2PI);
            m_playerYaw += d * (1.0f - std::exp(-14.0f * dt));
            m_animator.Play(&m_witch.walk, 0.15f, speed / 1.1f);
        }
        else if (m_action == Action::Free)
            m_animator.Play(&m_witch.idle, 0.25f);
        m_animator.Update(dt);
        m_playerPos.y = m_world.heightfield.SampleHeight(m_playerPos.x, m_playerPos.z);

        const XMFLOAT3 focus = m_lockCube ? XMFLOAT3{ m_lockedCenter.x, m_playerPos.y, m_lockedCenter.y } : m_playerPos;
        m_cube.Follow(focus, dt);
        m_camera.Update(m_cube, dt);

        // 숲 연출: 큐브 중심의 숲 밀도(지면 지도 알파)를 1.5초에 걸쳐 따라감
        {
            const Heightfield& hf = m_world.heightfield;
            const int i = std::clamp(int(std::lround((focus.x - hf.Origin().x) / hf.CellSize())), 0, int(hf.Width()) - 1);
            const int j = std::clamp(int(std::lround((focus.z - hf.Origin().y) / hf.CellSize())), 0, int(hf.Height()) - 1);
            // 숲 연출 = 나무가 많은 곳(밀도 지도) × 실제로 수관이 닫혀 어두운 곳(잰 그늘 비율 50%→80%)
            const float closure = m_renderer.CanopyClosure();
            const float closed = std::clamp((closure - 0.4f) / 0.25f, 0.0f, 1.0f);
            const float forest = float(m_world.groundColor[size_t(j) * hf.Width() + i] >> 24) / 255.0f * closed;
            m_forestMood += (forest - m_forestMood) * (1.0f - std::exp(-dt * 5.0f));   // 약 0.6초에 확 바뀜
            if (m_firstUpdate) { m_forestMood = forest; m_firstUpdate = false; }
        }

        // 뼈 행렬 → 렌더러
        m_animator.SkinMatrices(m_boneRows);
        m_skinned.clear();
        SkinnedDraw sd;
        XMMATRIX w = XMMatrixRotationY(m_playerYaw) * XMMatrixTranslation(m_playerPos.x, m_playerPos.y, m_playerPos.z);
        MeshHandle bounds{};
        bounds.boundsCenter = { 0, 1, 0 };
        bounds.boundsRadius = 1.2f;
        sd.transform = Instance::Make(w, 0, 0, bounds);
        sd.parts = &m_witchParts;
        sd.boneRows = &m_boneRows;
        m_skinned.push_back(sd);
    }

    void WitchGame::OnRender(ID3D12GraphicsCommandList* cl)
    {
        SceneView view;
        view.cube = &m_cube;
        view.camera = &m_camera;
        view.world = &m_world.grid;
        view.skinned = &m_skinned;
        view.lighting = m_clock.ComputeLighting();
        // 숲 안 (애니메이션 연출): 그늘은 확 어둡고 차갑게, 햇빛 조각은 밝고 따뜻하게 → 그림자 형태가 또렷.
        // 밝기는 현실이 아니라 연출 값.
        const float f = m_forestMood;
        Lighting& L = view.lighting;
        auto mix = [f](float a, float b) { return a + (b - a) * f; };
        L.shadeColor = { L.shadeColor.x * mix(1.0f, 0.26f), L.shadeColor.y * mix(1.0f, 0.32f), L.shadeColor.z * mix(1.0f, 0.50f) };
        L.litColor = { L.litColor.x * mix(1.0f, 1.40f), L.litColor.y * mix(1.0f, 1.25f), L.litColor.z * mix(1.0f, 0.90f) };
        L.ambient *= mix(1.0f, 0.5f);
        L.skyTop = { L.skyTop.x * mix(1.0f, 0.75f), L.skyTop.y * mix(1.0f, 0.78f), L.skyTop.z * mix(1.0f, 0.85f) };
        L.skyMid = { L.skyMid.x * mix(1.0f, 0.75f), L.skyMid.y * mix(1.0f, 0.78f), L.skyMid.z * mix(1.0f, 0.85f) };
        L.skyBottom = { L.skyBottom.x * mix(1.0f, 0.75f), L.skyBottom.y * mix(1.0f, 0.78f), L.skyBottom.z * mix(1.0f, 0.85f) };
        m_renderer.settings.beamStrength = m_beamOverride >= 0 ? m_beamOverride : f;
        view.time = float(GetTimer().Total());
        m_renderer.Render(cl, view);
        if (m_frameCount > 60)
        {
            m_cpuBatchSum += m_renderer.Stats().cpuBatchMs;
            m_cpuRecordSum += m_renderer.Stats().cpuRecordMs;
        }
    }

    void WitchGame::OnResize(UINT width, UINT height)
    {
        m_renderer.Resize(width, height);
    }

    void WitchGame::OnShutdown()
    {
        const RenderStats& s = m_renderer.Stats();
        LogLine(L"[witch] 마지막 프레임: 보이는 인스턴스 %u, 그리기 %u, 삼각형 %llu, 게임 시각 %d일차 %.2f시",
                s.visibleInstances, s.drawCalls, static_cast<unsigned long long>(s.triangles), m_clock.Day() + 1, m_clock.Hour());
        if (m_frameCount > 61)
        {
            LogLine(L"[witch] 평균 프레임 시간 %.2f ms (%.0f fps, %u프레임)", m_frameTimeSum / (m_frameCount - 60) * 1000.0,
                    (m_frameCount - 60) / m_frameTimeSum, m_frameCount - 60);
            LogLine(L"[witch] 렌더러 CPU 평균: 묶기 %.3f ms, 프레임 기록 %.3f ms (묶기 포함)",
                    m_cpuBatchSum / (m_frameCount - 60), m_cpuRecordSum / (m_frameCount - 60));
        }
        LogLine(L"[witch] 수관 그늘 비율 %.0f%%, 빛 기둥 %zu개, 숲 연출 %.2f",
                m_renderer.CanopyClosure() * 100.0f, m_renderer.BeamCount(), m_forestMood);
        m_renderer.Shutdown();
    }

    std::wstring WitchGame::StatusText() const
    {
        const RenderStats& s = m_renderer.Stats();
        const float h = m_clock.Hour();
        const wchar_t* act = m_action == Action::Gather ? L"채집" : m_action == Action::Talk ? L"대화" : L"";
        wchar_t buf[256];
        swprintf_s(buf, L"|  %d일차 %02d:%02d%s  %s |  인스턴스 %u · 그리기 %u · 삼각형 %llu  |  G 채집 · C 대화",
                   m_clock.Day() + 1, int(h), int((h - int(h)) * 60.0f), m_timeSpeed > 1.0f ? L" ×60" : L"", act,
                   s.visibleInstances, s.drawCalls, static_cast<unsigned long long>(s.triangles));
        return buf;
    }
}
