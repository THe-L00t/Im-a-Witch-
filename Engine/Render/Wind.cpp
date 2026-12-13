#include "Wind.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace DirectX;

namespace witch
{
    namespace
    {
        float Hash2(int x, int y)
        {
            uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return float((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF);
        }

        // 부드러운 값 노이즈 (0 ~ 1)
        float Noise2(float x, float y)
        {
            const float fx0 = std::floor(x), fy0 = std::floor(y);
            const int ix = int(fx0), iy = int(fy0);
            const float fx = x - fx0, fy = y - fy0;
            const float ux = fx * fx * fx * (fx * (fx * 6 - 15) + 10), uy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
            const float a = Hash2(ix, iy), b = Hash2(ix + 1, iy), c = Hash2(ix, iy + 1), d = Hash2(ix + 1, iy + 1);
            return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
        }

        float Smooth01(float a, float b, float x)
        {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3 - 2 * t);
        }

        // 자리마다 다른 값 (0 ~ 1). 1mm 단위로 끊어 쓰므로 같은 자리의 식물은 늘 같은 값을 받는다.
        float HashPos(float x, float y, float z)
        {
            const int ix = int(std::lround(x * 1000.0f)), iy = int(std::lround(y * 1000.0f)), iz = int(std::lround(z * 1000.0f));
            return Hash2(ix * 31 + iy * 17, iz * 13 + iy * 7);
        }

        XMFLOAT3 Cross(const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        }

        // 3x4 행(세계 = A·물체 + t)의 선형 부분으로 벡터를, 전체로 점을 옮긴다
        XMFLOAT3 Linear(const XMFLOAT4 r[3], const XMFLOAT3& v)
        {
            return { r[0].x * v.x + r[0].y * v.y + r[0].z * v.z, r[1].x * v.x + r[1].y * v.y + r[1].z * v.z, r[2].x * v.x + r[2].y * v.y + r[2].z * v.z };
        }
        XMFLOAT3 Point(const XMFLOAT4 r[3], const XMFLOAT3& v)
        {
            const XMFLOAT3 l = Linear(r, v);
            return { l.x + r[0].w, l.y + r[1].w, l.z + r[2].w };
        }

