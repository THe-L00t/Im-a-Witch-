// Application.h — 창·장치·입력·타이머를 묶는 메인 루프. 게임은 이 클래스를 상속해 On* 함수를 채운다.
//
// 공통 실행 인자:
//   --capture <파일.bmp>   지정 프레임 화면을 BMP로 저장하고 종료 (자동 확인용)
//   --capture-frame <N>    캡처할 프레임 (기본 30)
//   --frames <N>           N 프레임 뒤 종료
//   --debug-layer          릴리스에서도 D3D12 디버그 레이어 (디버그 빌드는 기본 켬)
//   --no-vsync             수직 동기 끔
#pragma once

#include "Common.h"
#include "Input.h"
#include "Timer.h"
#include "Window.h"
#include "../RHI/Device.h"

namespace witch
{
    struct AppDesc
    {
        std::wstring title = L"Witch";
        int  width = 1920;    // 기준 해상도 FHD (기획안 11.3 C3)
        int  height = 1080;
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
        virtual std::wstring StatusText() const { return {}; }   // 창 제목에 붙일 정보

        void RequestQuit() { m_quit = true; }
        void SkipElapsedTime() { m_timer.SkipElapsed(); }   // 오래 걸린 일(불러오기) 뒤에: 그 시간을 다음 프레임 dt에 넣지 않는다
        std::wstring AssetPath(const std::wstring& relative) const;   // 실행 파일 폴더 기준

        Window&       GetWindow() { return m_window; }
        rhi::Device&  GetDevice() { return m_device; }
        Input&        GetInput() { return m_input; }
        const Timer&  GetTimer() const { return m_timer; }
        uint64_t      FrameNumber() const { return m_frame; }

    private:
        void UpdateTitle(float dt);

        AppDesc     m_desc;
        Window      m_window;
        rhi::Device m_device;
        Input       m_input;
        Timer       m_timer;

        bool     m_quit = false;
        uint64_t m_frame = 0;
        float    m_titleTimer = 0.0f;
        uint32_t m_titleFrames = 0;
    };
}
