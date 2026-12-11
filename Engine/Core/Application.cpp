#include "Application.h"

#include <shellapi.h>
#include <cwchar>

#pragma comment(lib, "shell32.lib")

namespace witch
{
    Application::Application(AppDesc desc) : m_desc(std::move(desc))
    {
#if defined(_DEBUG)
        m_debugLayer = true;
#endif
    }

    Application::~Application() = default;

    void Application::ParseCommandLine()
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv)
            return;
        for (int i = 1; i < argc; ++i)
        {
            std::wstring a = argv[i];
            auto next = [&]() -> std::wstring { return (i + 1 < argc) ? std::wstring(argv[++i]) : std::wstring(); };
            if (a == L"--capture")            m_capturePath = next();
            else if (a == L"--capture-frame") m_captureFrame = std::wcstoull(next().c_str(), nullptr, 10);
            else if (a == L"--frames")        m_maxFrames = std::wcstoull(next().c_str(), nullptr, 10);
            else if (a == L"--debug-layer")   m_debugLayer = true;
            else if (a == L"--no-vsync")      m_desc.vsync = false;
        }
        LocalFree(argv);
    }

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
            wchar_t buf[256];
            float fps = static_cast<float>(m_titleFrames) / m_titleTimer;
            swprintf_s(buf, L"%s  |  %.0f fps (%.2f ms)  |  %s", m_desc.title.c_str(), fps, 1000.0f / fps,
                       m_gfx.AdapterName().c_str());
            m_window.SetTitle(buf);
            m_titleTimer = 0.0f;
            m_titleFrames = 0;
        }
    }

    int Application::Run()
    {
        ParseCommandLine();
        const bool automated = !m_capturePath.empty() || m_maxFrames > 0;
        int exitCode = 0;

        try
        {
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

            m_window.Create(m_desc.title, m_desc.width, m_desc.height);
            m_window.AttachInput(&m_input);
            m_gfx.Initialize(m_window.Handle(), static_cast<UINT>(m_window.Width()), static_cast<UINT>(m_window.Height()), m_debugLayer);

            OnInit();
            m_timer.Reset();

            while (!m_quit)
            {
                m_input.BeginFrame();
                if (!m_window.ProcessMessages())
                    break;

                if (m_window.ConsumeResize() && !m_window.IsMinimized())
                {
                    m_gfx.Resize(static_cast<UINT>(m_window.Width()), static_cast<UINT>(m_window.Height()));
                    OnResize(m_gfx.Width(), m_gfx.Height());
                }
                if (m_window.IsMinimized())
                {
                    Sleep(16);
                    continue;
                }

                const float dt = m_timer.Tick();
                OnUpdate(dt);

                ++m_frame;
                const bool captureNow = !m_capturePath.empty() && m_frame == m_captureFrame;
                if (captureNow)
                    m_gfx.RequestCapture(m_capturePath);

                ID3D12GraphicsCommandList* cl = m_gfx.BeginFrame(m_clearColor);
                OnRender(cl);
                m_gfx.EndFrame(m_desc.vsync);

                UpdateTitle(dt);

                if (captureNow)
                {
                    exitCode = m_gfx.LastCaptureSucceeded() ? 0 : 2;
                    break;
                }
                if (m_maxFrames > 0 && m_frame >= m_maxFrames)
                    break;
            }

            m_gfx.WaitForGpu();
            OnShutdown();
            LogLine(L"[app] 정상 종료 (프레임 %llu)", static_cast<unsigned long long>(m_frame));
        }
        catch (const std::exception& e)
        {
            std::wstring msg = Utf8ToWide(e.what());
            LogLine(L"[app] 오류: %s", msg.c_str());
            if (!automated)
                MessageBoxW(m_window.Handle(), msg.c_str(), L"오류", MB_OK | MB_ICONERROR);
            exitCode = 1;
        }

        m_gfx.Shutdown();
        return exitCode;
    }
}
