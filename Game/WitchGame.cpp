#include "WitchGame.h"
#include "../Engine/Core/CommandLine.h"
#include "Scenes/CustomizeScene.h"
#include "Scenes/InGameScene.h"
#include "Scenes/TitleScene.h"
#include "Scenes/WorldSelectScene.h"

#include <algorithm>
#include <filesystem>

namespace witch
{
    WitchGame::WitchGame()
        : Application(AppDesc{ L"I'm a Witch", 1920, 1080, true })
    {
    }

    SceneContext WitchGame::Context()
    {
        return SceneContext{ GetDevice(), m_renderer, GetInput(), GetTimer(), m_scenes, m_session };
    }

    void WitchGame::OnInit()
    {
        m_renderer.Initialize(GetDevice(), AssetPath(L"Shaders\\"));
        ApplyRenderArguments();
        LoadBrushStrokes();

        m_scenes.Register(std::make_unique<TitleScene>());
        m_scenes.Register(std::make_unique<CustomizeScene>());
        m_scenes.Register(std::make_unique<WorldSelectScene>());
        m_scenes.Register(std::make_unique<InGameScene>());

        // 시작 씬. 타이틀·커스터마이징·"우리 마을은 어디에...?"는 아직 뼈대뿐이라 기본은 인게임이다.
        const std::wstring start = CommandLine::Get(L"--scene");
        m_scenes.Request(start == L"title" ? SceneId::Title : start == L"customize" ? SceneId::Customize
                       : start == L"world" ? SceneId::WorldSelect : SceneId::InGame);
        m_tourInterval = uint32_t(CommandLine::GetNumber(L"--scene-tour", 0));
    }

    // 붓 자국 그림: Assets/Textures/BrushStrokes 의 stroke_*.png 와 grunge_*.png (하위 폴더는 읽지 않는다).
    // 사용자가 후보에서 별로인 것을 지워 추린 폴더다 — 남은 파일이 곧 목록이다. 폴더가 없거나 비어 있으면 붓 면은 이전처럼 각진 칸으로 칠해진다.
    void WitchGame::LoadBrushStrokes()
    {
        const std::wstring dir = AssetDirectory(L"Textures\\BrushStrokes");
        if (dir.empty())
            return;
        std::vector<std::wstring> files;
        for (const auto& entry : std::filesystem::directory_iterator(dir))
        {
            const std::wstring name = entry.path().filename().wstring();
            if (entry.is_regular_file() && entry.path().extension() == L".png" && (name.rfind(L"stroke_", 0) == 0 || name.rfind(L"grunge_", 0) == 0))
                files.push_back(entry.path().wstring());
        }
        std::sort(files.begin(), files.end());   // 순서를 고정한다 (칸이 고르는 번호가 실행마다 같게)
        std::vector<TextureData> strokes;
        for (const std::wstring& file : files)
        {
            TextureData t = LoadTextureFile(file);
            t.srgb = false;
            if (!strokes.empty() && (t.width != strokes[0].width || t.height != strokes[0].height))
            {
                LogLine(L"[witch] 붓 자국 그림의 크기가 달라 건너뜀: %s (%ux%u)", file.c_str(), t.width, t.height);
                continue;
            }
            strokes.push_back(std::move(t));
        }
        m_renderer.SetBrushStrokes(strokes);
    }

