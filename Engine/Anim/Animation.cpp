#include "Animation.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    namespace
    {
        XMMATRIX PoseMatrix(const JointPose& p)
        {
            return XMMatrixScaling(p.s, p.s, p.s) * XMMatrixRotationQuaternion(XMLoadFloat4(&p.r)) *
                   XMMatrixTranslation(p.t.x, p.t.y, p.t.z);
        }

        JointPose Blend(const JointPose& a, const JointPose& b, float w)
        {
            JointPose o;
            XMStoreFloat3(&o.t, XMVectorLerp(XMLoadFloat3(&a.t), XMLoadFloat3(&b.t), w));
            XMStoreFloat4(&o.r, XMQuaternionSlerp(XMLoadFloat4(&a.r), XMLoadFloat4(&b.r), w));
            o.s = a.s + (b.s - a.s) * w;
            return o;
        }
    }

    // ────────────────────────────────────────────────────────────── Skeleton

    int Skeleton::Add(const std::string& name, int parent, const XMFLOAT3& localOffset)
    {
        if (parent >= int(m_joints.size()))
            throw std::runtime_error("Skeleton parent must come first");
        Joint j;
        j.name = name;
        j.parent = parent;
        j.bind.t = localOffset;
        m_joints.push_back(j);
        return int(m_joints.size() - 1);
    }

    int Skeleton::Find(const std::string& name) const
    {
        for (size_t i = 0; i < m_joints.size(); ++i)
            if (m_joints[i].name == name) return int(i);
        return -1;
    }

    void Skeleton::Finalize()
    {
        if (m_joints.size() > 255)
            throw std::runtime_error("Skeleton: at most 255 joints (8-bit skin index)");
        m_bindGlobal.resize(m_joints.size());
        m_inverseBind.resize(m_joints.size());
        for (size_t i = 0; i < m_joints.size(); ++i)
        {
            XMMATRIX g = PoseMatrix(m_joints[i].bind);
            if (m_joints[i].parent >= 0)
                g = g * XMLoadFloat4x4(&m_bindGlobal[m_joints[i].parent]);
            XMStoreFloat4x4(&m_bindGlobal[i], g);
            XMStoreFloat4x4(&m_inverseBind[i], XMMatrixInverse(nullptr, g));
        }
    }

    XMFLOAT3 Skeleton::BindWorldPosition(size_t i) const
    {
        return { m_bindGlobal[i]._41, m_bindGlobal[i]._42, m_bindGlobal[i]._43 };
    }

    // ────────────────────────────────────────────────────────────── AnimationClip

    void AnimationClip::Key(int joint, float time, const XMFLOAT3& e, const XMFLOAT3& offset)
    {
        Track* tr = nullptr;
        for (auto& t : tracks)
            if (t.joint == joint) { tr = &t; break; }
        if (!tr) { tracks.push_back({}); tr = &tracks.back(); tr->joint = joint; }
        XMFLOAT4 q;
        XMStoreFloat4(&q, XMQuaternionRotationRollPitchYaw(XMConvertToRadians(e.x), XMConvertToRadians(e.y), XMConvertToRadians(e.z)));
        tr->times.push_back(time);
        tr->rotations.push_back(q);
        if (offset.x != 0 || offset.y != 0 || offset.z != 0 || !tr->offsets.empty())
        {
            tr->offsets.resize(tr->times.size() - 1, XMFLOAT3{ 0, 0, 0 });
            tr->offsets.push_back(offset);
        }
    }

    void AnimationClip::Sample(const Skeleton& sk, float time, std::vector<JointPose>& pose) const
    {
        pose.resize(sk.Count());
        for (size_t i = 0; i < sk.Count(); ++i)
            pose[i] = sk.At(i).bind;

        float t = time;
        if (loop && duration > 0) t = std::fmod(std::fmod(t, duration) + duration, duration);
        else t = std::clamp(t, 0.0f, duration);

        for (const Track& tr : tracks)
        {
            const size_t n = tr.times.size();
            if (n == 0) continue;
            // 구간 찾기. 반복 클립은 마지막 키 → 첫 키로 이어진다.
            size_t k1 = 0;
            while (k1 < n && tr.times[k1] <= t) ++k1;
            size_t k0;
            float w;
            if (k1 == 0) { k0 = loop ? n - 1 : 0; k1 = 0; w = 0; if (loop) { const float span = tr.times[0] + duration - tr.times[n - 1]; w = span > 0 ? (t + duration - tr.times[n - 1]) / span : 0; } }
            else if (k1 == n)
            {
                k0 = n - 1;
                if (loop) { k1 = 0; const float span = tr.times[0] + duration - tr.times[n - 1]; w = span > 0 ? (t - tr.times[n - 1]) / span : 0; }
                else { k1 = n - 1; w = 0; }
            }
            else { k0 = k1 - 1; const float span = tr.times[k1] - tr.times[k0]; w = span > 0 ? (t - tr.times[k0]) / span : 0; }
            w = w * w * (3 - 2 * w);   // 키 사이를 부드럽게 (손으로 잡은 키처럼)

            XMVECTOR q = XMQuaternionSlerp(XMLoadFloat4(&tr.rotations[k0]), XMLoadFloat4(&tr.rotations[k1]), w);
            JointPose& p = pose[tr.joint];
            XMStoreFloat4(&p.r, XMQuaternionNormalize(XMQuaternionMultiply(q, XMLoadFloat4(&p.r))));
            if (!tr.offsets.empty())
            {
                XMVECTOR o = XMVectorLerp(XMLoadFloat3(&tr.offsets[k0]), XMLoadFloat3(&tr.offsets[k1]), w);
                XMStoreFloat3(&p.t, XMLoadFloat3(&p.t) + o);
            }
        }
    }

    // ────────────────────────────────────────────────────────────── Animator

    void Animator::SetSkeleton(const Skeleton* skeleton) { m_skeleton = skeleton; }

    void Animator::Play(const AnimationClip* clip, float fade, float speed, bool restart)
    {
        m_speed = speed;
        if (clip == m_current && !restart)
            return;
        m_previous = m_current;
        m_prevTime = m_time;
        m_current = clip;
        m_time = 0;
        m_fadeTotal = m_previous ? fade : 0.0f;
        m_fade = m_fadeTotal;
    }

    void Animator::Update(float dt)
    {
        if (m_frozen) return;
        m_time += dt * m_speed;
        if (m_previous) m_prevTime += dt * m_speed;
        if (m_fade > 0) m_fade = std::max(0.0f, m_fade - dt);
        if (m_current && !m_current->loop) m_time = std::min(m_time, m_current->duration);
    }

    void Animator::SkinMatrices(std::vector<XMFLOAT4>& rows) const
    {
        const size_t n = m_skeleton ? m_skeleton->Count() : 0;
        rows.resize(n * 3);
        if (!n) return;

        if (m_current) m_current->Sample(*m_skeleton, m_time, m_a);
        else { m_a.resize(n); for (size_t i = 0; i < n; ++i) m_a[i] = m_skeleton->At(i).bind; }
        if (m_previous && m_fade > 0 && m_fadeTotal > 0)
        {
            m_previous->Sample(*m_skeleton, m_prevTime, m_b);
            const float w = 1.0f - m_fade / m_fadeTotal;
            for (size_t i = 0; i < n; ++i) m_a[i] = Blend(m_b[i], m_a[i], w);
        }

        std::vector<XMFLOAT4X4> global(n);
        for (size_t i = 0; i < n; ++i)
        {
            XMMATRIX g = PoseMatrix(m_a[i]);
            const int p = m_skeleton->At(i).parent;
            if (p >= 0) g = g * XMLoadFloat4x4(&global[p]);
            XMStoreFloat4x4(&global[i], g);
            XMFLOAT4X4 t;
            XMStoreFloat4x4(&t, XMMatrixTranspose(m_skeleton->InverseBind(i) * g));
            rows[i * 3 + 0] = { t._11, t._12, t._13, t._14 };
            rows[i * 3 + 1] = { t._21, t._22, t._23, t._24 };
            rows[i * 3 + 2] = { t._31, t._32, t._33, t._34 };
        }
    }
}
