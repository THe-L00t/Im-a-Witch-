#include "Application.h"
#include "CommandLine.h"

#include <algorithm>
#include <cwchar>

namespace witch
{
    Application::Application(AppDesc desc) : m_desc(std::move(desc)) {}

    Application::~Application() = default;

    std::wstring Application::AssetPath(const std::wstring& relative) const
    {
        return ExeDirectory() + relative;
    }

    void Application::UpdateTitle(float dt)
    {
        m_titleTimer += dt;
        ++m_titleFrames;
        if (m_titleTimer >= 0.5f)
        {
            const float fps = float(m_titleFrames) / m_titleTimer;
            wchar_t buf[512];
            swprintf_s(buf, L"%s  |  %.0f fps (%.2f ms)  %s", m_desc.title.c_str(), fps, 1000.0f / fps, StatusText().c_str());
            m_window.SetTitle(buf);
            m_titleTimer = 0.0f;
            m_titleFrames = 0;
        }
    }

    int Application::Run()
    {
        const std::wstring capturePath = CommandLine::Get(L"--capture");
        const uint64_t captureFrame = uint64_t(CommandLine::GetNumber(L"--capture-frame", 30));
        const uint64_t maxFrames = uint64_t(CommandLine::GetNumber(L"--frames", 0));
        // 움직임 확인용: --capture-count N = captureFrame부터 N장을 이어 찍는다 (파일 이름 끝에 _000, _001 …),
        //               --fixed-dt 초 = 프레임 시간을 그 값으로 고정한다 (찍을 때마다 같은 움직임이 나온다).
        const uint64_t captureCount = std::max<uint64_t>(1, uint64_t(CommandLine::GetNumber(L"--capture-count", 1)));
        const double fixedDt = CommandLine::GetNumber(L"--fixed-dt", 0.0);
        if (CommandLine::Has(L"--no-vsync"))
            m_desc.vsync = false;
#if defined(_DEBUG)
        const bool debugLayer = true;
#else
        const bool debugLayer = CommandLine::Has(L"--debug-layer");
#endif
        const bool automated = !capturePath.empty() || maxFrames > 0;
        int exitCode = 0;

        try
        {
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            m_window.Create(m_desc.title, m_desc.width, m_desc.height);
            m_window.AttachInput(&m_input);
            m_device.Initialize(m_window.Handle(), UINT(m_window.Width()), UINT(m_window.Height()), debugLayer);

            OnInit();
            m_timer.Reset();

            while (!m_quit)
            {
                m_input.BeginFrame();
                if (!m_window.ProcessMessages())
                    break;

                if (m_window.ConsumeResize() && !m_window.IsMinimized())
                {
                    m_device.Resize(UINT(m_window.Width()), UINT(m_window.Height()));
                    OnResize(m_device.Width(), m_device.Height());
                }
                if (m_window.IsMinimized())
                {
                    Sleep(16);
                    continue;
                }

                float dt = m_timer.Tick();
                if (fixedDt > 0.0)
                    dt = float(fixedDt);
                OnUpdate(dt);

                ++m_frame;
                const bool captureNow = !capturePath.empty() && m_frame >= captureFrame && m_frame < captureFrame + captureCount;
                if (captureNow)
                {
                    std::wstring path = capturePath;
                    if (captureCount > 1)   // 이어 찍기: 확장자 앞에 순번
                    {
                        wchar_t num[16];
                        swprintf_s(num, L"_%03llu", static_cast<unsigned long long>(m_frame - captureFrame));
                        const size_t dot = path.find_last_of(L'.');
                        path.insert(dot == std::wstring::npos ? path.size() : dot, num);
                    }
                    m_device.RequestCapture(path);
                }

                ID3D12GraphicsCommandList* cl = m_device.BeginFrame();
                OnRender(cl);
                m_device.EndFrame(m_desc.vsync);
                UpdateTitle(dt);

                if (captureNow)
                {
                    exitCode = m_device.LastCaptureSucceeded() ? 0 : 2;
                    if (exitCode != 0 || m_frame + 1 >= captureFrame + captureCount)
                        break;
                }
                if (maxFrames > 0 && m_frame >= maxFrames)
                    break;
            }

            m_device.WaitForGpu();
            OnShutdown();
            LogLine(L"[app] 정상 종료 (프레임 %llu)", static_cast<unsigned long long>(m_frame));
        }
        catch (const std::exception& e)
        {
            const std::wstring msg = Utf8ToWide(e.what());
            LogLine(L"[app] 오류: %s", msg.c_str());
            if (!automated)
                MessageBoxW(m_window.Handle(), msg.c_str(), L"오류", MB_OK | MB_ICONERROR);
            exitCode = 1;
        }

        m_device.Shutdown();
        if (m_device.DebugErrorCount() > 0 && exitCode == 0)
            exitCode = 3;   // 자동 확인에서 D3D12 오류를 실패로 본다
        return exitCode;
    }
}
