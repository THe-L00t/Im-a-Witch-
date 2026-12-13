#include "StandInMeshes.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch::StandIn
{
    namespace
    {
        struct Rng
        {
            uint32_t s;
            explicit Rng(uint32_t seed) : s(seed * 747796405u + 2891336453u) { if (!s) s = 1; }
            uint32_t Next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
            float Unit() { return float(Next() >> 8) / float(1u << 24); }
            float Range(float a, float b) { return a + (b - a) * Unit(); }
            float Normal() { float u = std::max(Unit(), 1e-6f), v = Unit(); return std::sqrt(-2 * std::log(u)) * std::cos(XM_2PI * v); }
        };

        XMFLOAT3 F3(FXMVECTOR v) { XMFLOAT3 f; XMStoreFloat3(&f, v); return f; }
        XMVECTOR V3(float x, float y, float z) { return XMVectorSet(x, y, z, 0); }
        XMFLOAT3 Lin(uint32_t hex) { return SrgbToLinear(hex); }
        XMFLOAT3 Mix(const XMFLOAT3& a, const XMFLOAT3& b, float t)
        {
            return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
        }
        XMFLOAT3 Mul(const XMFLOAT3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
        XMFLOAT3 Mul(const XMFLOAT3& a, const XMFLOAT3& b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
        uint32_t Col(const XMFLOAT3& c) { return PackColor(c); }

        // 폭이 변하는 납작한 띠 (잎·꽃잎·풀잎). 중심선 pts, 면 법선 nrm(점마다), 폭 widths, 색 cols.
        // keel > 0 이면 가운데를 법선 반대쪽으로 접어 V자 용골을 만든다 (벼과 잎).
        void AddRibbon(MeshBuilder& b, const std::vector<XMVECTOR>& pts, const std::vector<XMVECTOR>& nrm,
                       const std::vector<float>& widths, const std::vector<XMFLOAT3>& cols, float keel)
        {
            const size_t n = pts.size();
            uint32_t pl = 0, pc = 0, pr = 0;
            for (size_t k = 0; k < n; ++k)
            {
                XMVECTOR t = XMVector3Normalize(pts[std::min(k + 1, n - 1)] - pts[k == 0 ? 0 : k - 1]);
                XMVECTOR side = XMVector3Normalize(XMVector3Cross(nrm[k], t));
                const XMFLOAT3 nf = F3(nrm[k]);
                const float w = widths[k] * 0.5f;
                const uint32_t col = Col(cols[k]);
                const float s = float(k) / float(n - 1);
                if (w <= 1e-6f)
                {
                    const uint32_t tip = b.AddVertex(F3(pts[k]), nf, { 0.5f, s }, col);
                    if (k > 0)
                    {
                        b.AddTriangle(pl, pc, tip, nf);
                        b.AddTriangle(pc, pr, tip, nf);
                    }
                    break;
                }
                const uint32_t l = b.AddVertex(F3(pts[k] - side * w), nf, { 0, s }, col);
                const uint32_t c = b.AddVertex(F3(pts[k] - nrm[k] * (w * keel)), nf, { 0.5f, s }, col);
                const uint32_t r = b.AddVertex(F3(pts[k] + side * w), nf, { 1, s }, col);
                if (k > 0)
                {
                    b.AddTriangle(pl, pc, l, nf);
                    b.AddTriangle(pc, c, l, nf);
                    b.AddTriangle(pc, pr, c, nf);
                    b.AddTriangle(pr, r, c, nf);
                }
                pl = l; pc = c; pr = r;
            }
        }

        // 평평한 잎 한 장: base에서 axis 방향 길이 len, 면 법선 normal, 폭 함수 widthFn(s)
        template <class WidthFn>
        void AddLeaf(MeshBuilder& b, FXMVECTOR base, FXMVECTOR axis, FXMVECTOR normal, float len, WidthFn widthFn,
                     const XMFLOAT3& c0, const XMFLOAT3& c1, int rows, float arch = 0.0f, float fold = 0.15f)
        {
            std::vector<XMVECTOR> pts, nrm;
            std::vector<float> w;
            std::vector<XMFLOAT3> cols;
            for (int k = 0; k <= rows; ++k)
            {
                const float s = float(k) / rows;
                pts.push_back(base + axis * (len * s) - normal * (arch * len * 4 * s * (1 - s)));
                nrm.push_back(normal);
                w.push_back(k == rows ? 0.0f : widthFn(s) * len);
                cols.push_back(Mix(c0, c1, s));
            }
            AddRibbon(b, pts, nrm, w, cols, fold);
        }

        // 잎이 아닌 조각(줄기·꽃대)의 UV 표시. WithTile이 이것을 무늬 없는 타일로 보낸다.
        const XMFLOAT2 kStemUV{ -1.0f, -1.0f };

        // 띠(잎·꽃잎·풀잎)의 UV (u 0~1 폭, v 0~1 길이)를 잎 아틀라스의 제 타일로 옮긴다. 줄기는 무늬 없는 타일 가운데로.
        MeshData WithTile(MeshData m, LeafTile tile)
        {
            const XMFLOAT4 leaf = LeafTileRect(tile), plain = LeafTileRect(LeafTile::Plain);
            for (gpu::GpuVertex& v : m.vertices)
            {
                if (v.uv.x < 0.0f)
                    v.uv = { (plain.x + plain.z) * 0.5f, (plain.y + plain.w) * 0.5f };
                else
                    v.uv = { leaf.x + (leaf.z - leaf.x) * v.uv.x, leaf.y + (leaf.w - leaf.y) * v.uv.y };
            }
            return m;
        }

        // 가는 관 (줄기·잔가지). 뚜껑 없음 — 얇은 재질로 그린다.
        void AddTube(MeshBuilder& b, const std::vector<XMVECTOR>& pts, float r0, float r1, int seg, const XMFLOAT3& color)
        {
            const size_t n = pts.size();
            const uint32_t col = Col(color);
            std::vector<uint32_t> prev;
            for (size_t k = 0; k < n; ++k)
            {
                XMVECTOR t = XMVector3Normalize(pts[std::min(k + 1, n - 1)] - pts[k == 0 ? 0 : k - 1]);
                XMVECTOR ref = std::fabs(XMVectorGetY(t)) > 0.9f ? V3(1, 0, 0) : V3(0, 1, 0);
                XMVECTOR u = XMVector3Normalize(XMVector3Cross(t, ref)), v = XMVector3Cross(t, u);
                const float r = r0 + (r1 - r0) * float(k) / float(n - 1);
                std::vector<uint32_t> ring;
                for (int i = 0; i < seg; ++i)
                {
                    const float a = XM_2PI * i / seg;
                    XMVECTOR d = u * std::cos(a) + v * std::sin(a);
                    ring.push_back(b.AddVertex(F3(pts[k] + d * r), F3(d), kStemUV, col));
                }
                if (k > 0)
                    for (int i = 0; i < seg; ++i)
                    {
                        const int j = (i + 1) % seg;
                        const XMFLOAT3 o = b.Data().vertices[ring[i]].normal;
                        b.AddTriangle(prev[i], prev[j], ring[j], o);
                        b.AddTriangle(prev[i], ring[j], ring[i], o);
                    }
                prev = ring;
            }
        }

        XMVECTOR Perp(FXMVECTOR d)
        {
            XMVECTOR ref = std::fabs(XMVectorGetY(d)) > 0.9f ? V3(1, 0, 0) : V3(0, 1, 0);
            return XMVector3Normalize(XMVector3Cross(d, ref));
        }

        // 기울어진 가는 줄기 (꽃대)
        XMVECTOR Stem(MeshBuilder& b, Rng& r, FXMVECTOR base, float height, float radius, const XMFLOAT3& color, float lean)
        {
            const float yaw = r.Range(0, XM_2PI);
            const XMVECTOR dir = V3(std::cos(yaw), 0, std::sin(yaw));
            std::vector<XMVECTOR> pts;
            for (int k = 0; k <= 6; ++k)
            {
                const float s = k / 6.0f;
                pts.push_back(base + V3(0, height * s, 0) + dir * (lean * height * s * s));
            }
            AddTube(b, pts, radius, radius * 0.8f, 5, color);
            return pts.back();
        }

        // 참나무 잎 폭: 위쪽이 넓은 도란형 + 둥근 열편 + 잎밑 작은 귀
        float OakLeafWidth(float s)
        {
            const float env = (0.22f + 0.78f * std::pow(s, 0.75f)) * std::sqrt(std::max(0.0f, 1 - std::pow(s, 3.0f)));
            const float lobe = 0.62f + 0.38f * std::fabs(std::cos(XM_PI * 4.5f * s));
            const float ear = s < 0.08f ? 0.25f : 0.0f;
            return std::max(env * lobe * 0.62f, ear);
        }
    }

    // ────────────────────────────────────────────────────────────── 풀 (모델링 규칙 3.3, grass.py tussock)

    XMFLOAT4 LeafTileRect(LeafTile tile)
    {
        const float cell = 1.0f / kLeafAtlasGrid, inset = cell * 0.02f;   // 이웃 타일이 번져 들지 않게 2% 안쪽
        const float u = float(int(tile) % kLeafAtlasGrid) * cell, v = float(int(tile) / kLeafAtlasGrid) * cell;
        return { u + inset, v + inset, u + cell - inset, v + cell - inset };
    }

    MeshData GrassTussock(GrassKind kind, float height, uint32_t seed)
    {
        static const uint32_t greens[3][3] = {
            { 0x8E9F5C, 0x5F7E34, 0x8FAA4E },   // 호밀풀: 윤기, 짙은 초록 (밑·가운데·끝)
            { 0x97A666, 0x6A8A3C, 0xA3B860 },   // 왕포아풀
            { 0x8F9A68, 0x66804A, 0x9AAE6C } }; // 김의털
        static const uint32_t dry[3] = { 0xB9A57A, 0xC7B285, 0xD6C39A };
        const int ki = int(kind);
        const float W0 = kind == GrassKind::Rye ? 0.0042f : kind == GrassKind::Poa ? 0.0035f : 0.0012f;

        Rng r(seed);
        MeshBuilder b;
        const int tillers = 5 + int(r.Next() % 8);   // 5~12 (grass.py)
        for (int t = 0; t < tillers; ++t)
        {
            const float rr = std::fabs(r.Normal() * (kind == GrassKind::Fescue ? 0.012f : 0.018f));
            const float a = r.Range(0, XM_2PI);
            const XMVECTOR base = V3(std::cos(a) * rr, 0, std::sin(a) * rr);
            const float h0 = r.Range(0, XM_2PI);
            const int nl = 2 + int(r.Next() % 3);
            const float lean = 0.12f + rr * 6;
            for (int k = 0; k < nl; ++k)
            {
                const float hd = h0 + (k % 2) * XM_PI + r.Normal() * 0.35f + a * 0.3f;
                const float age = float(nl - 1 - k) / float(std::max(1, nl - 1));
                const float L = height * r.Range(0.7f, 1.1f) * (0.75f + 0.35f * age);
                float th0 = lean + 0.1f + 0.35f * age + r.Range(0, 0.15f);
                float bend = r.Range(0.35f, 0.8f) + 0.5f * age + (kind == GrassKind::Rye ? 0.4f : 0.0f);
                if (kind == GrassKind::Fescue) { bend *= 0.55f; th0 *= 0.7f; }
                const bool isDry = r.Unit() < 0.07f * (0.5f + age);
                XMFLOAT3 cb, cm, ct;
                if (isDry) { cb = Lin(dry[0]); cm = Lin(dry[1]); ct = Lin(dry[2]); }
                else
                {
                    const float j = r.Range(0.92f, 1.06f);
                    cb = Mul(Lin(greens[ki][0]), j); cm = Mul(Lin(greens[ki][1]), j); ct = Mul(Lin(greens[ki][2]), j);
                }
                const float W = W0 * r.Range(0.85f, 1.2f);
                const XMVECTOR out = V3(std::cos(hd), 0, std::sin(hd));
                const XMVECTOR side = V3(-std::sin(hd), 0, std::cos(hd));
                const float twist = r.Normal() * 0.6f;

                const int S = 6;
                std::vector<XMVECTOR> pts, nrm;
                std::vector<float> w;
                std::vector<XMFLOAT3> cols;
                XMVECTOR p = base + V3(0, 0.004f + (1 - age) * r.Range(0.005f, 0.02f), 0);
                for (int i = 0; i <= S; ++i)
                {
                    const float s = float(i) / S;
                    const float th = th0 + bend * std::pow(s, 1.6f);          // 처짐 = 시작각 + 굽힘 × s^1.6
                    const XMVECTOR dir = V3(0, std::cos(th), 0) + out * std::sin(th);
                    if (i > 0) p = p + dir * (L / S);
                    pts.push_back(p);
                    XMVECTOR n = XMVector3Normalize(XMVector3Cross(dir, side));
                    if (XMVectorGetY(n) < 0) n = -n;
                    const float tw = twist * s;
                    n = XMVector3Normalize(n * std::cos(tw) + side * std::sin(tw));
                    nrm.push_back(n);
                    w.push_back(s < 0.72f ? W : W * std::max(0.0f, (1 - s) / 0.28f));   // 끝 28%에서만 좁아짐
                    cols.push_back(s < 0.18f ? Mix(cb, cm, s / 0.18f) : Mix(cm, ct, (s - 0.18f) / 0.82f));   // 밑(창백) → 중간 → 끝 (grass.py)
                }
                AddRibbon(b, pts, nrm, w, cols, 0.5f);
            }
        }
        return WithTile(b.Take(), LeafTile::Grass);
    }

    MeshData Rush(uint32_t seed)
    {
        Rng r(seed);
        MeshBuilder b;
        const int n = 10 + int(r.Next() % 8);
        for (int i = 0; i < n; ++i)
        {
            const float a = r.Range(0, XM_2PI), rr = r.Range(0, 0.05f);
            const XMVECTOR base = V3(std::cos(a) * rr, 0, std::sin(a) * rr);
            const float h = r.Range(0.5f, 0.85f);
            const XMVECTOR lean = V3(std::cos(a), 0, std::sin(a)) * r.Range(0.05f, 0.2f);
            std::vector<XMVECTOR> pts;
            for (int k = 0; k <= 5; ++k) { const float s = k / 5.0f; pts.push_back(base + V3(0, h * s, 0) + lean * (s * s * h)); }
            AddTube(b, pts, 0.0028f, 0.0008f, 4, Mix(Lin(0x4E6B33), Lin(0x7E9A52), r.Unit()));
            if (r.Unit() < 0.4f)   // 옆에 붙은 꽃차례
            {
                const XMVECTOR c = pts[4];
                AddTube(b, { c, c + V3(0.012f, 0.03f, 0) }, 0.004f, 0.002f, 4, Lin(0x8A6E48));
            }
        }
        return WithTile(b.Take(), LeafTile::Grass);
    }

    // ────────────────────────────────────────────────────────────── 꽃 (모델링 규칙 3.4)

    MeshData Daisy(uint32_t seed)
    {
        Rng r(seed);
        MeshBuilder b;
        const XMVECTOR up = V3(0, 1, 0);
        // 땅에 붙은 주걱 모양 잎 로제트
        const int nLeaves = 5 + int(r.Next() % 4);
        for (int i = 0; i < nLeaves; ++i)
        {
            const float a = XM_2PI * i / nLeaves + r.Range(-0.2f, 0.2f);
            const XMVECTOR d = XMVector3Normalize(V3(std::cos(a), 0.12f, std::sin(a)));
            AddLeaf(b, V3(0, 0.004f, 0), d, XMVector3Normalize(up - d * 0.1f), r.Range(0.035f, 0.05f),
                    [](float s) { return 0.12f + 0.32f * std::sin(XM_PI * std::pow(s, 1.6f)); },
                    Lin(0x5E7F36), Lin(0x6E8F42), 5, -0.08f);
        }
        const XMVECTOR top = Stem(b, r, V3(0, 0, 0), r.Range(0.07f, 0.12f), 0.0011f, Lin(0x7E9A52), 0.15f);
        // 흰 설상화 2줄 (약 40장, 거의 수평)
        for (int row = 0; row < 2; ++row)
        {
            const int count = 20;
            for (int i = 0; i < count; ++i)
            {
                const float a = XM_2PI * (float(i) + row * 0.5f) / count + r.Range(-0.05f, 0.05f);
                XMVECTOR dir = XMVector3Normalize(V3(std::cos(a), r.Range(-0.04f, 0.1f), std::sin(a)));
                AddLeaf(b, top + dir * 0.0045f + up * (0.0006f * row), dir, XMVector3Normalize(up - dir * 0.1f), r.Range(0.009f, 0.012f),
                        [](float) { return 0.22f; }, Lin(0xE2C9A0), Lin(0xFFFDF6), 3);
            }
        }
        // 노란 반구 원반
        b.Data().Append(Shapes::Sphere(F3(top + up * 0.001f), { 0.0045f, 0.0025f, 0.0045f }, 10, 5, Col(Lin(0xE9C64F))));
        return WithTile(b.Take(), LeafTile::Herb);
    }

    MeshData Buttercup(uint32_t seed)
    {
        Rng r(seed);
        MeshBuilder b;
        const XMVECTOR up = V3(0, 1, 0);
        // 손바닥 모양으로 깊게 갈라진 잎 (열편 3장씩)
        for (int i = 0; i < 3; ++i)
        {
            const float a = XM_2PI * i / 3 + r.Range(-0.3f, 0.3f);
            const XMVECTOR d = XMVector3Normalize(V3(std::cos(a), 0.5f, std::sin(a)));
            const XMVECTOR c = d * 0.05f;
            AddTube(b, { V3(0, 0, 0), c }, 0.0008f, 0.0007f, 4, Lin(0x7A9650));
            for (int k = -1; k <= 1; ++k)
            {
                XMVECTOR ld = XMVector3Normalize(XMVector3Transform(V3(std::cos(a), 0.05f, std::sin(a)), XMMatrixRotationY(k * 0.7f)));
                AddLeaf(b, c, ld, XMVector3Normalize(up - ld * 0.15f), 0.028f,
                        [](float s) { return 0.55f * std::sin(XM_PI * std::pow(s, 0.8f)); }, Lin(0x557A33), Lin(0x93AE62), 4, 0.05f);
            }
        }
        const XMVECTOR top = Stem(b, r, V3(0, 0, 0), r.Range(0.22f, 0.36f), 0.0012f, Lin(0x7A9650), 0.2f);
        // 윤기 있는 노란 꽃잎 5장, 사발형
        for (int i = 0; i < 5; ++i)
        {
            const float a = XM_2PI * i / 5 + r.Range(-0.1f, 0.1f);
            const XMVECTOR outv = V3(std::cos(a), 0, std::sin(a));
            const XMVECTOR dir = XMVector3Normalize(outv + up * 0.75f);
            AddLeaf(b, top + outv * 0.002f, dir, XMVector3Normalize(up - outv * 0.8f), 0.011f,
                    [](float s) { return 0.95f * std::sin(XM_PI * std::pow(s, 0.7f)); }, Lin(0xC99A1E), Lin(0xFFE47A), 4, 0.1f);
        }
        b.Data().Append(Shapes::Sphere(F3(top + up * 0.002f), { 0.002f, 0.002f, 0.002f }, 6, 4, Col(Lin(0xE8B828))));
        return WithTile(b.Take(), LeafTile::Herb);
    }

    MeshData Harebell(uint32_t seed)
    {
        Rng r(seed);
        MeshBuilder b;
        // 선형 잎 몇 장
        for (int i = 0; i < 4; ++i)
        {
            const float a = r.Range(0, XM_2PI);
            const XMVECTOR d = XMVector3Normalize(V3(std::cos(a), 1.6f, std::sin(a)));
            AddLeaf(b, V3(0, 0.01f + 0.02f * i, 0), d, Perp(d), 0.05f, [](float) { return 0.06f; }, Lin(0x5F7F3A), Lin(0x94AC64), 4, 0.1f);
        }
        // 아주 가는 줄기 → 활처럼 휜 꽃자루 → 고개 숙인 5갈래 종
        const int flowers = 1 + int(r.Next() % 2);
        for (int f = 0; f < flowers; ++f)
        {
            const float h = r.Range(0.20f, 0.30f);
            const float yaw = r.Range(0, XM_2PI);
            const XMVECTOR out = V3(std::cos(yaw), 0, std::sin(yaw));
            std::vector<XMVECTOR> pts;
            for (int k = 0; k <= 8; ++k)
            {
                const float s = k / 8.0f;
                const float arc = std::max(0.0f, s - 0.75f) / 0.25f;
                pts.push_back(V3(0, h * std::min(s, 0.8f) + h * 0.2f * std::sin(arc * XM_PIDIV2) * (1 - arc * 0.6f), 0) + out * (0.03f * s * s + 0.025f * arc));
            }
            AddTube(b, pts, 0.0007f, 0.0004f, 4, Lin(0x6F8A4A));
            const XMVECTOR attach = pts.back();
            const XMVECTOR mouth = attach - V3(0, 0.016f, 0) + out * 0.004f;
            for (int i = 0; i < 5; ++i)
            {
                const float a = XM_2PI * i / 5;
                const XMVECTOR rad = V3(std::cos(a), 0, std::sin(a));
                const XMVECTOR start = attach + rad * 0.002f;
                const XMVECTOR end = mouth + rad * 0.0085f;
                const XMVECTOR axis = XMVector3Normalize(end - start);
                AddLeaf(b, start, axis, rad, XMVectorGetX(XMVector3Length(end - start)) * 1.05f,
                        [](float s) { return 0.38f + 0.34f * s - 0.4f * std::max(0.0f, s - 0.85f) / 0.15f; },
                        Lin(0x7E66B4), Lin(0x9C86D0), 4, 0.06f, 0.0f);
            }
        }
        return WithTile(b.Take(), LeafTile::Herb);
    }

    MeshData Clover(uint32_t seed)
    {
        Rng r(seed);
        MeshBuilder b;
        const XMVECTOR up = V3(0, 1, 0);
        // 기는줄기 매트: 마디마다 잎 2~3개 (작은잎 3장, 흰 V자 무늬 = 밑쪽 밝은 색)
        const int nodes = 4 + int(r.Next() % 3);
        for (int nd = 0; nd < nodes; ++nd)
        {
            const XMVECTOR c = V3(r.Range(-0.08f, 0.08f), 0.002f, r.Range(-0.08f, 0.08f));
            const int leaves = 2 + int(r.Next() % 2);
            for (int l = 0; l < leaves; ++l)
            {
                const float h = r.Range(0.03f, 0.06f);
                const XMVECTOR top = c + V3(r.Range(-0.01f, 0.01f), h, r.Range(-0.01f, 0.01f));
                AddTube(b, { c, top }, 0.0006f, 0.0005f, 4, Lin(0x86A060));
                const float a0 = r.Range(0, XM_2PI);
                for (int k = 0; k < 3; ++k)
                {
                    const float a = a0 + XM_2PI * k / 3;
                    const XMVECTOR d = XMVector3Normalize(V3(std::cos(a), 0.15f, std::sin(a)));
                    AddLeaf(b, top, d, XMVector3Normalize(up - d * 0.15f), 0.011f,
                            [](float s) { return 0.85f * std::sin(XM_PI * std::pow(s, 0.65f)); },
                            Lin(0xB9CF9A), Lin(0x4F7A35), 3, 0.0f, 0.1f);
                }
            }
            if (r.Unit() < 0.35f)   // 공 모양 꽃차례
            {
                const XMVECTOR top = c + V3(0, r.Range(0.07f, 0.1f), 0);
                AddTube(b, { c, top }, 0.0007f, 0.0006f, 4, Lin(0x86A060));
                b.Data().Append(Shapes::Sphere(F3(top), { 0.009f, 0.008f, 0.009f }, 8, 5, Col(Lin(0xFBF8F0))));
            }
        }
        return WithTile(b.Take(), LeafTile::Herb);
    }

    MeshData LeafLitter(uint32_t seed)
    {
        static const uint32_t cols[5] = { 0x8E7A55, 0x7E6A4A, 0xA08F68, 0x74624A, 0x8C8458 };
        Rng r(seed);
        MeshBuilder b;
        const int n = 26 + int(r.Next() % 14);
        for (int i = 0; i < n; ++i)
        {
            const float rr = 0.5f * std::sqrt(r.Unit()), a = r.Range(0, XM_2PI);
            const XMVECTOR p = V3(std::cos(a) * rr, 0.004f + r.Range(0, 0.006f), std::sin(a) * rr);
            const float ya = r.Range(0, XM_2PI);
            const XMVECTOR axis = XMVector3Normalize(V3(std::cos(ya), r.Range(-0.1f, 0.1f), std::sin(ya)));
            const XMVECTOR nrm = XMVector3Normalize(V3(r.Normal() * 0.3f, 1, r.Normal() * 0.3f));
            XMVECTOR n2 = XMVector3Normalize(XMVector3Cross(XMVector3Cross(axis, nrm), axis));
            if (XMVectorGetY(n2) < 0) n2 = -n2;
            const XMFLOAT3 c = Lin(cols[r.Next() % 5]);
            const float len = r.Range(0.08f, 0.12f);
            AddLeaf(b, p - axis * (len * 0.5f), axis, n2, len, OakLeafWidth, Mul(c, 0.9f), c, 6, -0.08f, 0.2f);   // 말림
        }
        return WithTile(b.Take(), LeafTile::Litter);
    }

    // ────────────────────────────────────────────────────────────── 참나무 (모델링 규칙 3.2)

    namespace
    {
        struct Seg { XMFLOAT3 a, b; float r0, r1; int part; };
        struct PartInfo { XMFLOAT3 pivot; int parent; };   // 0번 = 줄기

        // 뼈대: 줄기 + 굵은 가지 5개. 가지마다 묶음을 나눈다 (parts):
        //   밑동 쪽 마디 = 줄기에 붙는 묶음 / 그 끝에서 갈라진 곁가지 = 딸린 묶음 / 끝 쪽 두 마디(+ 거기서 난 곁가지) = 딸린 묶음.
        std::vector<Seg> OakSkeleton(const OakParams& p, std::vector<PartInfo>& parts)
        {
            Rng r(p.seed);
            std::vector<Seg> segs;
            parts.clear();
            parts.push_back({ { 0, 0, 0 }, -1 });
            const XMVECTOR trunkTop = V3(r.Range(-0.08f, 0.08f), p.trunkHeight, r.Range(-0.08f, 0.08f));
            segs.push_back({ { 0, -0.35f, 0 }, { 0, 0.35f, 0 }, 0.34f, 0.25f, 0 });       // 밑동 플레어
            segs.push_back({ { 0, 0.35f, 0 }, F3(trunkTop), 0.25f, 0.21f, 0 });
            // 굵은 가지 5개 (앙각 20/30/40/50/62°), 지그재그로 꺾이고 곁가지 1~2개
            const float elev[5] = { 20, 30, 40, 50, 62 };
            const float yaw0 = r.Range(0, XM_2PI);
            for (int i = 0; i < 5; ++i)
            {
                float yaw = yaw0 + XM_2PI * i / 5 + r.Range(-0.35f, 0.35f);
                float el = XMConvertToRadians(elev[i] + r.Range(-5, 5));
                XMVECTOR pos = trunkTop - V3(0, r.Range(0, 0.25f), 0);
                const float total = (p.crownRadius * 0.75f) / std::max(0.35f, std::cos(el)) * r.Range(0.85f, 1.05f);
                const float limit = p.height - 0.7f;
                float rad = 0.13f * (p.crownRadius / 3.0f + 0.3f);
                const int root = int(parts.size());
                parts.push_back({ F3(pos), -1 });
                int tip = root;   // 끝 쪽 두 마디의 묶음 (둘째 마디에서 만든다)
                for (int k = 0; k < 3; ++k)
                {
                    const float len = total / 3;
                    XMVECTOR d = V3(std::cos(el) * std::cos(yaw), std::sin(el), std::cos(el) * std::sin(yaw));
                    XMVECTOR next = pos + d * len;
                    if (XMVectorGetY(next) > limit) next = XMVectorSetY(next, limit);
                    const float rn = rad * 0.68f;
                    if (k == 1)
                    {
                        tip = int(parts.size());
                        parts.push_back({ F3(pos), root });
                    }
                    segs.push_back({ F3(pos), F3(next), rad, rn, k == 0 ? root : tip });
                    if (k < 2 && r.Unit() < 0.8f)   // 곁가지
                    {
                        const float sy = yaw + (r.Unit() < 0.5f ? -1 : 1) * r.Range(0.6f, 1.1f);
                        const float se = el + r.Range(-0.1f, 0.35f);
                        XMVECTOR sd = V3(std::cos(se) * std::cos(sy), std::sin(se), std::cos(se) * std::sin(sy));
                        XMVECTOR send = next + sd * (len * r.Range(0.9f, 1.4f));
                        if (XMVectorGetY(send) > limit) send = XMVectorSetY(send, limit);
                        int side = tip;             // 둘째 마디 끝의 곁가지는 끝 쪽 묶음에 든다
                        if (k == 0)
                        {
                            side = int(parts.size());
                            parts.push_back({ F3(next), root });
                        }
                        segs.push_back({ F3(next), F3(send), rn * 0.6f, rn * 0.25f, side });
                    }
                    pos = next;
                    rad = rn;
                    yaw += r.Range(-0.4f, 0.4f);                  // 지그재그
                    el = std::max(0.05f, el + r.Range(-0.25f, 0.1f));
                }
            }
            return segs;
        }

        bool InAvoid(const OakParams& p, FXMVECTOR q)
        {
            if (p.avoidMin.x > p.avoidMax.x) return false;
            const XMFLOAT3 f = F3(q);
            return f.x > p.avoidMin.x && f.x < p.avoidMax.x && f.y > p.avoidMin.y && f.y < p.avoidMax.y &&
                   f.z > p.avoidMin.z && f.z < p.avoidMax.z;
        }
    }

    std::vector<OakPart> OakParts(const OakParams& p)
    {
        std::vector<PartInfo> info;
        const std::vector<Seg> segs = OakSkeleton(p, info);
        std::vector<OakPart> parts(info.size());
        for (size_t j = 0; j < info.size(); ++j)
        {
            parts[j].pivot = info[j].pivot;
            parts[j].parent = info[j].parent;
        }

        // ── 줄기·가지
        for (const Seg& s : segs)
            parts[s.part].wood.Append(Shapes::Limb(s.a, s.b, s.r0, s.r1, 10, Col({ 1, 1, 1 })));
        {
            Rng r(p.seed + 99);   // 표면 뿌리 6개
            for (int i = 0; i < 6; ++i)
            {
                const float a = XM_2PI * i / 6 + r.Range(-0.3f, 0.3f);
                parts[0].wood.Append(Shapes::Limb({ std::cos(a) * 0.15f, 0.15f, std::sin(a) * 0.15f },
                                                  { std::cos(a) * 0.75f, -0.08f, std::sin(a) * 0.75f }, 0.09f, 0.02f, 6, Col({ 1, 1, 1 })));
            }
        }
        // 묶음 가운데: 붙는 점에서 가장 먼 가지 끝까지의 60%. 밑동 쪽 묶음은 딸린 묶음의 끝까지 본다 (가지 전체가 함께 돈다).
        for (size_t j = 1; j < parts.size(); ++j)
        {
            const XMVECTOR pivot = XMLoadFloat3(&parts[j].pivot);
            XMVECTOR farEnd = pivot;
            float best = 0.0f;
            for (const Seg& s : segs)
            {
                if (s.part != int(j) && info[s.part].parent != int(j)) continue;
                const XMVECTOR e = XMLoadFloat3(&s.b);
                const float d = XMVectorGetX(XMVector3LengthSq(e - pivot));
                if (d > best) { best = d; farEnd = e; }
            }
            XMStoreFloat3(&parts[j].reach, (farEnd - pivot) * 0.6f);
        }

        // ── 잔가지와 잎
        Rng r(p.seed * 31u + 7u);
        std::vector<MeshBuilder> builders(parts.size());
        const XMVECTOR crownCenter = V3(0, p.trunkHeight + (p.height - p.trunkHeight) * 0.55f, 0);
        const float crownHalfH = (p.height - p.trunkHeight) * 0.5f + 0.4f;
        const XMFLOAT3 leafBase = Lin(0x5B7633), leafShade = Lin(0x3E5A2E), leafSun = Lin(0xFFF6C0);
        const XMFLOAT3 twigColor = Lin(0x7A6A4E);

        // 가지마다 잔가지 다발(스프레이)을 내고, 다발 끝 새순에 잎을 단다 (수관 껍질 안의 것만).
        auto insideCrown = [&](FXMVECTOR q, float shellMin)
        {
            const XMFLOAT3 f = F3(q - crownCenter);
            const float e = (f.x * f.x + f.z * f.z) / (p.crownRadius * p.crownRadius) + (f.y * f.y) / (crownHalfH * crownHalfH);
            return e <= 1.1f && e >= shellMin * shellMin && f.y > -crownHalfH * 0.85f;
        };
        struct Shoot { XMVECTOR at, from; float shell; int part; };
        std::vector<Shoot> shootList;
        for (size_t i = 2; i < segs.size(); ++i)
        {
            const XMVECTOR a = XMLoadFloat3(&segs[i].a), bb = XMLoadFloat3(&segs[i].b);
            const float segLen = XMVectorGetX(XMVector3Length(bb - a));
            const int sprays = std::max(3, int(segLen * 9.0f * p.leafDensity));
            for (int k = 0; k < sprays; ++k)
            {
                const XMVECTOR base = a + (bb - a) * r.Range(0.25f, 1.0f);
                const XMVECTOR out = XMVector3Normalize(base - crownCenter * 0.6f + V3(0, 0.4f, 0));
                const int n = 5 + int(r.Next() % 5);
                for (int j = 0; j < n; ++j)
                {
                    XMVECTOR d = XMVector3Normalize(out + V3(r.Normal() * 0.55f, r.Normal() * 0.45f + 0.15f, r.Normal() * 0.55f));
                    const XMVECTOR q = base + d * r.Range(0.25f, 0.85f);
                    if (!insideCrown(q, 0.3f) || XMVectorGetY(q) < p.trunkHeight + 0.2f || InAvoid(p, q)) continue;
                    const XMFLOAT3 f = F3(q - crownCenter);
                    const float shell = std::sqrt((f.x * f.x + f.z * f.z) / (p.crownRadius * p.crownRadius) + (f.y * f.y) / (crownHalfH * crownHalfH));
                    shootList.push_back({ q, base, shell, segs[i].part });   // 잔가지는 제가 난 가지의 묶음에 든다
                }
            }
        }
        for (const Shoot& sh : shootList)
        {
            MeshBuilder& b = builders[sh.part];
            const XMVECTOR shoot = sh.at, best = sh.from;
            const float shell = sh.shell;
            const XMVECTOR mid = (best + shoot) * 0.5f + V3(0, 0.05f, 0);
            AddTube(b, { best, mid, shoot }, 0.006f, 0.0025f, 3, twigColor);

            // 잎덩이 방향 (수관 중심 → 새순), 빛 받는 정도
            const XMVECTOR cluster = XMVector3Normalize(shoot - crownCenter + V3(0, 0.25f, 0));
            const float hgt = std::clamp((XMVectorGetY(shoot) - XMVectorGetY(crownCenter)) / crownHalfH, -1.0f, 1.0f);
            const float lc = std::clamp(0.15f + 0.55f * shell + 0.3f * hgt + r.Range(-0.08f, 0.08f), 0.0f, 1.0f);
            const XMFLOAT3 tint = lc < 0.5f ? Mix({ leafShade.x / leafBase.x, leafShade.y / leafBase.y, leafShade.z / leafBase.z }, { 1, 1, 1 }, lc * 2)
                                            : Mix({ 1, 1, 1 }, Mul(leafSun, 1.25f), lc * 2 - 1);
            const XMFLOAT3 c = Mul(leafBase, tint);

            // 가지 끝 새순마다 4~7장, 144° 잎차례 (2/5)
            const int n = 4 + int(r.Next() % 4);
            const XMVECTOR axis = XMVector3Normalize(shoot - best);
            const XMVECTOR u = Perp(axis), v = XMVector3Cross(axis, u);
            for (int k = 0; k < n; ++k)
            {
                const float a = XMConvertToRadians(144.0f) * k + r.Range(-0.2f, 0.2f);
                const XMVECTOR radial = u * std::cos(a) + v * std::sin(a);
                const XMVECTOR la = XMVector3Normalize(radial * 0.8f + axis * 0.6f + V3(0, r.Range(-0.3f, 0.2f), 0));
                XMVECTOR ln = XMVector3Cross(XMVector3Cross(la, V3(0, 1, 0) + cluster), la);
                if (XMVectorGetX(XMVector3LengthSq(ln)) < 1e-6f) ln = cluster;
                ln = XMVector3Normalize(ln);
                const XMVECTOR shadeN = XMVector3Normalize(ln * 0.15f + cluster * 0.85f);   // 법선: 잎덩이 방향 85%
                const float len = r.Range(0.095f, 0.125f);
                std::vector<XMVECTOR> pts, nrm;
                std::vector<float> w;
                std::vector<XMFLOAT3> cols;
                const XMVECTOR start = shoot + la * 0.01f;
                for (int i = 0; i <= 7; ++i)
                {
                    const float s = i / 7.0f;
                    pts.push_back(start + la * (len * s) - ln * (0.12f * len * 4 * s * (1 - s)));
                    nrm.push_back(shadeN);
                    w.push_back(i == 7 ? 0.0f : OakLeafWidth(s) * len);
                    cols.push_back(Mul(c, 0.92f + 0.1f * s));
                }
                AddRibbon(b, pts, nrm, w, cols, 0.15f);
            }
        }
        for (size_t j = 0; j < parts.size(); ++j)
            parts[j].leaves = WithTile(builders[j].Take(), LeafTile::Oak);
        return parts;
    }

    // ────────────────────────────────────────────────────────────── 소품 (애니풍)

    MeshData SteppingStone(uint32_t seed)
    {
        Rng r(seed);
        const int k = 7 + int(r.Next() % 3);
        const float rad = r.Range(0.24f, 0.33f);
        std::vector<XMFLOAT2> o;
        for (int i = 0; i < k; ++i)
        {
            const float a = -XM_2PI * i / k;
            const float rr = rad * r.Range(0.8f, 1.1f);
            o.push_back({ std::cos(a) * rr, std::sin(a) * rr });
        }
        return Shapes::Extrude(o, 0.07f, Col({ 1, 1, 1 }));
    }

    MeshData Rock(uint32_t seed, float radius)
    {
        Rng r(seed);
        MeshData m = Shapes::Sphere({ 0, 0, 0 }, { radius * 1.2f, radius * 0.65f, radius }, 7, 4, Col({ 1, 1, 1 }));
        for (int c = 0; c < 5; ++c)   // 깎은 돌: 몇 면을 평평하게 눌러 각진 덩어리로
        {
            XMVECTOR n = XMVector3Normalize(V3(r.Normal(), r.Normal() * 0.6f, r.Normal()));
            const float d = radius * r.Range(0.55f, 0.8f);
            for (auto& v : m.vertices)
            {
                XMVECTOR p = XMLoadFloat3(&v.position);
                const float h = XMVectorGetX(XMVector3Dot(p, n));
                if (h > d) { XMStoreFloat3(&v.position, p - n * (h - d)); XMStoreFloat3(&v.normal, n); }
            }
        }
        return m;
    }

    MeshData MushroomStalk() { return Shapes::Frustum(0.045f, 0.035f, 0.22f, 12, Col({ 1, 1, 1 })); }

    MeshData MushroomCap()
    {
        MeshData m = Shapes::Frustum(0.15f, 0.03f, 0.09f, 20, Col({ 1, 1, 1 }));
        m.Transform(XMMatrixTranslation(0, 0.19f, 0));
        return m;
    }

    MeshData OrientedBox(const XMFLOAT3& c, const XMFLOAT3& size, float yaw)
    {
        MeshData m = Shapes::Box({ 0, 0, 0 }, { size.x * 0.5f, size.y * 0.5f, size.z * 0.5f }, Col({ 1, 1, 1 }));
        m.Transform(XMMatrixRotationY(-yaw) * XMMatrixTranslation(c.x, c.y, c.z));   // yaw: +x → +z 쪽 회전
        return m;
    }
}
