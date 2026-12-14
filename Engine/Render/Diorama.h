// Diorama.h — 「디오라마 큐브」(기획안 9장): 주인공 주변을 정육면체로 떠낸 그리기 범위와 그 카메라.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    // 큐브가 담는 세계의 크기 (사용자 지시 2026-12-14).
    //   모델링 목업 v3의 큐브는 8m × 8m, 바닥 -2.4m였다. 그것을 2.35배로 넓혔다.
    //   "육면체 범위에 마녀가 10% 정도만 되도록" → 마녀의 키(모자 끝까지 1.88m)가 큐브 한 변(18.8m)의 10%다.
    //   물체의 크기는 그대로이고, 큐브 안에 더 넓은 세계가 담긴다.
    //   "육면체가 화면에 차지하는 비중이 그대로" → 큐브의 깊이, 카메라의 거리·바라보는 높이·가까운 면·먼 면도 같은 배율로 키웠다.
    //   이 배율만 바꾸면 화면의 큐브는 그대로 두고 담기는 세계의 넓이를 조절할 수 있다.
    inline constexpr float kCubeScale = 2.35f;

    // 큐브: xz는 중심 ± halfSize, 아래는 지면 기준 depth만큼, 위는 열려 있다.
    struct DioramaCube
    {
        DirectX::XMFLOAT2 center{ 0, 0 };  // 주인공을 연속으로 따라간다
        float groundY = 0.0f;               // 큐브 기준 지면 높이 (부드럽게 따라감)
        float halfSize = 4.0f * kCubeScale; // 한 변 18.8m (모델링 목업 v3의 8m × kCubeScale)
        float depth = 2.4f * kCubeScale;    // 바닥 -5.64m (모델링 목업 v3의 -2.4m × kCubeScale)
        float shadowHeight = 18.0f;         // 그림자 계산에 넣을 위쪽 높이 (나무 꼭대기)

        DirectX::XMFLOAT3 Min() const { return { center.x - halfSize, groundY - depth, center.y - halfSize }; }
        DirectX::XMFLOAT3 Max() const { return { center.x + halfSize, groundY + shadowHeight, center.y + halfSize }; }

        // 따라가기: xz는 즉시, 높이는 부드럽게 (언덕에서 큐브 바닥이 튀지 않게).
        void Follow(const DirectX::XMFLOAT3& focus, float dt, float heightSharpness = 4.0f);
    };

    // 카메라: 큐브 중심을 내려다본다. 원근 투영, Y축 45° 단위 회전(8방향), 회전은 부드럽게 보간.
    class DioramaCamera
    {
    public:
        float pitchDeg = 38.0f;     // 기획안: 지면에서 약 30~45°
        float minPitchDeg = 30.0f, maxPitchDeg = 45.0f;
        float distance = 17.0f * kCubeScale;   // 큐브가 넓어진 만큼 물러난다 (화면의 큐브 크기는 그대로)
        float minDistance = 10.0f * kCubeScale, maxDistance = 26.0f * kCubeScale;
        float fovYDeg = 32.0f;
        float rotateSharpness = 10.0f;
        float targetHeight = 0.6f * kCubeScale;  // 바라보는 점: 큐브 지면 + 1.41m (셰이딩목업 카메라 기준 0.6m × kCubeScale)
        DirectX::XMFLOAT2 lookOffset{ 0, 0 };   // 시험·연출용: 바라보는 점을 큐브 중심에서 xz로 옮김 (근접 캡처)

        void SetYawStep(int step);  // 0..7, 0이면 남쪽(-z)에서 북쪽을 본다
        void RotateStep(int delta); // +1 = 시계 방향 45°
        void SetYawDegrees(float deg);  // 시험·연출용: 45° 단위가 아닌 각 (0 = 남쪽에서 봄, + = 시계 방향)
        int  YawStep() const { return m_yawStep; }
        float YawRadians() const { return m_yaw; }   // 현재(보간 중) 방위각

        void Update(const DioramaCube& cube, float dt);
        void Zoom(float factor);
        void Tilt(float deltaDeg);

        DirectX::XMFLOAT3 Position() const { return m_position; }
        DirectX::XMMATRIX View() const;
        DirectX::XMMATRIX Projection(float aspect) const;

        // 화면 기준 앞·오른쪽 (xz 평면, 이동 입력 변환용)
        DirectX::XMFLOAT2 Forward() const;
        DirectX::XMFLOAT2 Right() const;

    private:
        int   m_yawStep = 1;
        float m_yaw = DirectX::XM_PIDIV4;
        float m_targetYaw = DirectX::XM_PIDIV4;
        DirectX::XMFLOAT3 m_target{ 0, 0, 0 };
        DirectX::XMFLOAT3 m_position{ 0, 10, -10 };
    };
}
