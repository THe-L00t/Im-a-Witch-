// Camera.h — 디오라마를 도는 궤도 카메라 (왼손 좌표계, y 위).
#pragma once

#include "../Core/Common.h"

namespace witch
{
    class OrbitCamera
    {
    public:
        DirectX::XMFLOAT3 target{ 0.0f, 0.0f, 0.0f };
        float yaw = 0.785398f;     // 라디안. 0이면 -z 쪽에서 +z를 본다
        float pitch = 0.6f;        // 라디안. 위에서 내려다보는 각
        float distance = 12.0f;
        float fovY = 0.6f;         // 라디안
        float nearZ = 0.1f;
        float farZ = 200.0f;

        float minPitch = 0.05f, maxPitch = 1.5f;
        float minDistance = 2.0f, maxDistance = 80.0f;

        void Orbit(float dYaw, float dPitch);
        void Zoom(float factor);   // 1보다 작으면 가까이

        DirectX::XMFLOAT3 Position() const;
        DirectX::XMMATRIX View() const;
        DirectX::XMMATRIX Projection(float aspect) const;
    };
}
