// Animation.h — 뼈대 애니메이션 (채집·걷기·대화 등 캐릭터 동작).
//
// 구조:
//   Skeleton      : 관절 계층 (부모 번호는 항상 자기보다 앞), 기본 자세(bind)와 그 역행렬
//   AnimationClip : 관절별 회전(쿼터니언)·이동 키 트랙. 없는 관절은 기본 자세 유지
//   Animator      : 지금 클립 + 이전 클립 교차 페이드, 재생 속도, 한 번 재생(채집·대화) 후 돌아가기
//   → 매 프레임 SkinMatrices()가 뼈 행렬(3x4, BONE_STRIDE)을 만들고 렌더러가 업로드해 GPU에서 변형한다.
// 지금은 코드로 만든 시험 클립. 실제 동작은 Blender에서 만들어 glTF로 들여오는 단계에서 같은 구조로 채운다.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    struct JointPose
    {
        DirectX::XMFLOAT3 t{ 0, 0, 0 };
        DirectX::XMFLOAT4 r{ 0, 0, 0, 1 };
        float s = 1.0f;
    };

    struct Joint
    {
        std::string name;
        int parent = -1;
        JointPose bind;          // 부모 기준 기본 자세
    };

    class Skeleton
    {
    public:
        int  Add(const std::string& name, int parent, const DirectX::XMFLOAT3& localOffset);
        int  Find(const std::string& name) const;
        void Finalize();         // 역 bind 행렬 계산

        size_t Count() const { return m_joints.size(); }
        const Joint& At(size_t i) const { return m_joints[i]; }
        const std::vector<Joint>& Joints() const { return m_joints; }
        DirectX::XMMATRIX InverseBind(size_t i) const { return DirectX::XMLoadFloat4x4(&m_inverseBind[i]); }
        DirectX::XMFLOAT3 BindWorldPosition(size_t i) const;

    private:
        std::vector<Joint> m_joints;
        std::vector<DirectX::XMFLOAT4X4> m_inverseBind;
        std::vector<DirectX::XMFLOAT4X4> m_bindGlobal;
    };

    struct Track
    {
        int joint = -1;
        std::vector<float> times;                       // 오름차순 (초)
        std::vector<DirectX::XMFLOAT4> rotations;       // 기본 자세에 곱하는 회전 (times와 같은 수)
        std::vector<DirectX::XMFLOAT3> offsets;         // 기본 위치에 더하는 이동 (비었으면 없음)
    };

    class AnimationClip
    {
    public:
        std::string name;
        float duration = 1.0f;
        bool  loop = true;
        std::vector<Track> tracks;

        // 키 하나 추가 (오일러 각, 도 단위: x 앞뒤 끄덕임, y 돌림, z 옆 기울임). 같은 관절 트랙에 차례로 붙는다.
        void Key(int joint, float time, const DirectX::XMFLOAT3& eulerDeg, const DirectX::XMFLOAT3& offset = { 0, 0, 0 });
        void Sample(const Skeleton& skeleton, float time, std::vector<JointPose>& pose) const;
    };

    class Animator
    {
    public:
        void SetSkeleton(const Skeleton* skeleton);
        // 클립 바꾸기 (같은 클립이면 그대로). fade초 동안 이전 자세와 섞는다.
        void Play(const AnimationClip* clip, float fade = 0.2f, float speed = 1.0f, bool restart = false);
        void SetSpeed(float speed) { m_speed = speed; }
        void Update(float dt);
        void SetTime(float t) { m_time = t; }
        void Freeze(bool f) { m_frozen = f; }

        const AnimationClip* Current() const { return m_current; }
        float Time() const { return m_time; }
        bool  Finished() const { return m_current && !m_current->loop && m_time >= m_current->duration; }

        // 모델 공간 뼈 행렬 (역 bind × 전역) → 3x4 행 3개씩 (Shared.hlsli BONE_STRIDE)
        void SkinMatrices(std::vector<DirectX::XMFLOAT4>& rows) const;

    private:
        const Skeleton*      m_skeleton = nullptr;
        const AnimationClip* m_current = nullptr;
        const AnimationClip* m_previous = nullptr;
        float m_time = 0, m_prevTime = 0, m_speed = 1, m_fade = 0, m_fadeTotal = 0;
        bool  m_frozen = false;
        mutable std::vector<JointPose> m_a, m_b;
    };
}