        // 점 P를 지나는 축으로 돌린다: p' = P + R·(p - P). turn = 축 × 각 (rad).
        void RotateAbout(XMFLOAT4 r[3], const XMFLOAT3& turn, const XMFLOAT3& P)
        {
            const float angle = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z);
            if (angle < 1e-7f)
                return;
            const XMFLOAT3 k{ turn.x / angle, turn.y / angle, turn.z / angle };
            const float s = std::sin(angle), c = std::cos(angle), t = 1.0f - c;
            // 로드리게스 회전 행렬 (열벡터 기준)
            const float R[3][3] = {
                { c + k.x * k.x * t,       k.x * k.y * t - k.z * s, k.x * k.z * t + k.y * s },
                { k.y * k.x * t + k.z * s, c + k.y * k.y * t,       k.y * k.z * t - k.x * s },
                { k.z * k.x * t - k.y * s, k.z * k.y * t + k.x * s, c + k.z * k.z * t } };
            const XMFLOAT4 in[3] = { r[0], r[1], r[2] };
            const float tr[3] = { in[0].w - P.x, in[1].w - P.y, in[2].w - P.z };
            const float pv[3] = { P.x, P.y, P.z };
            for (int i = 0; i < 3; ++i)
            {
                r[i].x = R[i][0] * in[0].x + R[i][1] * in[1].x + R[i][2] * in[2].x;
                r[i].y = R[i][0] * in[0].y + R[i][1] * in[1].y + R[i][2] * in[2].y;
                r[i].z = R[i][0] * in[0].z + R[i][1] * in[1].z + R[i][2] * in[2].z;
                r[i].w = R[i][0] * tr[0] + R[i][1] * tr[1] + R[i][2] * tr[2] + pv[i];
            }
        }
    }

    void WindField::Update(const WindSettings& settings, float time)
    {
        m_settings = settings;
        m_time = time;
        const float a = XMConvertToRadians(settings.directionDeg);
        m_dir = { std::cos(a), std::sin(a) };
        m_travel = settings.gustSpeed * time;
    }

    float WindField::Gust(float x, float z) const
    {
        // 바람 방향 좌표 u (무늬가 바람을 따라 흘러간다), 가로 좌표 v. 돌풍의 앞머리는 가로로 길다.
        const float u = x * m_dir.x + z * m_dir.y - m_travel;
        const float v = -x * m_dir.y + z * m_dir.x;
        const float L = std::max(m_settings.gustLength, 0.5f);
        const float n = Noise2(u / L, v / (L * 1.8f)) * 0.7f + Noise2(u / (L * 0.41f) + 17.3f, v / (L * 0.7f) + 5.1f) * 0.3f;
        return Smooth01(0.34f, 0.70f, n);
    }

    XMFLOAT2 WindField::Lean(float x, float z, float flex) const
    {
        const float g = Gust(x, z);
        const float h = HashPos(x, 0.0f, z);
        const float w = 4.6f + 3.0f * h;          // 제자리 떨림: 0.7 ~ 1.2Hz, 포기마다 다르다
        const float k = 0.4f + 0.6f * g;          // 돌풍 속에서 더 떤다
        const float S = m_settings.strength * flex;
        const float along = (0.045f + 0.20f * g + 0.035f * std::sin(m_time * w + h * 47.0f) * k) * S;
        const float across = 0.028f * std::sin(m_time * w * 0.71f + h * 91.0f) * k * S;
        return { m_dir.x * along - m_dir.y * across, m_dir.y * along + m_dir.x * across };
    }

    void WindField::ShearRows(const XMFLOAT4 rows[3], float flex, XMFLOAT4 out[3]) const
    {
        // 세계 좌표에서: x' = x + sx·c·(y - 뿌리 높이), y' = 뿌리 높이 + c·(y - 뿌리 높이), z도 같다.
        // 뿌리 = 인스턴스 원점이므로 원점(w 성분)은 바뀌지 않는다 → 셰이더가 원점으로 만드는 개체별 무늬 값이 흔들리지 않는다.
        const XMFLOAT2 s = Lean(rows[0].w, rows[2].w, flex);
        const float c = 1.0f / std::sqrt(1.0f + s.x * s.x + s.y * s.y);
        const XMFLOAT4& r1 = rows[1];
        out[0] = { rows[0].x + s.x * c * r1.x, rows[0].y + s.x * c * r1.y, rows[0].z + s.x * c * r1.z, rows[0].w };
        out[1] = { c * r1.x, c * r1.y, c * r1.z, r1.w };
        out[2] = { rows[2].x + s.y * c * r1.x, rows[2].y + s.y * c * r1.y, rows[2].z + s.y * c * r1.z, rows[2].w };
    }

    XMFLOAT3 WindField::BranchTurn(const XMFLOAT3& pivot, const XMFLOAT3& reach, const BranchSway& sway) const
    {
        const float len = std::sqrt(reach.x * reach.x + reach.y * reach.y + reach.z * reach.z);
        if (len < 1e-4f)
            return { 0, 0, 0 };
        const XMFLOAT3 r{ reach.x / len, reach.y / len, reach.z / len };
        const float g = Gust(pivot.x + reach.x, pivot.z + reach.z);
        float h = HashPos(pivot.x, pivot.y, pivot.z) + sway.seed;
        h -= std::floor(h);
        const float w = XM_2PI * sway.rate * (0.8f + 0.4f * h);
        const float k = 0.4f + 0.6f * g;
        const float S = m_settings.strength * sway.flex;
        // 각(rad): 바람이 미는 쪽으로 눕는 각 + 위아래 끄덕임 + 좌우 흔들림
        const float lean = (0.004f + 0.020f * g + 0.006f * std::sin(m_time * w + h * 53.0f) * k) * S;
        const float bob = 0.006f * std::sin(m_time * w * 1.31f + h * 97.0f) * k * S;
        const float side = 0.005f * std::sin(m_time * w * 0.77f + h * 29.0f) * k * S;
        // 회전 벡터 Ω: 묶음 가운데가 움직이는 방향 = Ω × reach. (r × d) × r = d에서 r 방향 성분을 뺀 것 → 가지에 수직으로 밀린다.
        const XMFLOAT3 d{ m_dir.x, 0, m_dir.y }, dp{ -m_dir.y, 0, m_dir.x }, up{ 0, 1, 0 };
        const XMFLOAT3 a = Cross(r, d), b = Cross(r, up), c = Cross(r, dp);
        return { a.x * lean + b.x * bob + c.x * side, a.y * lean + b.y * bob + c.y * side, a.z * lean + b.z * bob + c.z * side };
    }

    void WindField::BranchRows(const XMFLOAT4 rows[3], const MeshWind& wind, XMFLOAT4 out[3]) const
    {
        std::memcpy(out, rows, sizeof(XMFLOAT4) * 3);
        // 회전은 모두 서 있는 자세(rows)의 붙는 점으로 계산한다: 제 붙는 점에서 먼저 돌고, 밑동 쪽 묶음의 회전을 그 위에 얹는다.
        const XMFLOAT3 pivot = Point(rows, wind.branch.pivot);
        RotateAbout(out, BranchTurn(pivot, Linear(rows, wind.branch.reach), wind.branch), pivot);
        if (wind.hasParent)
        {
            const XMFLOAT3 parentPivot = Point(rows, wind.parent.pivot);
            RotateAbout(out, BranchTurn(parentPivot, Linear(rows, wind.parent.reach), wind.parent), parentPivot);
        }
    }
}
