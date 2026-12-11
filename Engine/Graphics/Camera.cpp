#include "Camera.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    void OrbitCamera::Orbit(float dYaw, float dPitch)
    {
        yaw += dYaw;
        if (yaw > XM_PI)  yaw -= XM_2PI;
        if (yaw < -XM_PI) yaw += XM_2PI;
        pitch = std::clamp(pitch + dPitch, minPitch, maxPitch);
    }

    void OrbitCamera::Zoom(float factor)
    {
        distance = std::clamp(distance * factor, minDistance, maxDistance);
    }

    XMFLOAT3 OrbitCamera::Position() const
    {
        const float cp = std::cos(pitch);
        return { target.x - distance * cp * std::sin(yaw),
                 target.y + distance * std::sin(pitch),
                 target.z - distance * cp * std::cos(yaw) };
    }

    XMMATRIX OrbitCamera::View() const
    {
        XMFLOAT3 p = Position();
        return XMMatrixLookAtLH(XMLoadFloat3(&p), XMLoadFloat3(&target), XMVectorSet(0, 1, 0, 0));
    }

    XMMATRIX OrbitCamera::Projection(float aspect) const
    {
        return XMMatrixPerspectiveFovLH(fovY, aspect, nearZ, farZ);
    }
}
