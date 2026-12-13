#include "InGameScene.h"
#include "../../Engine/Core/CommandLine.h"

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

    void InGameScene::OnEnter(SceneContext& ctx)
    {
        if (!m_loaded)
        {
            Load(ctx);
            m_loaded = true;
        }
    }

    void InGameScene::Load(SceneContext& ctx)
    {
        // 꾸미기·시작 지형에서 넘어온 값. 아직 세계 생성과 주인공 겉모습에 쓰이지 않는다 (콘텐츠가 생기면 여기서 쓴다).
        LogLine(L"[ingame] 불러오기: 주인공 \"%s\", 시작 지형 %u", ctx.session.player.name.c_str(), ctx.session.start.index);

        WorldGen::Build(ctx.renderer, m_world, m_cube.halfSize);
        BuildPlayer(ctx.renderer);
        ApplyArguments();

        m_playerPos.y = m_world.heightfield.SampleHeight(m_playerPos.x, m_playerPos.z);
        m_cube.groundY = m_playerPos.y;
        m_cube.Follow(CubeFocus(), 0.0f);
        m_camera.Update(m_cube, 1.0f);
    }

    void InGameScene::BuildPlayer(Renderer& renderer)
    {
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
        for (auto& [name, m] : mats) matIds[name] = renderer.AddMaterial(m);
        for (const WitchPart& p : m_witch.parts)
            m_witchParts.push_back({ renderer.AddMesh(p.mesh), matIds.at(p.material) });
        m_animator.SetSkeleton(&m_witch.skeleton);
        m_animator.Play(&m_witch.idle, 0.0f);
    }

    void InGameScene::ApplyArguments()
    {
        m_clock.SetHour(float(CommandLine::GetNumber(L"--time", 10.7)));
        m_timeSpeed = float(CommandLine::GetNumber(L"--time-speed", m_timeSpeed));   // 시간 흐름 배율 (밤낮 한 바퀴를 빨리 볼 때)
        m_phase = m_clock.Phase();
        m_camera.SetYawStep(int(CommandLine::GetNumber(L"--yaw-step", 7)));
        m_camera.pitchDeg = float(CommandLine::GetNumber(L"--pitch", m_camera.pitchDeg));
        m_camera.distance = float(CommandLine::GetNumber(L"--distance", m_camera.distance));
        m_camera.fovYDeg = float(CommandLine::GetNumber(L"--fov", m_camera.fovYDeg));
        m_beamOverride = float(CommandLine::GetNumber(L"--beams", -1.0));   // 빛 기둥 세기 고정 (시험용, -1 = 숲 연출대로)
        m_freezeTime = CommandLine::GetNumber(L"--freeze-time", -1.0);         // 바람·물의 시간을 그 초에 멈춘다 (같은 그림을 다시 찍을 때)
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
        const std::wstring walk = CommandLine::Get(L"--walk-to");   // 그 자리까지 걸어간다 (큐브가 따라가며 지형을 다시 만드는 길 확인용)
        if (!walk.empty())
            m_autoWalk = swscanf_s(walk.c_str(), L"%f,%f", &m_walkTarget.x, &m_walkTarget.y) == 2;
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
    }

    XMFLOAT3 InGameScene::CubeFocus() const
    {
        return m_lockCube ? XMFLOAT3{ m_lockedCenter.x, m_playerPos.y, m_lockedCenter.y } : m_playerPos;
    }

    void InGameScene::OnUpdate(SceneContext& ctx, float dt)
    {
        if (++m_frameCount > 60) m_frameTimeSum += dt;
        m_time = m_freezeTime >= 0.0 ? m_freezeTime : m_time + dt;

        UpdateCamera(ctx.input, dt);
        UpdateClock(ctx.input, dt);
        UpdatePlayer(ctx.input, dt);

        const XMFLOAT3 focus = CubeFocus();
        m_cube.Follow(focus, dt);
        m_camera.Update(m_cube, dt);

        UpdateForestMood(ctx.renderer, focus, dt);
        SubmitPlayer();
    }

    void InGameScene::UpdateCamera(const Input& in, float dt)
    {
        // 카메라: Q/E 45° 회전(8방향), 휠 확대, R/F 기울기 (30~45°)
        if (in.WasPressed('Q')) m_camera.RotateStep(-1);
        if (in.WasPressed('E')) m_camera.RotateStep(+1);
        if (in.Wheel() != 0.0f) m_camera.Zoom(std::pow(0.9f, in.Wheel()));
        if (in.IsDown('R')) m_camera.Tilt(30.0f * dt);
        if (in.IsDown('F')) m_camera.Tilt(-30.0f * dt);
    }

    void InGameScene::UpdateClock(const Input& in, float dt)
    {
        // 시간: T = 빨리 감기(×60) 켜고 끄기, [ ] = 한 시간 뒤로 / 앞으로 (밤낮 확인용)
        if (in.WasPressed('T')) m_timeSpeed = m_timeSpeed > 1.0f ? 1.0f : 60.0f;
        if (in.WasPressed(VK_OEM_4)) m_clock.AddHours(-1.0f);
        if (in.WasPressed(VK_OEM_6)) m_clock.AddHours(+1.0f);
        m_clock.Advance(dt, m_timeSpeed);

        // 단계가 바뀌면 기록한다 (새벽 → 낮 → 해질녘 → 밤). 밤 생태·기상·수면 같은 규칙이 붙을 자리.
        const DayPhase phase = m_clock.Phase();
        if (phase != m_phase)
        {
            m_phase = phase;
            const float h = m_clock.Hour();
            LogLine(L"[clock] %d일차 %02d:%02d %s", m_clock.Day() + 1, int(h), int((h - int(h)) * 60.0f), DayPhaseName(phase));
        }
    }

    void InGameScene::UpdatePlayer(const Input& in, float dt)
    {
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
        if (m_autoWalk)   // 자동 걷기 (--walk-to): 목표 쪽으로. 다 오면 선다
        {
            move = { m_walkTarget.x - m_playerPos.x, m_walkTarget.y - m_playerPos.z };
            if (move.x * move.x + move.y * move.y <= 0.001f * 0.001f)
                m_autoWalk = false;
        }
        const float len = std::sqrt(move.x * move.x + move.y * move.y);
        const bool moving = len > 0.001f && m_action != Action::Gather;
        if (moving)
        {
            if (m_action == Action::Talk) m_action = Action::Free;
            const float speed = in.IsDown(VK_SHIFT) ? 3.2f : 1.3f;
            const XMFLOAT2 ws = m_world.heightfield.WorldSize();
            const XMFLOAT2 org = m_world.heightfield.Origin();
            const float step = m_autoWalk ? std::min(speed * dt, len) : speed * dt;   // 자동 걷기는 목표를 지나치지 않는다
            m_playerPos.x = std::clamp(m_playerPos.x + move.x / len * step, org.x + 5.0f, org.x + ws.x - 5.0f);
            m_playerPos.z = std::clamp(m_playerPos.z + move.y / len * step, org.y + 5.0f, org.y + ws.y - 5.0f);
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
    }

    void InGameScene::UpdateForestMood(const Renderer& renderer, const XMFLOAT3& focus, float dt)
    {
        // 숲 연출: 큐브 중심의 숲 밀도(지면 지도 알파)를 따라간다
        const Heightfield& hf = m_world.heightfield;
        const int i = std::clamp(int(std::lround((focus.x - hf.Origin().x) / hf.CellSize())), 0, int(hf.Width()) - 1);
        const int j = std::clamp(int(std::lround((focus.z - hf.Origin().y) / hf.CellSize())), 0, int(hf.Height()) - 1);
        // 숲 연출 = 나무가 많은 곳(밀도 지도) × 실제로 수관이 닫혀 어두운 곳(잰 그늘 비율 40%→65%)
        const float closure = renderer.CanopyClosure();
        const float closed = std::clamp((closure - 0.4f) / 0.25f, 0.0f, 1.0f);
        const float forest = float(m_world.groundColor[size_t(j) * hf.Width() + i] >> 24) / 255.0f * closed;
        m_forestMood += (forest - m_forestMood) * (1.0f - std::exp(-dt * 5.0f));   // 약 0.6초에 확 바뀜
        if (m_firstUpdate) { m_forestMood = forest; m_firstUpdate = false; }
    }

    void InGameScene::SubmitPlayer()
    {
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

    void InGameScene::OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl)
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
        ctx.renderer.settings.beamStrength = m_beamOverride >= 0 ? m_beamOverride : f;
        view.time = float(m_time);
        ctx.renderer.Render(cl, view);

        m_lastStats = ctx.renderer.Stats();
        if (m_frameCount > 60)
        {
            m_cpuBatchSum += m_lastStats.cpuBatchMs;
            m_cpuRecordSum += m_lastStats.cpuRecordMs;
        }
    }

    void InGameScene::OnShutdown(SceneContext& ctx)
    {
        const RenderStats& s = m_lastStats;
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
                ctx.renderer.CanopyClosure() * 100.0f, ctx.renderer.BeamCount(), m_forestMood);
    }

    std::wstring InGameScene::StatusText() const
    {
        const RenderStats& s = m_lastStats;
        const float h = m_clock.Hour();
        const wchar_t* act = m_action == Action::Gather ? L"채집" : m_action == Action::Talk ? L"대화" : L"";
        wchar_t buf[320];
        wchar_t speed[32] = L"";
        if (m_timeSpeed != 1.0f)
            swprintf_s(speed, L" ×%.0f", m_timeSpeed);
        swprintf_s(buf, L"|  %d일차 %02d:%02d %s%s  %s |  인스턴스 %u · 그리기 %u · 삼각형 %llu  |  G 채집 · C 대화 · T 빨리 감기 · [ ] 시각",
                   m_clock.Day() + 1, int(h), int((h - int(h)) * 60.0f), DayPhaseName(m_clock.Phase()), speed, act,
                   s.visibleInstances, s.drawCalls, static_cast<unsigned long long>(s.triangles));
        return buf;
    }
}