    void WitchGame::ApplyRenderArguments()
    {
        // 자동 확인·셰이더 조정용: 기본값을 바꾸지 않고 시험한다
        RenderSettings& s = m_renderer.settings;
        s.debugView = uint32_t(CommandLine::GetNumber(L"--debug-view", 0));
        s.aoRays = uint32_t(CommandLine::GetNumber(L"--ao-rays", s.aoRays));
        s.useRayTracing = !CommandLine::Has(L"--no-rt");            // 대체 경로(그림자 맵 + 화면공간 AO) 확인용
        s.outlineCrease = !CommandLine::Has(L"--no-crease");   // 안쪽 모서리 선 끄기 (비교용)
        s.vividOverride = float(CommandLine::GetNumber(L"--vivid", -1.0));
        s.sunEnergyOverride = float(CommandLine::GetNumber(L"--sun-energy", -1.0));
        s.ambientScale = float(CommandLine::GetNumber(L"--amb-scale", 1.0));
        s.bandT2Scale = float(CommandLine::GetNumber(L"--band-t2", s.bandT2Scale));
        s.bandSoft1 = float(CommandLine::GetNumber(L"--band-soft1", s.bandSoft1));
        s.bandSoft2 = float(CommandLine::GetNumber(L"--band-soft2", s.bandSoft2));
        s.sunSoftDeg = float(CommandLine::GetNumber(L"--sun-soft", s.sunSoftDeg));
        // 그늘 표현 묶음: 기본은 밝기로 가르는 방식(아케인식). --style painterly = 색상 이동으로 가르던 이전 값 (비교용)
        if (CommandLine::Get(L"--style") == L"painterly")
        {
            s.shadeDepth = 0.60f;
            s.shadeChroma = 1.00f;
            s.hueShiftScale = 1.0f;
            s.bandTintScale = 1.0f;
            s.strokeStrength = 0.0f;
            s.edgeLight = 0.0f;
            s.handLine = 0.0f;
            s.skyPaint = 0.0f;
        }
        s.shadeDepth = float(CommandLine::GetNumber(L"--shade-depth", s.shadeDepth));
        s.shadeChroma = float(CommandLine::GetNumber(L"--shade-chroma", s.shadeChroma));
        s.hueShiftScale = float(CommandLine::GetNumber(L"--hue-shift-scale", s.hueShiftScale));
        s.bandTintScale = float(CommandLine::GetNumber(L"--band-tint-scale", s.bandTintScale));
        s.strokeStrength = float(CommandLine::GetNumber(L"--stroke", s.strokeStrength));
        s.edgeLight = float(CommandLine::GetNumber(L"--edge-light", s.edgeLight));
        s.handLine = float(CommandLine::GetNumber(L"--hand-line", s.handLine));
        s.skyPaint = float(CommandLine::GetNumber(L"--sky-paint", s.skyPaint));
        s.strokeTexture = float(CommandLine::GetNumber(L"--stroke-tex", s.strokeTexture));   // 0 = 붓 자국 그림 끔 (각진 칸, 비교용)
        s.starStrength = float(CommandLine::GetNumber(L"--stars", s.starStrength));
        s.bounceStrength = float(CommandLine::GetNumber(L"--bounce", s.bounceStrength));
        s.bleedStrength = float(CommandLine::GetNumber(L"--bleed", s.bleedStrength));
        // 목표 프레임과 품질 단계 (확인용): --target-fps 0 = 자동 조절 끔, --quality N = 그 단계로 고정
        const double fps = CommandLine::GetNumber(L"--target-fps", 60.0);
        s.targetFrameMs = fps > 0.0 ? float(1000.0 / fps) : 0.0f;
        s.qualityLevel = int(CommandLine::GetNumber(L"--quality", -1));
        // 바람 (확인용): --wind 0 = 바람 없음, --wind-dir 도 = 불어 가는 방향
        s.wind.strength = float(CommandLine::GetNumber(L"--wind", s.wind.strength));
        s.wind.directionDeg = float(CommandLine::GetNumber(L"--wind-dir", s.wind.directionDeg));
    }

    void WitchGame::OnUpdate(float dt)
    {
        const Input& in = GetInput();
        if (in.WasPressed(VK_ESCAPE)) RequestQuit();

        // 디버그: 씬 바로 가기
        if (in.WasPressed(VK_F1)) m_scenes.Request(SceneId::Title);
        if (in.WasPressed(VK_F2)) m_scenes.Request(SceneId::Customize);
        if (in.WasPressed(VK_F3)) m_scenes.Request(SceneId::WorldSelect);
        if (in.WasPressed(VK_F4)) m_scenes.Request(SceneId::InGame);

        // 자동 확인: N프레임마다 다음 씬 (인게임 다음은 타이틀로 돌아간다)
        if (m_tourInterval > 0 && m_scenes.HasCurrent() && ++m_tourFrames >= m_tourInterval)
        {
            m_tourFrames = 0;
            const SceneId now = m_scenes.CurrentId();
            m_scenes.Request(now == SceneId::InGame ? SceneId::Title : SceneManager::NextInFlow(now));
        }

        SceneContext ctx = Context();
        if (m_scenes.Update(ctx, dt))
            SkipElapsedTime();   // 씬에 들어가며 불러오느라 걸린 시간은 다음 프레임 시간에 넣지 않는다
    }

    void WitchGame::OnRender(ID3D12GraphicsCommandList* cl)
    {
        SceneContext ctx = Context();
        m_scenes.Render(ctx, cl);
    }

    void WitchGame::OnResize(UINT width, UINT height)
    {
        m_renderer.Resize(width, height);
        SceneContext ctx = Context();
        m_scenes.Resize(ctx, width, height);
    }

    void WitchGame::OnShutdown()
    {
        SceneContext ctx = Context();
        m_scenes.Shutdown(ctx);
        m_renderer.Shutdown();
    }

    std::wstring WitchGame::StatusText() const
    {
        const Scene* scene = m_scenes.Current();
        if (!scene)
            return {};
        return std::wstring(L"|  ") + SceneName(scene->Id()) + L"  " + scene->StatusText();
    }
}
