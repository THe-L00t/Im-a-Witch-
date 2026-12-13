#include "WorldGen.h"
#include "StandInMeshes.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    namespace
    {
        constexpr float kWorldHalf = 64.0f;          // 128m × 128m 시험 맵
        constexpr float kCell = 0.125f;               // 높이맵 칸 12.5cm
        constexpr float kSqrt2 = 1.41421356f;

        // ── 목업 장면 구성 (scene_s1.py, Blender (x,y) = 여기 (x,z)) ──
        constexpr float X0 = -0.9f, X1 = 1.9f, Y0 = 3.0f, Y1 = 6.6f, ZT = 2.2f, HPAD = 0.3f;   // 집
        constexpr float kWaterDepth = 0.32f;                                                // 수면 = 바탕 높이 - 0.32
        struct Oak { float x, z, H, CR, trunk; uint32_t seed; };
        const Oak kOaks[2] = { { -2.75f, 1.15f, 6.6f, 3.0f, 1.6f, 3 }, { 3.3f, 1.95f, 4.6f, 1.9f, 1.25f, 8 } };

        float Smooth(float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3 - 2 * t); }
        float Gauss(float x, float z, float cx, float cz, float h, float sigma)
        {
            const float dx = x - cx, dz = z - cz;
            return h * std::exp(-(dx * dx + dz * dz) / (2.0f * sigma * sigma));
        }

        float Hash(int x, int y)
        {
            uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return float((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF);
        }
        float ValueNoise(float x, float y)
        {
            const int ix = int(std::floor(x)), iy = int(std::floor(y));
            const float fx = x - ix, fy = y - iy;
            const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
            const float a = Hash(ix, iy), b = Hash(ix + 1, iy), c = Hash(ix, iy + 1), d = Hash(ix + 1, iy + 1);
            return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
        }
        // -1..1 근처 (Blender mathutils.noise 비슷하게)
        float Noise(float x, float y) { return ((ValueNoise(x, y) * 0.65f + ValueNoise(x * 2.1f + 5.2f, y * 2.1f + 1.3f) * 0.35f) - 0.5f) * 2.2f; }

        // 원점에서 멀어질수록 1 (목업 장면 바깥의 시험 들판 기복이 켜짐)
        float FarWeight(float x, float z) { return Smooth(8.0f, 20.0f, std::sqrt(x * x + z * z)); }

        // 개울 중심선에서 옆으로 벗어난 거리, 부호 있음 (목업: x - y = 3.5 대각선, 멀리서는 굽이침)
        float StreamCoord(float x, float z)
        {
            const float along = (x + z) / kSqrt2;
            return ((x - z) - 3.5f) / kSqrt2 + FarWeight(x, z) * 1.4f * std::sin(along * 0.11f);
        }
        // 개울 중심선까지 거리
        float StreamDist(float x, float z) { return std::fabs(StreamCoord(x, z)); }
        // 개울이 흐르는 방향 (중심선의 접선, +x+z 쪽으로)
        XMFLOAT2 StreamDir(float x, float z)
        {
            const float e = 0.05f;
            const float gx = StreamCoord(x + e, z) - StreamCoord(x - e, z), gz = StreamCoord(x, z + e) - StreamCoord(x, z - e);
            const float l = std::max(std::hypot(gx, gz), 1e-6f);
            return { -gz / l, gx / l };
        }

        // 큰 바탕 기복 (원점 근처는 0). 수면은 이 바탕을 따라간다.
        float BaseHeight(float x, float z)
        {
            const float w = FarWeight(x, z);
            return w * (Gauss(x, z, 22.0f, 18.0f, 3.0f, 9.0f) + Gauss(x, z, -30.0f, -25.0f, 2.2f, 11.0f) +
                        0.45f * std::sin(x * 0.045f + 1.3f) * std::cos(z * 0.038f));
        }

        float Height(float x, float z)
        {
            // scene_s1.py hgt(): 북서 언덕 + 남서 둔덕 + 잔 기복, 개울 쪽 둑, 개울 바닥, 집터 평탄
            float h = 0.12f + Gauss(x, z, -3.6f, 3.4f, 1.15f, 2.3f) + Gauss(x, z, -2.1f, -2.6f, 0.5f, 1.1f) + 0.14f * Noise(x * 0.5f, z * 0.5f);
            const float w = FarWeight(x, z);
            h += w * (0.14f * std::sin(x * 0.61f + 0.2f) * std::sin(z * 0.53f + 1.1f) + Gauss(x, z, -14.0f, 12.0f, 0.9f, 4.0f));
            const float sd = StreamDist(x, z);
            h = -0.2f + (h + 0.2f) * Smooth(1.0f, 2.4f, sd);
            if (sd < 1.0f) h = -0.68f + 0.48f * Smooth(0.25f, 1.0f, sd);
            const float dx = std::max({ X0 - x, x - X1, 0.0f }), dz = std::max({ Y0 - z, z - Y1, 0.0f });
            const float pad = 1.0f - Smooth(0.0f, 0.8f, std::sqrt(dx * dx + dz * dz));
            h = h * (1 - pad) + HPAD * pad;
            return BaseHeight(x, z) + h;
        }

        // ── 시험용 용암 자리 (시작 지점의 남동쪽, 개울·숲에서 떨어진 곳). 분출구에서 흘러내려 못에 고인다.
        //    용암 셰이더와 용암빛을 확인하려고 만든 것이다. 실제 맵에서는 맵 데이터(수면 높이·액체 지도)가 정한다.
        const XMFLOAT2 kLavaPath[5] = { { 27.5f, -17.5f }, { 29.4f, -19.3f }, { 31.0f, -20.0f }, { 32.6f, -21.3f }, { 34.6f, -22.6f } };
        constexpr float kLavaPool = 2.2f;   // 못의 반지름
        struct LavaSpot
        {
            float sdf = 1e9f;        // 용암 가장자리까지의 거리 (안쪽이 음수)
            float along = 0.0f;      // 분출구 0 → 못 1 (용암 면의 높이를 정한다)
            XMFLOAT2 flow{ 0, 0 };   // 흐름 속도 (m/s)
        };
        LavaSpot LavaAt(float x, float z)
        {
            LavaSpot out;
            if (std::fabs(x - 31.0f) > 12.0f || std::fabs(z + 20.0f) > 12.0f)
                return out;
            float len[4], total = 0.0f;
            for (int i = 0; i < 4; ++i)
            {
                len[i] = std::hypot(kLavaPath[i + 1].x - kLavaPath[i].x, kLavaPath[i + 1].y - kLavaPath[i].y);
                total += len[i];
            }
            const float wobble = 0.16f * Noise(x * 1.3f, z * 1.3f);   // 가장자리를 들쭉날쭉하게
            float acc = 0.0f;
            // 흐름 방향은 가까운 마디들의 방향을 거리로 섞어 정한다 — 가장 가까운 마디 하나만 쓰면 꺾이는 곳에서 방향이 끊기고,
            // 흐름이 끊긴 자리에서는 용암 무늬가 찢어진다.
            XMFLOAT2 dirSum{ 0, 0 };
            for (int i = 0; i < 4; ++i)   // 물길
            {
                const XMFLOAT2 a = kLavaPath[i], b = kLavaPath[i + 1];
                const float dx = b.x - a.x, dz = b.y - a.y;
                const float t = std::clamp(((x - a.x) * dx + (z - a.y) * dz) / (len[i] * len[i]), 0.0f, 1.0f);
                const float s = (acc + t * len[i]) / total;
                const float center = std::hypot(x - (a.x + dx * t), z - (a.y + dz * t));
                const float d = center - (0.42f + 0.25f * s) + wobble;
                const float weight = std::exp(-center * center / (0.9f * 0.9f));
                dirSum.x += dx / len[i] * weight;
                dirSum.y += dz / len[i] * weight;
                if (d < out.sdf)
                {
                    out.sdf = d;
                    out.along = s;
                }
                acc += len[i];
            }
            {
                const float l = std::max(std::hypot(dirSum.x, dirSum.y), 1e-6f);
                const float speed = 0.06f + 0.26f * Smooth(0.0f, -0.4f, out.sdf);   // 가운데가 빠르다
                out.flow = { dirSum.x / l * speed, dirSum.y / l * speed };
            }
            const XMFLOAT2 c = kLavaPath[4];   // 못
            const float rx = x - c.x, rz = z - c.y, rr = std::hypot(rx, rz);
            const float pool = rr - kLavaPool + wobble * 1.5f;
            out.along += (1.0f - out.along) * (1.0f - Smooth(0.0f, 1.0f, pool));   // 못에 가까워지면 못의 높이로 내려온다
            {
                // 못에서는 천천히 돈다 (가운데로 갈수록 느리다). 물길의 흐름에서 못의 흐름으로 0.8m에 걸쳐 넘어간다.
                const float speed = 0.07f * std::min(rr / kLavaPool, 1.0f);
                const XMFLOAT2 swirl = rr > 1e-3f ? XMFLOAT2{ -rz / rr * speed, rx / rr * speed } : XMFLOAT2{ 0, 0 };
                const float inPool = 1.0f - Smooth(-0.6f, 0.2f, pool);
                out.flow = { out.flow.x + (swirl.x - out.flow.x) * inPool, out.flow.y + (swirl.y - out.flow.y) * inPool };
            }
            out.sdf = std::min(out.sdf, pool);
            return out;
        }
        float LavaLevel(float along) { return BaseHeight(kLavaPath[4].x, kLavaPath[4].y) + 0.05f + 0.5f * (1.0f - along); }

        // 액체 지도의 흐름 한 성분 (셰이더 Common.hlsli kFlowMax = 2m/s와 맞춘다): 128 = 멈춤
        uint32_t EncodeFlow(float v) { return uint32_t(std::clamp(int(std::lround(128.0f + v / 2.0f * 127.0f)), 1, 255)); }

        // ── 생태 구역 (scene_s1.py zones) ──
        XMFLOAT2 PathPoint(int i) { return { -5.0f + i * 0.66f, 0.9f - i * 0.14f }; }
        float PathDist(float x, float z)
        {
            float d = 1e9f;
            for (int i = 0; i < 16; ++i) { const XMFLOAT2 p = PathPoint(i); d = std::min(d, std::hypot(x - p.x, z - p.y)); }
            return d;
        }
        const float kBridgeAngle = std::atan2(-0.14f, 0.66f);
        const XMFLOAT2 kBridgeCenter{ 2.75f, -0.75f };
        bool Blocked(float x, float z, float r)   // 디딤돌·다리 위
        {
            if (PathDist(x, z) < r) return true;
            const float qx = x - kBridgeCenter.x, qz = z - kBridgeCenter.y;
            const float u = qx * std::cos(kBridgeAngle) + qz * std::sin(kBridgeAngle);
            const float v = -qx * std::sin(kBridgeAngle) + qz * std::cos(kBridgeAngle);
            return std::fabs(u) < 1.3f && std::fabs(v) < 0.55f;
        }
        bool InHouse(float x, float z, float m) { return x > X0 - m && x < X1 + m && z > Y0 - m && z < Y1 + m; }

        struct Zones { float dp, sd, lawn, shade, moist, nz; bool bare; };

        struct TreeSpot { float x, z, cr; };
        std::vector<TreeSpot> g_trees;

        Zones ZonesAt(float x, float z)
        {
            Zones zn;
            zn.dp = PathDist(x, z);
            zn.sd = StreamDist(x, z);
            zn.bare = zn.dp < 0.26f || zn.sd < 0.8f || InHouse(x, z, 0.12f);
            zn.lawn = std::clamp(1 - (zn.dp - 0.26f) / 0.55f, 0.0f, 1.0f);
            if (x > X0 - 0.6f && x < X1 + 0.6f && z > Y0 - 0.9f && z < Y1 + 0.6f) zn.lawn = std::max(zn.lawn, 0.8f);   // 집 앞 마당
            zn.shade = 0;
            for (const TreeSpot& t : g_trees)
            {
                if (std::fabs(x - t.x) > t.cr || std::fabs(z - t.z) > t.cr) continue;
                zn.shade = std::max(zn.shade, std::clamp(1 - std::hypot(x - t.x, z - t.z) / (t.cr * 0.85f), 0.0f, 1.0f));
            }
            zn.moist = std::clamp(1 - (zn.sd - 0.86f) / 0.8f, 0.0f, 1.0f);
            zn.nz = Noise(x * 0.7f, z * 0.7f) * 0.5f;
            return zn;
        }

        struct Rng
        {
            uint32_t s;
            explicit Rng(uint32_t seed) : s(seed ? seed : 1) {}
            uint32_t Next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
            float Unit() { return float(Next() >> 8) / float(1u << 24); }
            float Range(float a, float b) { return a + (b - a) * Unit(); }
        };

        XMFLOAT3 Lin(uint32_t hex) { return SrgbToLinear(hex); }
        XMFLOAT3 MixC(const XMFLOAT3& a, const XMFLOAT3& b, float t) { return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; }

        // ── 재질 (lib4.py toon() 인자 그대로) ──
        const XMFLOAT3 kTintGreen{ 0.40f, 0.58f, 0.80f }, kTintEarth{ 0.66f, 0.50f, 0.72f }, kTintBark{ 0.62f, 0.58f, 0.74f };
        const XMFLOAT3 kTintStone{ 0.58f, 0.56f, 0.82f }, kTintCool{ 0.50f, 0.52f, 0.82f }, kTintWhite{ 0.62f, 0.64f, 0.86f };
        const XMFLOAT3 kTintWall{ 0.72f, 0.62f, 0.84f }, kTintRoof{ 0.80f, 0.52f, 0.70f }, kTintHerb{ 0.62f, 0.68f, 0.88f };

        gpu::GpuMaterial Toon(uint32_t baseHex, XMFLOAT3 tint, uint32_t flags, float rim = 0.35f, float ao = 1.0f)
        {
            gpu::GpuMaterial m{};
            m.baseColor = Lin(baseHex);
            m.baseColor2 = m.baseColor;
            m.shadowTint = tint;
            m.flags = flags;
            m.rimStrength = rim;
            m.aoStrength = ao;
            m.aoDistance = 0.9f;        // lib4 toon() 기본 AO 거리
            m.sectionColor = m.baseColor;
            m.outlineWidth = 0.012f;    // 셰이딩 규칙 6: 1.2cm
            m.outlineColor = { m.baseColor.x * 0.35f, m.baseColor.y * 0.3f, m.baseColor.z * 0.35f };
            m.noiseStretch = { 1, 1, 1 };
            m.noiseScale = 3.0f;
            m.texMode = TEX_FLAT;
            // 색상 이동 최대각 (회화풍 툰): 식물은 빛 10° / 그늘 18°, 그 밖은 10° / 12°.
            // 그늘 쪽 각을 키운 것은 그림자가 밝기뿐 아니라 색으로도 또렷이 갈리게 하려는 것 (사용자: "그림자 더 확실하게 구분되게")
            // 이 각은 최대각이고, 렌더러의 hueShiftScale(기본 0.35)이 곱해진다 — 아케인식 그늘 표현을 적용한 뒤로는 실제 이동이 작다.
            const bool plant = (flags & MATERIAL_THIN) != 0;
            m.hueShiftLit = XMConvertToRadians(10.0f);
            m.hueShiftShade = XMConvertToRadians(plant ? 18.0f : 12.0f);
            m.bandSoftness = 1.0f;
            m.bounceColor = m.baseColor;   // 주변에 되비치는 색. 정점색으로 칠하는 식물은 아래에서 따로 넣는다
            // 붓결: 식물은 약하게 (풀잎·잎 하나하나의 색 변화가 이미 있다)
            m.brushScale = 3.0f;
            m.brushAmount = plant ? 0.6f : 1.0f;
            m.baseColor3 = m.baseColor;
            m.patchSoftness = 0.02f;
            m.warp = 0.35f;
            return m;
        }
        // 불규칙 색면: 기본색·hex2가 얼룩으로 섞이고, hex3(0 = 없음)이 드문드문 얹힌다
        gpu::GpuMaterial Noise3(gpu::GpuMaterial m, uint32_t hex2, float scale, XMFLOAT3 stretch = { 1, 1, 1 }, uint32_t hex3 = 0, float accent = 0.5f)
        {
            m.texMode = TEX_NOISE3;
            m.baseColor2 = Lin(hex2);
            m.noiseScale = scale;
            m.noiseStretch = stretch;
            m.bounceColor = MixC(m.baseColor, m.baseColor2, 0.5f);
            if (hex3)
            {
                m.baseColor3 = Lin(hex3);
                m.accent = accent;
            }
            return m;
        }
        gpu::GpuMaterial Outline(gpu::GpuMaterial m, uint32_t hex) { m.flags |= MATERIAL_OUTLINE; m.outlineColor = Lin(hex); return m; }
        // 붓 면 (아케인풍 칠): 1m에 붓 자국 칸이 scale개. 집·소품·돌에만 쓴다.
        // 식물(풀·꽃·잎·낙엽·줄기·버섯)에는 쓰지 않는다 — 종을 형태와 색으로 구분해야 하므로 색과 면을 흔들지 않는다.
        gpu::GpuMaterial Stroke(gpu::GpuMaterial m, float scale, float amount = 1.0f) { m.strokeScale = scale; m.strokeAmount = amount; return m; }
        // 나무결: 재질 얼룩을 조각의 길이 방향(정점의 붓·결 방향)으로 g배 늘인다. 세운 기둥도 눕힌 널도 제 길이 방향으로 결이 난다.
        gpu::GpuMaterial Grain(gpu::GpuMaterial m, float g) { m.grain = g; return m; }

        // Blender 좌표(x, y, z위)의 상자 → 메시
        MeshData BoxB(XMFLOAT3 mn, XMFLOAT3 mx)
        {
            return Shapes::Box({ (mn.x + mx.x) * 0.5f, (mn.z + mx.z) * 0.5f, (mn.y + mx.y) * 0.5f },
                               { (mx.x - mn.x) * 0.5f, (mx.z - mn.z) * 0.5f, (mx.y - mn.y) * 0.5f }, PackColor({ 1, 1, 1 }));
        }
    }

    void WorldGen::Build(Renderer& r, World& w, float cubeHalfSize)
    {
        // ── 나무 자리 (구역 계산에 먼저 필요)
        Rng rng(12345);
        g_trees.clear();
        for (const Oak& o : kOaks) g_trees.push_back({ o.x, o.z, o.CR });
        std::vector<XMFLOAT4> farTrees;   // x, z, scale, kind
        // 시험 숲: 빽빽한 참나무 숲 한 곳 (갓레이 확인용). 시작 지점 장면 밖.
        const XMFLOAT2 grove0{ -46.0f, 8.0f }, grove1{ -16.0f, 36.0f };
        auto inGrove = [&](float x, float z) { return x > grove0.x - 2 && x < grove1.x + 2 && z > grove0.y - 2 && z < grove1.y + 2; };
        for (float z = grove0.y; z <= grove1.y; z += 3.6f)
            for (float x = grove0.x; x <= grove1.x; x += 3.6f)
            {
                const float tx = x + rng.Range(-1.1f, 1.1f), tz = z + rng.Range(-1.1f, 1.1f);
                if (StreamDist(tx, tz) < 3.5f) continue;
                const float sc = rng.Range(0.9f, 1.15f);
                farTrees.push_back({ tx, tz, sc, float(2 + rng.Next() % 2) });   // 2·3 = 잎이 빽빽한 숲 나무
                g_trees.push_back({ tx, tz, 3.0f * sc });
            }
        for (float z = -kWorldHalf + 6; z < kWorldHalf - 6; z += 13.0f)
            for (float x = -kWorldHalf + 6; x < kWorldHalf - 6; x += 13.0f)
            {
                const float tx = x + rng.Range(-4, 4), tz = z + rng.Range(-4, 4);
                if (std::fabs(tx) < 10 && std::fabs(tz) < 10) continue;
                if (inGrove(tx, tz)) continue;
                if (StreamDist(tx, tz) < 3.5f) continue;
                const float sc = rng.Range(0.85f, 1.2f);
                farTrees.push_back({ tx, tz, sc, float(rng.Next() % 2) });
                g_trees.push_back({ tx, tz, 2.6f * sc });
            }

        // ── 높이맵·수면·지면 색
        Heightfield& hf = w.heightfield;
        const uint32_t n = uint32_t(2.0f * kWorldHalf / kCell) + 1;
        hf.Create(n, n, kCell, { -kWorldHalf, -kWorldHalf });
        w.waterLevel.resize(size_t(n) * n);
        w.groundColor.resize(size_t(n) * n);
        w.liquid.resize(size_t(n) * n);
        // 숲 밀도 = 반경 7m 안 수관 덮임 비율 (1m 격자로 먼저 계산). 덮임 45%부터 70%까지 0→1.
        // 외딴 나무 한두 그루(시작 지점 참나무 포함)는 숲이 아님 → 갓레이 없음.
        const int cn = int(2 * kWorldHalf) + 1;
        std::vector<float> cover(size_t(cn) * cn, 0.0f);
        {
            const float R = 7.0f;
            for (const TreeSpot& t : g_trees)
            {
                const float area = XM_PI * t.cr * t.cr / (XM_PI * R * R);
                const int i0 = std::max(0, int(t.x - R + kWorldHalf)), i1 = std::min(cn - 1, int(t.x + R + kWorldHalf) + 1);
                const int j0 = std::max(0, int(t.z - R + kWorldHalf)), j1 = std::min(cn - 1, int(t.z + R + kWorldHalf) + 1);
                for (int j = j0; j <= j1; ++j)
                    for (int i = i0; i <= i1; ++i)
                    {
                        const float d = std::hypot(i - kWorldHalf - t.x, j - kWorldHalf - t.z);
                        cover[size_t(j) * cn + i] += area * (1.0f - Smooth(R - 1.5f, R, d));
                    }
            }
        }
        auto forestAt = [&](float x, float z)
        {
            const float fx = std::clamp(x + kWorldHalf, 0.0f, float(cn - 1)), fz = std::clamp(z + kWorldHalf, 0.0f, float(cn - 1));
            const int i = std::min(int(fx), cn - 2), j = std::min(int(fz), cn - 2);
            const float u = fx - i, v = fz - j;
            const float c = (cover[size_t(j) * cn + i] * (1 - u) + cover[size_t(j) * cn + i + 1] * u) * (1 - v) +
                            (cover[size_t(j + 1) * cn + i] * (1 - u) + cover[size_t(j + 1) * cn + i + 1] * u) * v;
            return Smooth(0.45f, 0.7f, c);
        };
        const XMFLOAT3 under = Lin(0x5A6C32), under2 = Lin(0x70833C), litter = Lin(0x6E5A3A);
        const XMFLOAT3 trod = Lin(0x9C8466), soil = Lin(0x7A6449), bed = Lin(0x86735A);
        for (uint32_t j = 0; j < n; ++j)
            for (uint32_t i = 0; i < n; ++i)
            {
                const float x = -kWorldHalf + i * kCell, z = -kWorldHalf + j * kCell;
                const size_t k = size_t(j) * n + i;
                hf.At(i, j) = Height(x, z);
                const float sd = StreamDist(x, z);
                w.waterLevel[k] = BaseHeight(x, z) - (sd < 1.05f ? kWaterDepth : 3.0f);

                const Zones zn = ZonesAt(x, z);
                const float v = 0.5f + 0.5f * zn.nz;
                XMFLOAT3 c = MixC(under, under2, std::clamp(v, 0.0f, 1.0f));
                c = MixC(c, litter, zn.shade * 0.6f);
                if (zn.bare) c = MixC(trod, soil, std::clamp((zn.dp - 0.1f) / 0.3f, 0.0f, 1.0f));
                if (zn.sd < 0.85f) c = bed;
                // 목업 scene_s1.py의 지면 지도는 8비트 sRGB 이미지(float_buffer 없음)에 선형 값을 써 넣어,
                // Blender가 그 값을 sRGB로 한 번 더 풀었다 → 실제로 보인 지면 색 = sRGB→선형을 두 번 거친 값 (훨씬 어두움).
                // 승인된 목업의 바닥 색이 이것이므로 그대로 맞춘다.
                auto decode = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
                c = { decode(c.x), decode(c.y), decode(c.z) };

                // 액체 지도: 개울은 중심선을 따라 흐른다 (가운데가 빠르다)
                XMFLOAT2 flow{ 0, 0 };
                uint32_t kind = 0;
                if (sd < 1.3f)
                {
                    const XMFLOAT2 dir = StreamDir(x, z);
                    const float speed = 0.10f + 0.40f * (1.0f - Smooth(0.15f, 1.0f, sd));
                    flow = { dir.x * speed, dir.y * speed };
                }
                // 시험용 용암 자리: 바닥을 파고 둘레에 바위 둑을 올린다. 둘레의 땅은 그을린 현무암 빛.
                const LavaSpot lv = LavaAt(x, z);
                if (lv.sdf < 4.0f)
                {
                    const float level = LavaLevel(lv.along);
                    const float rock = lv.sdf < 0.0f
                        ? level - 0.08f - 0.30f * Smooth(0.0f, -0.6f, lv.sdf)
                        : level - 0.08f + 0.20f * Smooth(0.0f, 0.3f, lv.sdf) + 0.40f * Smooth(0.15f, 1.6f, lv.sdf)
                          + 0.06f * (Noise(x * 2.1f, z * 2.1f) + 1.0f) * Smooth(0.2f, 1.0f, lv.sdf);
                    hf.At(i, j) += (rock - hf.At(i, j)) * (1.0f - Smooth(1.4f, 4.0f, lv.sdf));
                    if (lv.sdf < 0.35f)
                        w.waterLevel[k] = level;
                    if (lv.sdf < 0.6f)
                    {
                        kind = 255;
                        flow = lv.flow;
                    }
                    const XMFLOAT3 rockColor = MixC(Lin(0x4A413D), Lin(0x5E534B), std::clamp(0.5f + 0.5f * Noise(x * 0.9f, z * 0.9f), 0.0f, 1.0f));
                    c = MixC(c, MixC(Lin(0x2C2523), rockColor, Smooth(0.0f, 1.3f, lv.sdf)), 1.0f - Smooth(2.0f, 3.8f, lv.sdf));
                }
                w.liquid[k] = EncodeFlow(flow.x) | (EncodeFlow(flow.y) << 8) | (kind << 16);
                // 알파 = 숲 밀도 (갓레이)
                w.groundColor[k] = PackColor(c, forestAt(x, z));
            }
        r.SetTerrain(hf, cubeHalfSize, w.waterLevel, w.groundColor, w.liquid);

        // ── 텍스처: 대용 식물의 잎 아틀라스 (잎맥·가장자리 색. 모델링 규칙 3.1 — 잎의 UV가 아틀라스의 제 타일을 가리킨다)
        const TextureData leafAtlas = LoadTextureFile(AssetPath(L"Textures\\standin_leaves.png"));
        const uint32_t texLeaves = r.AddTexture(leafAtlas);
        // 색 = 기본색 × 정점색 × 텍스처. 기본색을 그 타일 평균의 역수로 두면, 멀리서(밉이 뭉개진 뒤) 본 색은 정점색 그대로다.
        // 가까이 당기면 잎맥이 잎몸보다 밝고 옅게 보인다. 잎맥을 셰이더로 그리던 값(veinStrength)은 끈다.
        auto leafTextured = [&](gpu::GpuMaterial mat, StandIn::LeafTile tile)
        {
            const XMFLOAT3 avg = AverageColorLinear(leafAtlas, StandIn::LeafTileRect(tile));
            mat.albedoTexture = texLeaves;
            mat.baseColor = { 1.0f / avg.x, 1.0f / avg.y, 1.0f / avg.z };
            mat.veinStrength = 0.0f;
            return mat;
        };

        // ── 재질
        gpu::GpuMaterial m;
        // AO 거리 = 목업 재질의 AO 노드 Distance (grass 0.22, herb 0.15, leaf 0.7, litter 0.2, bark 0.5)
        m = Toon(0xFFFFFF, kTintGreen, MATERIAL_THIN, 0.18f, 0.55f); m.normalUpBlend = 0.8f; m.aoDistance = 0.22f;
        m.bounceColor = Lin(0x78944A);   // 풀: 정점색(종별 초록)의 대략 평균
        m.brushScale = 5.0f;             // 붓자국 20cm: 한 자국이 풀 여러 포기에 걸친다
        m.veinStrength = 0.5f; m.veinCount = 0.0f; m.variation = 1.0f; m.translucency = 0.3f;   // 풀잎: 주맥(용골선)만
        const uint32_t matGrass = r.AddMaterial(leafTextured(m, StandIn::LeafTile::Grass));
        m = Toon(0xFFFFFF, kTintHerb, MATERIAL_THIN, 0.2f, 0.5f); m.normalUpBlend = 0.5f; m.backColor = Lin(0xE6EAC6); m.backMix = 0.15f; m.aoDistance = 0.15f;
        m.hueShiftLit *= 0.5f; m.hueShiftShade *= 0.5f;   // 꽃: 꽃색이 종의 정체성이라 색상 이동을 절반으로
        m.bounceColor = Lin(0x9AAF70);   // 꽃·풀꽃: 잎과 꽃이 섞인 연한 초록
        m.veinStrength = 0.5f; m.veinCount = 5.0f; m.variation = 1.0f; m.translucency = 0.4f;
        const uint32_t matHerb = r.AddMaterial(leafTextured(m, StandIn::LeafTile::Herb));
        m = Toon(0xFFFFFF, kTintGreen, MATERIAL_THIN, 0.25f, 0.7f); m.backColor = Lin(0xB9C78E); m.backMix = 0.45f; m.aoDistance = 0.7f;
        m.bounceColor = Lin(0x5B7633);   // 참나무 잎
        m.brushScale = 4.0f;
        m.veinStrength = 0.6f; m.veinCount = 7.0f; m.variation = 1.0f; m.translucency = 0.6f;   // 주맥 + 측맥 7쌍
        const uint32_t matLeaf = r.AddMaterial(leafTextured(m, StandIn::LeafTile::Oak));
        m = Toon(0xFFFFFF, kTintEarth, MATERIAL_THIN, 0.0f, 0.5f); m.normalUpBlend = 0.85f; m.aoDistance = 0.2f;
        m.bounceColor = Lin(0x8C6E4A);   // 낙엽
        m.veinStrength = 0.4f; m.veinCount = 6.0f; m.variation = 1.0f;
        const uint32_t matLitter = r.AddMaterial(leafTextured(m, StandIn::LeafTile::Litter));
        m = Noise3(Toon(0x5C5146, kTintBark, MATERIAL_SOLID, 0.35f, 0.5f), 0x83786A, 7.0f, { 4, 0.5f, 4 }, 0x6E7354, 0.45f);   // 셋째 색 = 이끼빛
        m.sectionColor = Lin(0xD0AA80);   // 잘린 나무 속 (나이테 색)
        m.aoDistance = 0.5f;
        const uint32_t matBark = r.AddMaterial(m);
        const uint32_t matStone = r.AddMaterial(Stroke(Outline(Noise3(Toon(0xB1A594, kTintStone, MATERIAL_SOLID), 0x958A7C, 4.0f, { 1, 1, 1 }, 0x9C9C76), 0x563E37), 6.0f));   // 이끼 낀 황토빛
        const uint32_t matStone2 = r.AddMaterial(Stroke(Outline(Noise3(Toon(0x8C847A, kTintStone, MATERIAL_SOLID), 0x756E66, 4.0f, { 1, 1, 1 }, 0x7C7488), 0x30292D), 6.0f));   // 보랏빛 회색
        // 아래 집·소품의 색은 팔레트(기획/팔레트.png)에 맞췄다 (2026-12-12, 아케인풍 칠과 함께). 선은 먹빛 잉크 #30292D / 짙은 서가목 #563E37.
        // 디딤돌: 바랜 종이 #D9BDA5 + 벽돌 장미 #C0A092 (이전 #CDBBA0 / #B9A487)
        const uint32_t matPath = r.AddMaterial(Stroke(Outline(Noise3(Toon(0xD9BDA5, { 0.64f, 0.62f, 0.82f }, MATERIAL_SOLID), 0xC0A092, 5.0f, { 1, 1, 1 }, 0xC9A690), 0x563E37), 6.0f));
        // 벽: 고서 양피지 #E3CDB8 + 바랜 종이 #D9BDA5, 드문드문 벽돌 장미 #C0A092 (이전 #EADBC4 / #DCC8AE / #E8CDBE)
        m = Outline(Noise3(Toon(0xE3CDB8, kTintWall, MATERIAL_SOLID), 0xD9BDA5, 2.0f, { 1, 1, 1 }, 0xC0A092, 0.25f), 0x563E37); m.sectionColor = Lin(0xB58E8B);
        const uint32_t matWall = r.AddMaterial(Stroke(m, 4.5f));
        // 기둥·보: 짙은 서가목 #563E37 (이전 #5B4235)
        const uint32_t matBeam = r.AddMaterial(Grain(Stroke(Outline(Noise3(Toon(0x563E37, kTintEarth, MATERIAL_SOLID), 0x6A4E3E, 3.0f, { 1, 6, 1 }), 0x30292D), 7.0f), 6.0f));
        // 지붕: 빛바랜 장미 #B58E8B + 벽돌 장미 #C0A092, 드문드문 광대버섯 적색 #AB5548 (이전 #B9786A / #C28672 / #A8695F)
        const uint32_t matRoof = r.AddMaterial(Stroke(Outline(Noise3(Toon(0xB58E8B, kTintRoof, MATERIAL_SOLID), 0xC0A092, 3.0f, { 1, 1, 1 }, 0xAB5548, 0.35f), 0x563E37), 4.5f));
        const uint32_t matRoof2 = r.AddMaterial(Stroke(Outline(Noise3(Toon(0xA58583, kTintRoof, MATERIAL_SOLID), 0xB58E8B, 3.0f, { 1, 1, 1 }, 0xAB5548, 0.35f), 0x563E37), 4.5f));   // 빛바랜 장미와 황혼 모브 사이
        const uint32_t matWood = r.AddMaterial(Grain(Stroke(Outline(Noise3(Toon(0x8A6450, kTintEarth, MATERIAL_SOLID), 0x76523F, 3.0f, { 1, 8, 1 }, 0x84705F), 0x30292D), 7.0f), 8.0f));   // 오래된 참나무 #8A6450 (팔레트 그대로)   // 바랜 회갈색
        m = Outline(Toon(0xFFD9A0, kTintCool, MATERIAL_SOLID | MATERIAL_EMISSIVE), 0x6E4A2A); m.emissive = 2.5f;
        const uint32_t matGlass = r.AddMaterial(m);
        // 버섯은 식물이다 → 외곽선 없음 (기획안 7.2: 외곽선은 집·소품·인물에만. 식물·지형·물에는 주지 않는다)
        const uint32_t matStalk = r.AddMaterial(Toon(0xF1E8DC, kTintWhite, MATERIAL_SOLID));
        const uint32_t matCap = r.AddMaterial(Toon(0xAB5548, kTintRoof, MATERIAL_SOLID));   // 광대버섯 적색 #AB5548 (팔레트)

        // ── 메시
        uint32_t grass[3][3][2];
        const float grassH[3] = { 0.075f, 0.12f, 0.23f };   // 잔디·그늘·초지
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c)
                for (int v = 0; v < 2; ++v)
                    grass[k][c][v] = r.AddMesh(StandIn::GrassTussock(StandIn::GrassKind(k), grassH[c], 100 + k * 10 + c * 3 + v));
        uint32_t daisy[3], buttercup[3], harebell[3], clover[3], litterMesh[3], rush[2];
        for (uint32_t i = 0; i < 3; ++i)
        {
            daisy[i] = r.AddMesh(StandIn::Daisy(200 + i));
            buttercup[i] = r.AddMesh(StandIn::Buttercup(300 + i));
            harebell[i] = r.AddMesh(StandIn::Harebell(400 + i));
            clover[i] = r.AddMesh(StandIn::Clover(500 + i));
            litterMesh[i] = r.AddMesh(StandIn::LeafLitter(600 + i));
        }
        for (uint32_t i = 0; i < 2; ++i) rush[i] = r.AddMesh(StandIn::Rush(700 + i));
        uint32_t stones[4], rocks[4];
        for (uint32_t i = 0; i < 4; ++i)
        {
            stones[i] = r.AddMesh(StandIn::SteppingStone(800 + i));
            rocks[i] = r.AddMesh(StandIn::Rock(900 + i, 1.0f));
        }
        const uint32_t stalk = r.AddMesh(StandIn::MushroomStalk()), cap = r.AddMesh(StandIn::MushroomCap());

        // ── 바람: 풀·꽃은 뿌리를 고정하고 기울인다 (값 = 휘는 정도). 낙엽·버섯·돌은 움직이지 않는다.
        auto sway = [&](uint32_t mesh, float flex)
        {
            MeshWind wind;
            wind.kind = MeshWind::Shear;
            wind.flex = flex;
            r.SetMeshWind(mesh, wind);
        };
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c)
                for (int v = 0; v < 2; ++v)
                    sway(grass[k][c][v], 1.0f);
        for (uint32_t i = 0; i < 3; ++i)
        {
            sway(daisy[i], 0.8f);
            sway(buttercup[i], 0.8f);
            sway(harebell[i], 0.9f);
            sway(clover[i], 0.5f);   // 키가 작다
        }
        for (uint32_t i = 0; i < 2; ++i) sway(rush[i], 0.9f);

        InstanceGrid& grid = w.grid;
        grid.Create({ -kWorldHalf, -kWorldHalf }, { 2 * kWorldHalf, 2 * kWorldHalf }, 8.0f);
        // 시험용 용암 자리와 그 둘레(2.4m)에는 아무것도 놓지 않는다. 난수는 그대로 쓰고 놓는 것만 건너뛴다 → 다른 곳의 배치가 달라지지 않는다.
        auto placeM = [&](uint32_t mesh, uint32_t mat, FXMMATRIX world)
        {
            if (LavaAt(XMVectorGetX(world.r[3]), XMVectorGetZ(world.r[3])).sdf < 2.4f) return;
            grid.Add(Instance::Make(world, mesh, mat, r.Mesh(mesh)));
        };
        auto place = [&](uint32_t mesh, uint32_t mat, float x, float z, float yaw, float scale, float lift = 0.0f)
        {
            const float y = hf.SampleHeight(x, z) + lift;
            placeM(mesh, mat, XMMatrixScaling(scale, scale, scale) * XMMatrixRotationY(yaw) * XMMatrixTranslation(x, y, z));
        };
        auto addStatic = [&](const MeshData& mesh, uint32_t mat, float lift)
        {
            const uint32_t id = r.AddMesh(mesh);
            placeM(id, mat, XMMatrixTranslation(0, lift, 0));
        };

        // ── 참나무: 줄기 + 가지 묶음들 (묶음마다 메시 둘 — 가지, 잎). 바람에 줄기는 서 있고 가지 묶음이 붙는 점에서 돈다.
        struct OakMesh { uint32_t wood = ~0u, leaves = ~0u; };
        auto addOak = [&](const StandIn::OakParams& p)
        {
            const std::vector<StandIn::OakPart> parts = StandIn::OakParts(p);
            std::vector<OakMesh> out(parts.size());
            auto seedOf = [](int part) { const float s = float(part) * 0.618034f; return s - std::floor(s); };
            // 밑동 쪽 묶음: 굵어서 덜 휘고 느리다 / 딸린 묶음(곁가지·끝 쪽 마디): 가늘어서 더 휘고 빠르다
            auto swayOf = [&](int part)
            {
                const bool child = parts[part].parent >= 0;
                return BranchSway{ parts[part].pivot, parts[part].reach, child ? 1.7f : 1.0f, child ? 0.75f : 0.42f, seedOf(part) };
            };
            for (size_t j = 0; j < parts.size(); ++j)
            {
                MeshWind wind;
                if (j > 0)   // 0번 = 줄기: 움직이지 않는다
                {
                    wind.kind = MeshWind::Branch;
                    wind.branch = swayOf(int(j));
                    if (parts[j].parent >= 0)
                    {
                        wind.hasParent = true;
                        wind.parent = swayOf(parts[j].parent);
                    }
                }
                if (!parts[j].wood.indices.empty()) { out[j].wood = r.AddMesh(parts[j].wood); r.SetMeshWind(out[j].wood, wind); }
                if (!parts[j].leaves.indices.empty()) { out[j].leaves = r.AddMesh(parts[j].leaves); r.SetMeshWind(out[j].leaves, wind); }
            }
            return out;
        };
        auto placeOak = [&](const std::vector<OakMesh>& oakMeshes, float x, float z, float yaw, float scale)
        {
            if (LavaAt(x, z).sdf < 4.5f) return;   // 용암 둘레에는 나무가 없다
            const XMMATRIX world = XMMatrixScaling(scale, scale, scale) * XMMatrixRotationY(yaw) * XMMatrixTranslation(x, hf.SampleHeight(x, z) - 0.05f, z);
            auto put = [&](uint32_t mesh, uint32_t mat)
            {
                if (mesh == ~0u) return;
                Instance in = Instance::Make(world, mesh, mat, r.Mesh(mesh));
                // 바람에 움직일 여유를 두고, 작은 조각도 '큰 것'으로 친다 (큐브 밖에서도 나무 전체가 그림자를 드리우게)
                in.boundsRadius = std::max(in.boundsRadius + 0.25f, InstanceGrid::kLargeRadius);
                grid.Add(in);
            };
            for (const OakMesh& m : oakMeshes)
            {
                put(m.wood, matBark);
                put(m.leaves, matLeaf);
            }
        };
        for (int i = 0; i < 2; ++i)
        {
            const Oak& o = kOaks[i];
            StandIn::OakParams p;
            p.height = o.H; p.crownRadius = o.CR; p.trunkHeight = o.trunk; p.seed = o.seed;
            if (i == 1)   // 집 피하기
            {
                const float by = hf.SampleHeight(o.x, o.z) - 0.05f;
                p.avoidMin = { X0 - 0.5f - o.x, -10.0f, Y0 - 0.5f - o.z };
                p.avoidMax = { X1 + 0.5f - o.x, 4.2f - by, 100.0f };
            }
            placeOak(addOak(p), o.x, o.z, 0.0f, 1.0f);
        }
        {
            std::vector<OakMesh> farOak[4];
            for (int k = 0; k < 4; ++k)
            {
                StandIn::OakParams p;
                p.height = 5.6f; p.crownRadius = 2.6f; p.trunkHeight = 1.45f; p.seed = 11 + k;
                if (k >= 2) { p.crownRadius = 3.0f; p.height = 6.2f; p.leafDensity = 3.0f; }   // 시험 숲: 수관이 닫히게
                farOak[k] = addOak(p);
            }
            for (const XMFLOAT4& t : farTrees)
            {
                const float yaw = rng.Range(0, XM_2PI);
                placeOak(farOak[int(t.w)], t.x, t.y, yaw, t.z);
            }
        }

        // ── 집 (애니풍 목조 오두막, 목업 좌표 그대로 + 집터 높이)
        {
            const float BW = 0.13f, RX = (X0 + X1) / 2, RZ = 3.45f;
            MeshData wall = BoxB({ X0, Y0, 0 }, { X1, Y1, ZT });
            MeshData gable = Shapes::Gable((Y1 - Y0) * 0.5f, (X1 - X0) * 0.5f, RZ - ZT, PackColor({ 1, 1, 1 }));
            gable.Transform(XMMatrixRotationY(XM_PIDIV2) * XMMatrixTranslation(RX, ZT, (Y0 + Y1) * 0.5f));
            wall.Append(gable);
            addStatic(wall, matWall, HPAD);
            addStatic(BoxB({ X0 - .05f, Y0 - .05f, -0.1f }, { X1 + .05f, Y1 + .05f, 0.25f }), matStone2, HPAD);
            MeshData beams;
            for (float x : { X0, (X0 + X1) / 2, X1 }) beams.Append(BoxB({ x - BW / 2, Y0 - .06f, 0.25f }, { x + BW / 2, Y0 + .02f, ZT }));
            for (float z : { 0.25f, 1.2f, ZT - .06f }) beams.Append(BoxB({ X0, Y0 - .06f, z }, { X1, Y0 + .02f, z + BW }));
            for (float y : { Y0, 4.2f, 5.4f }) beams.Append(BoxB({ X1 - .02f, y - BW / 2, 0.25f }, { X1 + .06f, y + BW / 2, ZT }));
            for (float z : { 0.25f, 1.2f, ZT - .06f }) beams.Append(BoxB({ X1 - .02f, Y0, z }, { X1 + .06f, Y1, z + BW }));
            beams.Append(BoxB({ X1 + .03f, 4.5f, 1.62f }, { X1 + .1f, 5.15f, 1.68f }));
            beams.Append(BoxB({ X1 + .03f, 4.8f, 1.3f }, { X1 + .1f, 4.86f, 2.0f }));
            addStatic(beams, matBeam, HPAD);
            MeshData woodParts = BoxB({ 0.05f, Y0 - .1f, 0.25f }, { 0.75f, Y0 + .02f, 1.55f });   // 문
            woodParts.Append(BoxB({ X1 + .02f, 4.45f, 1.28f }, { X1 + .2f, 5.2f, 1.35f }));          // 창턱
            addStatic(woodParts, matWood, HPAD);
            addStatic(BoxB({ X1 + .02f, 4.55f, 1.35f }, { X1 + .07f, 5.1f, 1.95f }), matGlass, HPAD);  // 불 켜진 창
            addStatic(BoxB({ 0.9f, 3.6f, 2.6f }, { 1.3f, 4.0f, 3.9f }), matStone2, HPAD);           // 굴뚝

            const float dx = (X1 - X0) / 2 + 0.35f, dz = RZ - ZT + 0.28f;
            const float slope = std::atan2(dz, dx), sl = std::hypot(dx, dz);
            MeshData roofA, roofB;
            for (int sd = -1; sd <= 1; sd += 2)
            {
                const XMFLOAT3 c{ RX + sd * dx / 2, RZ + 0.05f - dz / 2, (Y0 + Y1) / 2 };   // 여기 좌표 (x, y, z)
                const XMMATRIX rot = XMMatrixRotationZ(-sd * slope);
                MeshData slab = Shapes::Box({ 0, 0, 0 }, { (sl + 0.1f) / 2, 0.06f, (Y1 - Y0 + 0.6f) / 2 }, PackColor({ 1, 1, 1 }));
                slab.Transform(rot * XMMatrixTranslation(c.x, c.y, c.z));
                roofA.Append(slab);
                const XMVECTOR nrm = XMVectorSet(sd * std::sin(slope), std::cos(slope), 0, 0);
                const XMVECTOR along = XMVectorSet(sd * std::cos(slope), -std::sin(slope), 0, 0);
                for (int k = 0; k < 6; ++k)   // 기와 줄 (두 색 번갈아)
                {
                    XMVECTOR p = XMVectorSet(c.x, c.y, c.z, 0) + along * (-sl / 2 + (k + 0.5f) * sl / 6) + nrm * 0.085f;
                    MeshData sh = Shapes::Box({ 0, 0, 0 }, { sl / 6 * 0.92f / 2, 0.025f, (Y1 - Y0 + 0.6f) / 2 }, PackColor({ 1, 1, 1 }));
                    sh.SetFlow({ 0, 0, 0 });   // 지붕 널은 길쭉하지만 지붕은 경사를 따라 칠한다 → 방향을 비워 "면 위에서 위쪽"으로
                    sh.Transform(rot * XMMatrixTranslationFromVector(p));
                    (k % 2 ? roofB : roofA).Append(sh);
                }
            }
            addStatic(roofA, matRoof, HPAD);
            addStatic(roofB, matRoof2, HPAD);
        }

        // ── 소품: 디딤돌 길·다리·울타리·표지판·버섯·개울가 돌
        for (int i = 0; i < 16; ++i)
        {
            const XMFLOAT2 p = PathPoint(i);
            if (StreamDist(p.x, p.y) < 1.3f) continue;
            const float x = p.x, z = p.y + rng.Range(-0.1f, 0.1f);
            float top = -1e9f;
            for (int k = 0; k < 12; ++k) top = std::max(top, hf.SampleHeight(x + 0.3f * std::cos(k * 0.5236f), z + 0.3f * std::sin(k * 0.5236f)));
            placeM(stones[i % 4], matPath, XMMatrixRotationY(rng.Range(0, XM_2PI)) * XMMatrixTranslation(x, top - 0.07f + 0.02f, z));
        }
        {
            const XMFLOAT2 wd{ std::cos(kBridgeAngle), std::sin(kBridgeAngle) };
            const float baseY = BaseHeight(kBridgeCenter.x, kBridgeCenter.y) - 0.13f;
            MeshData planks, beams;
            for (int k = 0; k < 10; ++k)
            {
                const float t = -1.0f + k * 0.222f;
                planks.Append(StandIn::OrientedBox({ kBridgeCenter.x + wd.x * t, baseY, kBridgeCenter.y + wd.y * t }, { 0.19f, 0.07f, 0.85f }, kBridgeAngle));
            }
            for (int sd = -1; sd <= 1; sd += 2)
                beams.Append(StandIn::OrientedBox({ kBridgeCenter.x - wd.y * 0.4f * sd, baseY - 0.06f, kBridgeCenter.y + wd.x * 0.4f * sd },
                                                  { 2.3f, 0.1f, 0.1f }, kBridgeAngle));
            addStatic(planks, matWood, 0);
            addStatic(beams, matBeam, 0);
        }
        {
            MeshData fence;
            float mean = 0;
            for (int k = 0; k < 12; ++k) mean += hf.SampleHeight(-5.2f + 3.0f * k / 11, -1.6f) / 12;
            for (int i = 0; i < 6; ++i)
            {
                const float x = -5.0f + i * 0.55f, g = hf.SampleHeight(x, -1.6f) - 0.02f;
                fence.Append(BoxB({ x - .06f, -1.66f, g - 0.1f }, { x + .06f, -1.54f, g + 0.95f }));
            }
            fence.Append(BoxB({ -5.2f, -1.63f, mean + 0.6f }, { -2.2f, -1.57f, mean + 0.7f }));
            fence.Append(BoxB({ -5.2f, -1.63f, mean + 0.28f }, { -2.2f, -1.57f, mean + 0.38f }));
            addStatic(fence, matWood, 0);

            const float g = hf.SampleHeight(-2.7f, 1.8f) - 0.02f;
            MeshData sign = BoxB({ -2.75f, 1.75f, g - 0.1f }, { -2.65f, 1.85f, g + 1.25f });
            sign.Append(StandIn::OrientedBox({ -2.45f, g + 1.08f, 1.8f }, { 0.6f, 0.16f, 0.05f }, XMConvertToRadians(-10)));
            sign.Append(StandIn::OrientedBox({ -2.95f, g + 0.86f, 1.8f }, { 0.55f, 0.15f, 0.05f }, XMConvertToRadians(15)));
            addStatic(sign, matWood, 0);
        }
        for (const XMFLOAT2& p : { XMFLOAT2{ -1.75f, 1.55f }, XMFLOAT2{ -1.55f, 1.85f }, XMFLOAT2{ -1.9f, 1.85f }, XMFLOAT2{ 2.7f, 1.0f } })
        {
            const float s = rng.Range(0.8f, 1.1f);
            place(stalk, matStalk, p.x, p.y, 0, s, -0.01f);
            place(cap, matCap, p.x, p.y, rng.Range(0, XM_2PI), s, -0.01f);
        }
        for (int i = 0; i < 16; ++i)
        {
            const float t = rng.Range(-5, 5), sd = rng.Unit() < 0.5f ? -1.0f : 1.0f;
            const float x = 1.75f + t / kSqrt2 + sd * 0.8f / kSqrt2, z = -1.75f + t / kSqrt2 - sd * 0.8f / kSqrt2;
            place(rocks[i % 4], matStone, x, z, rng.Range(0, XM_2PI), rng.Range(0.12f, 0.22f), 0.0f);
        }
        // 땅속 돌: 큐브 옆면에 잘려 단면에 보인다 (목업의 흙층 속 돌)
        for (int i = 0; i < 2500; ++i)
        {
            const float x = rng.Range(-40, 40), z = rng.Range(-40, 40), depth = rng.Range(0.35f, 2.2f);
            const float rad = rng.Range(0.14f, 0.32f);
            placeM(rocks[i % 4], depth > 1.6f ? matStone2 : matStone,
                   XMMatrixScaling(rad, rad, rad) * XMMatrixRotationY(rng.Range(0, XM_2PI)) * XMMatrixTranslation(x, hf.SampleHeight(x, z) - depth, z));
        }

        // ── 용암 둘레의 바위 (시험용 용암 자리). 다른 배치의 난수 순서를 건드리지 않게 난수를 따로 쓴다.
        {
            const uint32_t matBasalt = r.AddMaterial(Stroke(Outline(Noise3(Toon(0x554B47, kTintStone, MATERIAL_SOLID), 0x3F3735, 4.0f, { 1, 1, 1 }, 0x6A5750), 0x241B19), 6.0f));
            Rng lr(4242);
            for (int i = 0, placed = 0; i < 4000 && placed < 46; ++i)
            {
                const float x = lr.Range(24.0f, 38.0f), z = lr.Range(-26.0f, -14.0f);
                const LavaSpot lv = LavaAt(x, z);
                if (lv.sdf < -0.3f || lv.sdf > 0.9f) continue;
                const float rad = lr.Range(0.16f, 0.46f) * (lv.sdf < 0.0f ? 0.7f : 1.0f);
                const float y = std::max(hf.SampleHeight(x, z), LavaLevel(lv.along)) - rad * 0.35f;
                const uint32_t mesh = rocks[placed % 4];
                grid.Add(Instance::Make(XMMatrixScaling(rad, rad, rad) * XMMatrixRotationY(lr.Range(0, XM_2PI)) * XMMatrixTranslation(x, y, z), mesh, matBasalt, r.Mesh(mesh)));
                ++placed;
            }
        }

        // ── 풀·꽃·낙엽 (생태 구역: 길=짧은 잔디·토끼풀·데이지 / 초지=긴 풀·해어벨(건조)·미나리아재비(습윤) / 참나무 그늘=성긴 풀·낙엽 / 개울가=골풀)
        size_t plants = 0;
        auto plantGrass = [&](float x, float z, const Zones& zn)
        {
            int kind, cls;
            float h;
            if (zn.lawn > 0.5f) { cls = 0; h = rng.Range(0.05f, 0.1f) * (1 + 0.4f * (1 - zn.lawn)); kind = rng.Unit() < 0.55f ? 0 : 1; }
            else if (zn.shade > 0.35f) { cls = 1; h = rng.Range(0.08f, 0.16f); kind = rng.Unit() < 0.6f ? 2 : 1; }
            else
            {
                cls = 2;
                h = rng.Range(0.16f, 0.30f) * (1 + 0.35f * zn.moist) * (0.9f + 0.2f * zn.nz);
                const float p0 = 0.35f + 0.3f * zn.moist, p1 = 0.4f, p2 = 0.25f - 0.25f * zn.moist, u = rng.Unit() * (p0 + p1 + p2);
                kind = u < p0 ? 0 : u < p0 + p1 ? 1 : 2;
            }
            place(grass[kind][cls][rng.Next() % 2], matGrass, x, z, rng.Range(0, XM_2PI), h / grassH[cls], -0.008f);
            ++plants;
        };
        int row = 0;
        for (float z = -kWorldHalf + 0.5f; z < kWorldHalf - 0.5f; z += 0.1f, ++row)
            for (float x = -kWorldHalf + 0.5f; x < kWorldHalf - 0.5f; )
            {
                // 큐브가 자주 다니는 가운데는 목업만큼 촘촘히(약 90포기/m²), 바깥으로 갈수록 성기게
                const float ax = std::max(std::fabs(x), std::fabs(z));
                const float step = ax < 24 ? 0.09f : ax < 36 ? 0.17f : 0.4f;
                const float px = x + rng.Range(-0.05f, 0.05f), pz = z + rng.Range(-0.045f, 0.045f);
                x += step;
                if (ax >= 36 && row % 4 != 0) continue;
                const XMFLOAT3 nrm = hf.SampleNormal(px, pz);
                if (nrm.y < 0.72f) continue;                     // 가파른 흙 비탈
                const Zones zn = ZonesAt(px, pz);
                if (zn.bare)
                {
                    if (zn.dp > 0.16f && zn.sd > 0.9f && !Blocked(px, pz, 0.33f) && !InHouse(px, pz, 0.12f) && rng.Unit() < 0.25f)
                    {
                        place(grass[1][0][rng.Next() % 2], matGrass, px, pz, rng.Range(0, XM_2PI), rng.Range(0.4f, 0.8f), -0.005f);
                        ++plants;
                    }
                    continue;
                }
                if (Blocked(px, pz, 0.34f)) continue;
                if (rng.Unit() > 0.95f - 0.55f * zn.shade) continue;
                plantGrass(px, pz, zn);

                // 꽃
                const float u = rng.Unit();
                if (zn.lawn > 0.45f && zn.shade < 0.5f && u < 0.05f)
                    place(daisy[rng.Next() % 3], matHerb, px + 0.05f, pz - 0.04f, rng.Range(0, XM_2PI), 1.15f, -0.004f);
                else if (zn.lawn > 0.3f && u > 0.96f)
                    place(clover[rng.Next() % 3], matHerb, px - 0.05f, pz + 0.05f, rng.Range(0, XM_2PI), 1.1f, -0.004f);
                else if (zn.moist < 0.15f && zn.shade < 0.25f && zn.lawn < 0.4f && u > 0.985f)
                    place(harebell[rng.Next() % 3], matHerb, px + 0.04f, pz + 0.04f, rng.Range(0, XM_2PI), 1.1f, -0.004f);
                else if (zn.moist > 0.0f && zn.lawn < 0.5f && zn.shade < 0.4f && zn.sd > 1.4f && zn.sd < 2.6f && u < 0.06f)
                    place(buttercup[rng.Next() % 3], matHerb, px - 0.04f, pz - 0.04f, rng.Range(0, XM_2PI), 1.0f, -0.004f);
            }
        // 골풀: 개울가 습지
        for (int i = 0; i < 400; ++i)
        {
            const float x = rng.Range(-40, 40), z = rng.Range(-40, 40);
            const float sd = StreamDist(x, z);
            if (sd < 0.95f || sd > 1.35f || PathDist(x, z) < 0.6f || Blocked(x, z, 0.4f)) continue;
            place(rush[rng.Next() % 2], matGrass, x, z, rng.Range(0, XM_2PI), rng.Range(0.8f, 1.1f), -0.02f);
        }
        // 낙엽: 참나무 아래
        for (const TreeSpot& t : g_trees)
        {
            const int count = int(14 * t.cr);
            for (int k = 0; k < count; ++k)
            {
                const float rr = t.cr * std::sqrt(rng.Unit()) * 0.9f, a = rng.Range(0, XM_2PI);
                const float x = t.x + std::cos(a) * rr, z = t.z + std::sin(a) * rr;
                if (StreamDist(x, z) < 0.9f || PathDist(x, z) < 0.2f || InHouse(x, z, 0.1f)) continue;
                place(litterMesh[rng.Next() % 3], matLitter, x, z, rng.Range(0, XM_2PI), rng.Range(0.6f, 1.0f), 0.0f);
            }
        }

        // 마녀 시작: 목업 위치·방향 (45° → 남동쪽을 봄)
        w.witchStart = { 0.35f, -0.55f };
        w.witchYaw = std::atan2(0.7071f, -0.7071f);
        LogLine(L"[world] 인스턴스 %zu개 (풀·꽃 %zu)", grid.Count(), plants);
    }
}
