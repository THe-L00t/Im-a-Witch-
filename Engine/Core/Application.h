// Application.h — 창·장치·입력·타이머를 묶는 메인 루프. 게임은 이 클래스를 상속해 On* 함수를 채운다.
//
// 명령줄:
//   --capture <파일.bmp>   지정 프레임의 화면을 BMP로 저장하고 종료 (자동 확인용)
//   --capture-frame <N>    캡처할 프레임 번호 (기본 30)
//   --frames <N>           N 프레임 뒤 종료
//   --debug-layer          릴리스 빌드에서도 D3D12 디버그 레이어 켬 (디버그 빌드는 기본 켬)
//   --no-vsync             수직 동기 끔
#pragma once

#include "Common.h"
#include "Input.h"
#include "Timer.h"
#include "Window.h"
#include "../Graphics/GraphicsDevice.h"

namespace witch
{
    struct AppDesc
    {
        std::wstring title = L"Witch";
        int  width = 1600;
        int  height = 900;
        bool vsync = true;
    };

    class Application
    {
    public:
        explicit Application(AppDesc desc);
        virtual ~Application();

        int Run();

    protected:
        virtual void OnInit() {}
        virtual void OnUpdate(float /*dt*/) {}
        virtual void OnRender(ID3D12GraphicsCommandList* /*cl*/) {}
        virtual void OnResize(UINT /*width*/, UINT /*height*/) {}
        virtual void OnShutdown() {}

        void RequestQuit() { m_quit = true; }

        // 실행 파일 폴더 기준 경로 (셰이더·에셋은 빌드 때 실행 파일 옆으로 복사된다).
        std::wstring AssetPath(const std::wstring& relative) const;

        Window&         GetWindow() { return m_window; }
        GraphicsDevice& Gfx() { return m_gfx; }
        Input&          GetInput() { return m_input; }
        const Timer&    GetTimer() const { return m_timer; }
        uint64_t        FrameNumber() const { return m_frame; }

        float m_clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f }; // 선형 색

    private:
        void ParseCommandLine();
        void UpdateTitle(float dt);

        AppDesc        m_desc;
        Window         m_window;
        GraphicsDevice m_gfx;
        Input          m_input;
        Timer          m_timer;

        bool     m_quit = false;
        uint64_t m_frame = 0;

        std::wstring m_capturePath;
        uint64_t     m_captureFrame = 30;
        uint64_t     m_maxFrames = 0;
        bool         m_debugLayer = false;

        float    m_titleTimer = 0.0f;
        uint32_t m_titleFrames = 0;
    };
}
