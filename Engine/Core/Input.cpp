#include "Input.h"

namespace witch
{
    void Input::BeginFrame()
    {
        m_pressed.fill(false);
        m_released.fill(false);
        m_mousePressed.fill(false);
        m_deltaX = m_deltaY = 0.0f;
        m_wheel = 0.0f;
    }

    void Input::Clear()
    {
        m_down.fill(false);
        m_mouseDown.fill(false);
        BeginFrame();
    }

    bool Input::IsDown(int vk) const      { return vk >= 0 && vk < 256 && m_down[vk]; }
    bool Input::WasPressed(int vk) const  { return vk >= 0 && vk < 256 && m_pressed[vk]; }
    bool Input::WasReleased(int vk) const { return vk >= 0 && vk < 256 && m_released[vk]; }

    bool Input::IsMouseDown(MouseButton b) const     { return m_mouseDown[static_cast<int>(b)]; }
    bool Input::WasMousePressed(MouseButton b) const { return m_mousePressed[static_cast<int>(b)]; }

    void Input::OnKey(int vk, bool down)
    {
        if (vk < 0 || vk >= 256) return;
        if (down && !m_down[vk]) m_pressed[vk] = true;   // 자동 반복은 무시
        if (!down && m_down[vk]) m_released[vk] = true;
        m_down[vk] = down;
    }

    void Input::OnMouseMove(int x, int y)
    {
        if (m_hasMouse)
        {
            m_deltaX += static_cast<float>(x - m_mouseX);
            m_deltaY += static_cast<float>(y - m_mouseY);
        }
        m_mouseX = x;
        m_mouseY = y;
        m_hasMouse = true;
    }

    void Input::OnMouseButton(MouseButton b, bool down)
    {
        int i = static_cast<int>(b);
        if (down && !m_mouseDown[i]) m_mousePressed[i] = true;
        m_mouseDown[i] = down;
    }

    void Input::OnWheel(float notches) { m_wheel += notches; }
}
