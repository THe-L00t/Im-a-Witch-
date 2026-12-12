#include "Mesh.h"
#include "../RHI/Device.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    uint32_t PackColor(const XMFLOAT3& c, float a)
    {
        auto q = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return q(c.x) | (q(c.y) << 8) | (q(c.z) << 16) | (q(a) << 24);
    }

    uint32_t PackFlow(const XMFLOAT3& d)
    {
        const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (len < 1e-6f)
            return 0;
        auto q = [len](float v) { return static_cast<uint32_t>(std::clamp(v / len * 0.5f + 0.5f, 0.0f, 1.0f) * 1023.0f + 0.5f); };
        return q(d.x) | (q(d.y) << 10) | (q(d.z) << 20) | (1u << 30);
    }

    XMFLOAT3 UnpackFlow(uint32_t f)
    {
        if ((f >> 30) == 0)
            return { 0, 0, 0 };
        auto u = [](uint32_t v) { return float(v & 1023u) / 1023.0f * 2.0f - 1.0f; };
        XMFLOAT3 r;
        XMStoreFloat3(&r, XMVector3Normalize(XMVectorSet(u(f), u(f >> 10), u(f >> 20), 0)));
        return r;
    }

    XMFLOAT3 SrgbToLinear(uint32_t hex)
    {
        auto ch = [](uint32_t v) {
            float c = static_cast<float>(v & 0xFF) / 255.0f;
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        };
        return { ch(hex >> 16), ch(hex >> 8), ch(hex) };
    }

    XMUINT2 PackSkin(const uint32_t joints[4], const float weights[4])
    {
        float sum = 0;
        for (int k = 0; k < 4; ++k) sum += std::max(weights[k], 0.0f);
        if (sum <= 0) return RigidSkin(joints[0]);
        uint32_t q[4], total = 0;
        for (int k = 0; k < 4; ++k) { q[k] = uint32_t(std::max(weights[k], 0.0f) / sum * 255.0f + 0.5f); total += q[k]; }
        q[0] = uint32_t(int(q[0]) + 255 - int(total));   // 합을 정확히 255로
        XMUINT2 s{ 0, 0 };
        for (int k = 0; k < 4; ++k)
        {
            s.x |= (joints[k] & 255u) << (8 * k);
            s.y |= (q[k] & 255u) << (8 * k);
        }
        return s;
    }

    // ────────────────────────────────────────────────────────────── MeshData

    void MeshData::SetRigid(uint32_t joint)
    {
        skin.assign(vertices.size(), RigidSkin(joint));
    }

    void MeshData::Append(const MeshData& other)
    {
        const uint32_t base = static_cast<uint32_t>(vertices.size());
        if (!skin.empty() || !other.skin.empty())
        {
            skin.resize(base, RigidSkin(0));
            if (other.skin.empty()) skin.insert(skin.end(), other.vertices.size(), RigidSkin(0));
            else skin.insert(skin.end(), other.skin.begin(), other.skin.end());
        }
        vertices.insert(vertices.end(), other.vertices.begin(), other.vertices.end());
        indices.reserve(indices.size() + other.indices.size());
        for (uint32_t i : other.indices)
            indices.push_back(base + i);
    }

    void MeshData::Transform(FXMMATRIX m)
    {
        for (auto& v : vertices)
        {
            XMVECTOR p = XMVector3Transform(XMLoadFloat3(&v.position), m);
            XMVECTOR n = XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(&v.normal), m));
            XMStoreFloat3(&v.position, p);
            XMStoreFloat3(&v.normal, n);
            if (v.flow)
            {
                const XMFLOAT3 f = UnpackFlow(v.flow);
                XMFLOAT3 r;
                XMStoreFloat3(&r, XMVector3TransformNormal(XMLoadFloat3(&f), m));
                v.flow = PackFlow(r);
            }
        }
    }

    void MeshData::SetFlow(const XMFLOAT3& direction)
    {
        const uint32_t packed = PackFlow(direction);
        for (auto& v : vertices)
            v.flow = packed;
    }

    void MeshData::ComputeBounds(XMFLOAT3& center, float& radius) const
    {
        if (vertices.empty()) { center = { 0, 0, 0 }; radius = 0; return; }
        XMVECTOR mn = XMLoadFloat3(&vertices[0].position), mx = mn;
        for (auto& v : vertices)
        {
            XMVECTOR p = XMLoadFloat3(&v.position);
            mn = XMVectorMin(mn, p);
            mx = XMVectorMax(mx, p);
        }
        XMVECTOR c = (mn + mx) * 0.5f;
        float r2 = 0;
        for (auto& v : vertices)
            r2 = std::max(r2, XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&v.position) - c)));
        XMStoreFloat3(&center, c);
        radius = std::sqrt(r2);
    }

    // ────────────────────────────────────────────────────────────── MeshBuilder

    uint32_t MeshBuilder::AddVertex(const XMFLOAT3& p, const XMFLOAT3& n, const XMFLOAT2& uv, uint32_t color, uint32_t flow)
    {
        gpu::GpuVertex v{};
        v.position = p;
        v.normal = n;
        v.uv = uv;
        v.color = color;
        v.flow = flow;
        m_data.vertices.push_back(v);
        return static_cast<uint32_t>(m_data.vertices.size() - 1);
    }

    void MeshBuilder::AddTriangle(uint32_t a, uint32_t b, uint32_t c, const XMFLOAT3& outward)
    {
        // 왼손 좌표계·시계 방향 앞면에서는 cross(b-a, c-a)가 앞면 쪽을 가리킨다.
        XMVECTOR pa = XMLoadFloat3(&m_data.vertices[a].position);
        XMVECTOR pb = XMLoadFloat3(&m_data.vertices[b].position);
        XMVECTOR pc = XMLoadFloat3(&m_data.vertices[c].position);
        XMVECTOR n = XMVector3Cross(pb - pa, pc - pa);
        if (XMVectorGetX(XMVector3Dot(n, XMLoadFloat3(&outward))) < 0.0f)
            std::swap(b, c);
        m_data.indices.push_back(a);
        m_data.indices.push_back(b);
        m_data.indices.push_back(c);
    }

    // ────────────────────────────────────────────────────────────── Shapes

    MeshData Shapes::Box(const XMFLOAT3& c, const XMFLOAT3& he, uint32_t color)
    {
        struct Face { XMFLOAT3 n, u, v; };
        const Face faces[6] =
        {
            { { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } }, { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
            { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
            { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } }, { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 1, 0 } },
        };
        MeshBuilder b;
        for (const Face& f : faces)
        {
            uint32_t idx[4];
            const float su[4] = { -1, 1, 1, -1 }, sv[4] = { -1, -1, 1, 1 };
            for (int k = 0; k < 4; ++k)
            {
                XMFLOAT3 p{
                    c.x + (f.n.x + f.u.x * su[k] + f.v.x * sv[k]) * he.x,
                    c.y + (f.n.y + f.u.y * su[k] + f.v.y * sv[k]) * he.y,
                    c.z + (f.n.z + f.u.z * su[k] + f.v.z * sv[k]) * he.z };
                idx[k] = b.AddVertex(p, f.n, { (su[k] + 1) * 0.5f, (sv[k] + 1) * 0.5f }, color);
            }
            b.AddTriangle(idx[0], idx[1], idx[2], f.n);
            b.AddTriangle(idx[0], idx[2], idx[3], f.n);
        }
        // 길쭉한 상자(널·보·기둥): 긴 변 방향으로 붓 자국과 나무결이 난다
        MeshData m = b.Take();
        const float e[3] = { he.x, he.y, he.z };
        int longest = e[0] >= e[1] ? (e[0] >= e[2] ? 0 : 2) : (e[1] >= e[2] ? 1 : 2);
        const float second = std::max(e[(longest + 1) % 3], e[(longest + 2) % 3]);
        if (e[longest] >= 2.5f * second)
            m.SetFlow({ longest == 0 ? 1.0f : 0.0f, longest == 1 ? 1.0f : 0.0f, longest == 2 ? 1.0f : 0.0f });
        return m;
    }

    MeshData Shapes::Frustum(float r0, float r1, float height, int segments, uint32_t color)
    {
        MeshBuilder b;
        const float slope = (r0 - r1) / height;            // 옆면 법선의 y 성분 비율
        const float ny = slope / std::sqrt(1.0f + slope * slope);
        const float nr = 1.0f / std::sqrt(1.0f + slope * slope);

        std::vector<uint32_t> bottom, top;
        for (int i = 0; i <= segments; ++i)
        {
            float a = XM_2PI * float(i) / float(segments);
            float cx = std::cos(a), sz = std::sin(a);
            XMFLOAT3 n{ cx * nr, ny, sz * nr };
            bottom.push_back(b.AddVertex({ cx * r0, 0, sz * r0 }, n, { float(i) / segments, 0 }, color));
            top.push_back(b.AddVertex({ cx * r1, height, sz * r1 }, n, { float(i) / segments, 1 }, color));
        }
        for (int i = 0; i < segments; ++i)
        {
            float a = XM_2PI * (float(i) + 0.5f) / float(segments);
            XMFLOAT3 out{ std::cos(a), 0, std::sin(a) };
            b.AddTriangle(bottom[i], top[i], top[i + 1], out);
            b.AddTriangle(bottom[i], top[i + 1], bottom[i + 1], out);
        }
        // 뚜껑
        uint32_t cb = b.AddVertex({ 0, 0, 0 }, { 0, -1, 0 }, { 0.5f, 0.5f }, color);
        std::vector<uint32_t> ring0;
        for (int i = 0; i <= segments; ++i)
        {
            float a = XM_2PI * float(i) / float(segments);
            ring0.push_back(b.AddVertex({ std::cos(a) * r0, 0, std::sin(a) * r0 }, { 0, -1, 0 }, { 0, 0 }, color));
        }
        for (int i = 0; i < segments; ++i)
            b.AddTriangle(cb, ring0[i], ring0[i + 1], { 0, -1, 0 });
        if (r1 > 0.0f)
        {
            uint32_t ct = b.AddVertex({ 0, height, 0 }, { 0, 1, 0 }, { 0.5f, 0.5f }, color);
            std::vector<uint32_t> ring1;
            for (int i = 0; i <= segments; ++i)
            {
                float a = XM_2PI * float(i) / float(segments);
                ring1.push_back(b.AddVertex({ std::cos(a) * r1, height, std::sin(a) * r1 }, { 0, 1, 0 }, { 0, 0 }, color));
            }
            for (int i = 0; i < segments; ++i)
                b.AddTriangle(ct, ring1[i], ring1[i + 1], { 0, 1, 0 });
        }
        return b.Take();
    }

    MeshData Shapes::Gable(float hx, float hz, float h, uint32_t color)
    {
        MeshBuilder b;
        const XMFLOAT3 pts[6] = {
            { -hx, 0, -hz }, { -hx, 0, hz }, { -hx, h, 0 },   // 서쪽 박공
            {  hx, 0, -hz }, {  hx, 0, hz }, {  hx, h, 0 } }; // 동쪽 박공
        auto face = [&](std::initializer_list<int> ids, XMFLOAT3 n)
        {
            std::vector<uint32_t> v;
            for (int i : ids) v.push_back(b.AddVertex(pts[i], n, { 0, 0 }, color));
            for (size_t k = 1; k + 1 < v.size(); ++k)
                b.AddTriangle(v[0], v[k], v[k + 1], n);
        };
        const float len = std::sqrt(h * h + hz * hz);
        face({ 0, 1, 2 }, { -1, 0, 0 });
        face({ 3, 4, 5 }, { 1, 0, 0 });
        face({ 0, 3, 5, 2 }, { 0, hz / len, -h / len });
        face({ 1, 2, 5, 4 }, { 0, hz / len, h / len });
        face({ 0, 1, 4, 3 }, { 0, -1, 0 });
        return b.Take();
    }

    MeshData Shapes::Sphere(const XMFLOAT3& c, const XMFLOAT3& r, int seg, int rings, uint32_t color)
    {
        MeshBuilder b;
        std::vector<uint32_t> idx;
        for (int j = 0; j <= rings; ++j)
        {
            const float v = float(j) / rings, th = v * XM_PI;
            for (int i = 0; i <= seg; ++i)
            {
                const float u = float(i) / seg, ph = u * XM_2PI;
                const XMFLOAT3 d{ std::sin(th) * std::cos(ph), -std::cos(th), std::sin(th) * std::sin(ph) };
                XMVECTOR n = XMVector3Normalize(XMVectorSet(d.x / r.x, d.y / r.y, d.z / r.z, 0));
                XMFLOAT3 nf; XMStoreFloat3(&nf, n);
                idx.push_back(b.AddVertex({ c.x + d.x * r.x, c.y + d.y * r.y, c.z + d.z * r.z }, nf, { u, v }, color));
            }
        }
        const XMVECTOR center = XMLoadFloat3(&c);
        auto out = [&](uint32_t a) { XMFLOAT3 o; XMStoreFloat3(&o, XMLoadFloat3(&b.Data().vertices[a].position) - center); return o; };
        for (int j = 0; j < rings; ++j)
            for (int i = 0; i < seg; ++i)
            {
                const uint32_t a = idx[j * (seg + 1) + i], b1 = a + 1, c1 = a + seg + 1, d1 = c1 + 1;
                if (j > 0) b.AddTriangle(a, b1, d1, out(a));
                if (j + 1 < rings) b.AddTriangle(a, d1, c1, out(a));
            }
        return b.Take();
    }

    MeshData Shapes::Limb(const XMFLOAT3& p0, const XMFLOAT3& p1, float r0, float r1, int seg, uint32_t color)
    {
        XMVECTOR a = XMLoadFloat3(&p0), d = XMLoadFloat3(&p1) - a;
        const float len = XMVectorGetX(XMVector3Length(d));
        MeshData m = Frustum(r0, r1, len, seg, color);
        XMVECTOR y = XMVector3Normalize(d);
        XMVECTOR ref = std::fabs(XMVectorGetY(y)) > 0.95f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 1, 0, 0);
        XMVECTOR x = XMVector3Normalize(XMVector3Cross(y, ref));
        XMVECTOR z = XMVector3Cross(x, y);
        XMMATRIX w(XMVectorSetW(x, 0), XMVectorSetW(y, 0), XMVectorSetW(z, 0), XMVectorSetW(a, 1));
        if (XMVectorGetX(XMMatrixDeterminant(w)) < 0) w.r[2] = -w.r[2];
        m.Transform(w);
        if (len >= 2.5f * 2.0f * std::max(r0, r1))   // 길쭉한 팔다리·막대: 축 방향으로 칠한다
        {
            XMFLOAT3 axis;
            XMStoreFloat3(&axis, y);
            m.SetFlow(axis);
        }
        return m;
    }

    MeshData Shapes::Extrude(const std::vector<XMFLOAT2>& o, float h, uint32_t color)
    {
        MeshBuilder b;
        const size_t n = o.size();
        XMFLOAT2 c{ 0, 0 };
        for (auto& p : o) { c.x += p.x / n; c.y += p.y / n; }
        // 뚜껑 (부채꼴)
        for (int top = 0; top < 2; ++top)
        {
            const float y = top ? h : 0.0f;
            const XMFLOAT3 nn{ 0, top ? 1.0f : -1.0f, 0 };
            const uint32_t cc = b.AddVertex({ c.x, y, c.y }, nn, { 0.5f, 0.5f }, color);
            std::vector<uint32_t> ring;
            for (auto& p : o) ring.push_back(b.AddVertex({ p.x, y, p.y }, nn, { 0, 0 }, color));
            for (size_t i = 0; i < n; ++i) b.AddTriangle(cc, ring[i], ring[(i + 1) % n], nn);
        }
        // 옆면
        for (size_t i = 0; i < n; ++i)
        {
            const XMFLOAT2 p = o[i], q = o[(i + 1) % n];
            XMFLOAT3 nn{ q.y - p.y, 0, -(q.x - p.x) };
            const float l = std::sqrt(nn.x * nn.x + nn.z * nn.z);
            nn.x /= l; nn.z /= l;
            const XMFLOAT2 mid{ (p.x + q.x) * 0.5f - c.x, (p.y + q.y) * 0.5f - c.y };
            if (nn.x * mid.x + nn.z * mid.y < 0) { nn.x = -nn.x; nn.z = -nn.z; }
            const uint32_t a = b.AddVertex({ p.x, 0, p.y }, nn, { 0, 0 }, color), b1 = b.AddVertex({ q.x, 0, q.y }, nn, { 1, 0 }, color);
            const uint32_t c1 = b.AddVertex({ p.x, h, p.y }, nn, { 0, 1 }, color), d1 = b.AddVertex({ q.x, h, q.y }, nn, { 1, 1 }, color);
            b.AddTriangle(a, b1, d1, nn);
            b.AddTriangle(a, d1, c1, nn);
        }
        return b.Take();
    }

    // ────────────────────────────────────────────────────────────── MeshPool

    void MeshPool::Initialize(rhi::Device& device, uint32_t maxVertices, uint32_t maxIndices)
    {
        m_device = &device;
        m_maxVertices = maxVertices;
        m_maxIndices = maxIndices;
        m_vertexBuffer = device.CreateBuffer(UINT64(maxVertices) * sizeof(gpu::GpuVertex));
        m_indexBuffer = device.CreateBuffer(UINT64(maxIndices) * sizeof(uint32_t));
        m_vertexSrv = device.CreateStructuredSrv(m_vertexBuffer.Get(), maxVertices, sizeof(gpu::GpuVertex));
        m_skinBuffer = device.CreateBuffer(UINT64(maxVertices) * sizeof(XMUINT2));
        m_skinSrv = device.CreateStructuredSrv(m_skinBuffer.Get(), maxVertices, sizeof(XMUINT2));
    }

    MeshHandle MeshPool::Add(const MeshData& data)
    {
        if (m_vertexCount + data.vertices.size() > m_maxVertices || m_indexCount + data.indices.size() > m_maxIndices)
            throw std::runtime_error("Mesh pool full");
        MeshHandle h;
        h.vertexOffset = m_vertexCount;
        h.vertexCount = static_cast<uint32_t>(data.vertices.size());
        h.indexOffset = m_indexCount;
        h.indexCount = static_cast<uint32_t>(data.indices.size());
        data.ComputeBounds(h.boundsCenter, h.boundsRadius);

        m_device->UploadBuffer(m_vertexBuffer.Get(), UINT64(h.vertexOffset) * sizeof(gpu::GpuVertex),
                               data.vertices.data(), UINT64(h.vertexCount) * sizeof(gpu::GpuVertex),
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        m_device->UploadBuffer(m_indexBuffer.Get(), UINT64(h.indexOffset) * sizeof(uint32_t),
                               data.indices.data(), UINT64(h.indexCount) * sizeof(uint32_t),
                               D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);   // 레이 트레이싱 BLAS 입력도 됨
        if (!data.skin.empty())
        {
            if (data.skin.size() != data.vertices.size())
                throw std::runtime_error("Mesh skin count != vertex count");
            m_device->UploadBuffer(m_skinBuffer.Get(), UINT64(h.vertexOffset) * sizeof(XMUINT2),
                                   data.skin.data(), UINT64(h.vertexCount) * sizeof(XMUINT2),
                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        m_vertexCount += h.vertexCount;
        m_indexCount += h.indexCount;
        return h;
    }

    MeshHandle MeshPool::AddIndexOnly(const std::vector<uint32_t>& indices)
    {
        if (m_indexCount + indices.size() > m_maxIndices)
            throw std::runtime_error("Mesh pool full");
        MeshHandle h;
        h.indexOffset = m_indexCount;
        h.indexCount = static_cast<uint32_t>(indices.size());
        m_device->UploadBuffer(m_indexBuffer.Get(), UINT64(h.indexOffset) * sizeof(uint32_t),
                               indices.data(), UINT64(h.indexCount) * sizeof(uint32_t),
                               D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);   // 레이 트레이싱 BLAS 입력도 됨
        m_indexCount += h.indexCount;
        return h;
    }

    D3D12_INDEX_BUFFER_VIEW MeshPool::IndexView() const
    {
        D3D12_INDEX_BUFFER_VIEW v{};
        v.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
        v.SizeInBytes = m_maxIndices * sizeof(uint32_t);
        v.Format = DXGI_FORMAT_R32_UINT;
        return v;
    }
}
