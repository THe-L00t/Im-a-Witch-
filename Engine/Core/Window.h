// Window.h — Win32 창. 메시지를 Input으로 넘기고 크기 변경을 알린다.
#pragma once

#include "Common.h"

namespace witch
{
    class Input;

    class Window
    {
    public:
        Window() = default;
        ~Window();
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        void Create(const std::wstring& title, int clientWidth, int clientHeight);
        void AttachInput(Input* input) { m_input = input; }
        void SetTitle(const std::wstring& title);

        // 메시지를 모두 처리. 종료 요청이 오면 false.
        bool ProcessMessages();

        bool ConsumeResize();  // 크기가 바뀌었으면 true를 한 번 돌려준다
        bool IsMinimized() const { return m_minimized; }

        HWND Handle() const { return m_hwnd; }
        int  Width() const { return m_width; }
        int  Height() const { return m_height; }

    private:
        static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
        LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

        HWND   m_hwnd = nullptr;
        Input* m_input = nullptr;
        int    m_width = 0;
        int    m_height = 0;
        bool   m_resized = false;
        bool   m_minimized = false;
    };
}
