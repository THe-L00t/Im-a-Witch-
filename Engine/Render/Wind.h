// Wind.h — 바람에 흔들리는 식물.
//
// 바람 = 전역 방향 하나 + 그 방향으로 흘러가는 돌풍 무늬 (세계에 깔린 노이즈가 바람을 따라 움직인다).
// 돌풍이 지나가는 자리의 풀이 눕고 가지가 밀린다. 그 위에 식물마다 제 박자로 흔들리는 작은 떨림이 얹힌다.
//
// 식물은 인스턴스 행렬만 바꿔서 움직인다. 메시의 정점은 그대로다.
//   - 화면(래스터)과 그림자·AO(레이 트레이싱 장면)가 같은 행렬을 쓰므로 그림자가 정확히 따라온다.
//   - 레이 트레이싱 장면의 메시별 구조(BLAS)를 다시 만들지 않는다. 인스턴스 목록(TLAS)은 원래 매 프레임 새로 만든다.
//   정점마다 변형하는 방식(FFD)은 나무마다 BLAS를 고쳐 써야 한다: 삼각형 100만 개당 약 1.2ms (RTX 4070 노트북, 2026-12-13 측정).
//   시험 숲은 큐브에 걸치는 나무만 850만 삼각형이라 쓸 수 없었다 (기술/리소스_규격.md §8.1).
//
// 방식 둘:
//   Shear  = 풀·꽃: 뿌리(인스턴스 원점)를 고정하고 높이에 비례해 옆으로 민다 (전단). 길이가 늘지 않게 높이를 조금 줄인다.
//   Branch = 나무의 가지 묶음(가지 + 거기 달린 잔가지·잎): 줄기에 붙는 점을 지나는 축으로 조금 돈다. 줄기는 움직이지 않는다.
//            가지 묶음은 한 단계 더 나뉠 수 있다 (끝 쪽 가지가 밑동 쪽 가지에 붙어 따라 움직이고, 제 붙는 점에서 더 돈다).
#pragma once

#include "../Core/Common.h"

namespace witch
{
    struct WindSettings
    {
        float directionDeg = 30.0f;   // 바람이 불어 가는 방향 (세계 xz 평면, +x에서 +z 쪽으로 잰 각)
        float strength = 1.0f;        // 0 = 바람 없음 (식물이 서 있다), 1 = 산들바람, 2~3 = 센 바람
        float gustLength = 4.5f;      // 돌풍 무늬의 크기 (m, 바람 방향. 가로로는 1.8배)
        float gustSpeed = 2.4f;       // 돌풍이 지나가는 빠르기 (m/s)
    };

    // 가지 묶음 하나가 도는 방식
    struct BranchSway
    {
        DirectX::XMFLOAT3 pivot{ 0, 0, 0 };   // 붙는 점 (물체 좌표)
        DirectX::XMFLOAT3 reach{ 0, 0, 0 };   // 붙는 점에서 그 묶음의 가운데까지 (물체 좌표). 이 방향에 수직으로 밀린다
        float flex = 1.0f;                    // 휘는 정도 (굵은 가지 1, 가는 가지 1.6 …)
        float rate = 0.45f;                   // 제 박자 (Hz). 가늘수록 빠르다
        float seed = 0.0f;                    // 같은 점에 붙은 묶음들이 같이 움직이지 않게 하는 값 (0~1)
    };

    // 메시가 바람에 움직이는 방식 (Renderer::SetMeshWind)
    struct MeshWind
    {
        enum Kind : uint32_t { None, Shear, Branch };
        Kind       kind = None;
        float      flex = 1.0f;       // Shear: 휘는 정도 (풀 1, 꽃대 0.8, 키 작은 것 0.5)
        BranchSway branch;            // Branch: 이 묶음
        BranchSway parent;            // Branch: 이 묶음이 붙어 있는 밑동 쪽 묶음 (hasParent일 때)
        bool       hasParent = false;
    };

    class WindField
    {
    public:
        void Update(const WindSettings& settings, float time);
        bool Active() const { return m_settings.strength > 0.0f; }

        // 그 자리의 돌풍 세기 (0 ~ 1)
        float Gust(float x, float z) const;

        // 풀·꽃: 인스턴스의 3x4 행(rows)을 바람에 기울인 행으로 바꿔 out에 쓴다. 원점(뿌리)은 그대로다.
        void ShearRows(const DirectX::XMFLOAT4 rows[3], float flex, DirectX::XMFLOAT4 out[3]) const;
        // 가지 묶음: 붙는 점에서 돌린 행을 out에 쓴다 (밑동 쪽 묶음이 있으면 그 회전도 따라간다).
        void BranchRows(const DirectX::XMFLOAT4 rows[3], const MeshWind& wind, DirectX::XMFLOAT4 out[3]) const;

    private:
        DirectX::XMFLOAT2 Lean(float x, float z, float flex) const;   // 높이 1m당 옆으로 밀리는 거리 (세계 xz)
        // 가지 묶음의 회전 벡터 (축 × 각, 세계 좌표). pivot·reach는 세계 좌표.
        DirectX::XMFLOAT3 BranchTurn(const DirectX::XMFLOAT3& pivot, const DirectX::XMFLOAT3& reach, const BranchSway& sway) const;

        WindSettings      m_settings;
        DirectX::XMFLOAT2 m_dir{ 1, 0 };
        float             m_time = 0.0f, m_travel = 0.0f;
    };
}
