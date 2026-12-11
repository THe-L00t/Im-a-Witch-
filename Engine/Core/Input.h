// Input.h — 키보드·마우스 상태. Window가 메시지를 넣고, 프레임마다 BeginFrame으로 1프레임 값을 비운다.
#pragma once

#include <array>

namespace witch
{
    enum class MouseButton { Left = 0, Right = 1, Middle = 2 };

    class Input
    {
    public:
        void BeginFrame();
        void Clear();

        bool IsDown(int vk) const;
        bool WasPressed(int vk) const;
        bool WasReleased(int vk) const;

        bool IsMouseDown(MouseButton b) const;
        bool WasMousePressed(MouseButton b) const;

        int   MouseX() const { return m_mouseX; }
        int   MouseY() const { return m_mouseY; }
        float MouseDeltaX() const { return m_deltaX; }
        float MouseDeltaY() const { return m_deltaY; }
        float Wheel() const { return m_wheel; } // 노치 단위 (+ = 앞으로)

        // Window에서 호출
        void OnKey(int vk, bool down);
        void OnMouseMove(int x, int y);
        void OnMouseButton(MouseButton b, bool down);
        void OnWheel(float notches);

    private:
        std::array<bool, 256> m_down{};
        std::array<bool, 256> m_pressed{};
        std::array<bool, 256> m_released{};
        std::array<bool, 3>   m_mouseDown{};
        std::array<bool, 3>   m_mousePressed{};

        int   m_mouseX = 0, m_mouseY = 0;
        bool  m_hasMouse = false;
        float m_deltaX = 0.0f, m_deltaY = 0.0f;
        float m_wheel = 0.0f;
    };
}
