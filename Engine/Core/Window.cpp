#include "Window.h"
#include "Input.h"

#include <windowsx.h>

namespace witch
{
    namespace
    {
        const wchar_t* kClassName = L"WitchWindowClass";
    }

    Window::~Window()
    {
        if (m_hwnd)
        {
            DestroyWindow(m_hwnd);
            m_hwnd = nullptr;
        }
    }

    void Window::Create(const std::wstring& title, int clientWidth, int clientHeight)
    {
        HINSTANCE inst = GetModuleHandleW(nullptr);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &Window::StaticWndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc); // 이미 등록돼 있어도 무시

        DWORD style = WS_OVERLAPPEDWINDOW;
        RECT rc{ 0, 0, clientWidth, clientHeight };
        AdjustWindowRectEx(&rc, style, FALSE, 0);

        m_width = clientWidth;
        m_height = clientHeight;

        m_hwnd = CreateWindowExW(0, kClassName, title.c_str(), style,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 rc.right - rc.left, rc.bottom - rc.top,
                                 nullptr, nullptr, inst, this);
        if (!m_hwnd)
            throw std::runtime_error("CreateWindowExW failed");

        ShowWindow(m_hwnd, SW_SHOW);
        UpdateWindow(m_hwnd);
    }

    void Window::SetTitle(const std::wstring& title)
    {
        if (m_hwnd) SetWindowTextW(m_hwnd, title.c_str());
    }

    bool Window::ProcessMessages()
    {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
                return false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return true;
    }

    bool Window::ConsumeResize()
    {
        bool r = m_resized;
        m_resized = false;
        return r;
    }

    LRESULT CALLBACK Window::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE)
        {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* self = static_cast<Window*>(cs->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
            return self->WndProc(msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT Window::WndProc(UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_SIZE:
        {
            int w = LOWORD(lp), h = HIWORD(lp);
            m_minimized = (wp == SIZE_MINIMIZED) || w == 0 || h == 0;
            if (!m_minimized && (w != m_width || h != m_height))
            {
                m_width = w;
                m_height = h;
                m_resized = true;
            }
            return 0;
        }
        case WM_KILLFOCUS:
            if (m_input) m_input->Clear();
            return 0;

        case WM_KEYDOWN:
        case WM_KEYUP:
            if (m_input) m_input->OnKey(static_cast<int>(wp), msg == WM_KEYDOWN);
            return 0;
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (m_input) m_input->OnKey(static_cast<int>(wp), msg == WM_SYSKEYDOWN);
            break; // Alt+F4 등은 기본 처리로

        case WM_MOUSEMOVE:
            if (m_input) m_input->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        case WM_LBUTTONUP:   case WM_RBUTTONUP:   case WM_MBUTTONUP:
        {
            MouseButton b = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) ? MouseButton::Left
                          : (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) ? MouseButton::Right
                          : MouseButton::Middle;
            bool down = (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN);
            if (down) SetCapture(m_hwnd);
            else if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) ReleaseCapture();
            if (m_input) m_input->OnMouseButton(b, down);
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (m_input) m_input->OnWheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }
}
