#include "Diorama.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    void DioramaCube::Follow(const XMFLOAT3& focus, float dt, float heightSharpness)
    {
        center = { focus.x, focus.z };
        const float k = 1.0f - std::exp(-heightSharpness * dt);
        groundY += (focus.y - groundY) * k;
    }

    void DioramaCamera::SetYawStep(int step)
    {
        m_yawStep = ((step % 8) + 8) % 8;
        m_targetYaw = float(m_yawStep) * XM_PIDIV4;
        m_yaw = m_targetYaw;
    }

    void DioramaCamera::SetYawDegrees(float deg)
    {
        m_targetYaw = m_yaw = XMConvertToRadians(deg);
        m_yawStep = ((int(std::lround(deg / 45.0f)) % 8) + 8) % 8;
    }

    void DioramaCamera::RotateStep(int delta)
    {
        m_yawStep = ((m_yawStep + delta) % 8 + 8) % 8;
        m_targetYaw += float(delta) * XM_PIDIV4;   // 누적 각으로 보간해 짧은 쪽으로 돈다
    }

    void DioramaCamera::Zoom(float factor)
    {
        distance = std::clamp(distance * factor, minDistance, maxDistance);
    }

    void DioramaCamera::Tilt(float deltaDeg)
    {
        pitchDeg = std::clamp(pitchDeg + deltaDeg, minPitchDeg, maxPitchDeg);
    }

    void DioramaCamera::Update(const DioramaCube& cube, float dt)
    {
        const float k = 1.0f - std::exp(-rotateSharpness * dt);
        m_yaw += (m_targetYaw - m_yaw) * k;
        if (std::fabs(m_targetYaw - m_yaw) < 1e-4f)
            m_yaw = m_targetYaw;

        m_target = { cube.center.x + lookOffset.x, cube.groundY + targetHeight, cube.center.y + lookOffset.y };
        const float pitch = XMConvertToRadians(pitchDeg);
        const float cp = std::cos(pitch);
        m_position = { m_target.x - distance * cp * std::sin(m_yaw),
                       m_target.y + distance * std::sin(pitch),
                       m_target.z - distance * cp * std::cos(m_yaw) };
    }

    XMMATRIX DioramaCamera::View() const
    {
        return XMMatrixLookAtLH(XMLoadFloat3(&m_position), XMLoadFloat3(&m_target), XMVectorSet(0, 1, 0, 0));
    }

    XMMATRIX DioramaCamera::Projection(float aspect) const
    {
        // 가까운 면·먼 면도 큐브와 같은 배율로 둔다 (깊이 버퍼의 정밀도가 큐브를 넓히기 전과 같다)
        return XMMatrixPerspectiveFovLH(XMConvertToRadians(fovYDeg), aspect, 0.5f * kCubeScale, 200.0f * kCubeScale);
    }

    XMFLOAT2 DioramaCamera::Forward() const { return { std::sin(m_yaw), std::cos(m_yaw) }; }
    XMFLOAT2 DioramaCamera::Right() const   { return { std::cos(m_yaw), -std::sin(m_yaw) }; }
}
