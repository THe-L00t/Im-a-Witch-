#include "WitchModel.h"

#include <algorithm>
#include <map>
#include <string>
#include <cmath>

using namespace DirectX;

namespace witch
{
    namespace
    {
        uint32_t White() { return PackColor({ 1, 1, 1 }); }

        MeshData Rigid(MeshData m, int joint)
        {
            m.SetRigid(uint32_t(joint));
            return m;
        }

        MeshData Ellipsoid(XMFLOAT3 c, XMFLOAT3 r, int joint, int seg = 16, int rings = 10)
        {
            return Rigid(Shapes::Sphere(c, r, seg, rings, White()), joint);
        }

        MeshData Cone(float r0, float r1, float y0, float h, XMFLOAT3 off, int joint, int seg = 20)
        {
            MeshData m = Shapes::Frustum(r0, r1, h, seg, White());
            m.Transform(XMMatrixTranslation(off.x, y0, off.z));
            return Rigid(std::move(m), joint);
        }
    }

    WitchAsset BuildWitch()
    {
        WitchAsset w;
        Skeleton& sk = w.skeleton;

        // ── 뼈대 (앞 +z, 인물 왼쪽 = -x). 위치는 월드(발 기준) 값으로 적고 부모와의 차를 넣는다.
        std::vector<XMFLOAT3> at;
        auto add = [&](const char* name, int parent, XMFLOAT3 p)
        {
            XMFLOAT3 local = p;
            if (parent >= 0) local = { p.x - at[parent].x, p.y - at[parent].y, p.z - at[parent].z };
            at.push_back(p);
            return sk.Add(name, parent, local);
        };
        const int root   = add("root", -1, { 0, 0, 0 });
        const int pelvis = add("pelvis", root, { 0, 0.50f, 0 });
        const int spine  = add("spine", pelvis, { 0, 0.72f, 0 });
        const int chest  = add("chest", spine, { 0, 0.92f, 0 });
        const int neck   = add("neck", chest, { 0, 1.08f, 0 });
        const int head   = add("head", neck, { 0, 1.15f, 0 });
        int shoulder[2], elbow[2], hand[2], hip[2], knee[2], foot[2];
        for (int s = 0; s < 2; ++s)
        {
            const float x = s == 0 ? -1.0f : 1.0f;   // 0 = 왼쪽(-x), 1 = 오른쪽(+x)
            const char* L = s == 0 ? "L" : "R";
            shoulder[s] = add((std::string("shoulder") + L).c_str(), chest, { 0.17f * x, 1.0f, 0 });
            elbow[s]    = add((std::string("elbow") + L).c_str(), shoulder[s], { 0.19f * x, 0.86f, 0.02f });
            hand[s]     = add((std::string("hand") + L).c_str(), elbow[s], { 0.20f * x, 0.72f, 0.03f });
        }
        for (int s = 0; s < 2; ++s)
        {
            const float x = s == 0 ? -1.0f : 1.0f;
            const char* L = s == 0 ? "L" : "R";
            hip[s]  = add((std::string("hip") + L).c_str(), pelvis, { 0.07f * x, 0.46f, 0 });
            knee[s] = add((std::string("knee") + L).c_str(), hip[s], { 0.07f * x, 0.25f, 0 });
            foot[s] = add((std::string("foot") + L).c_str(), knee[s], { 0.07f * x, 0.04f, 0 });
        }
        (void)spine;
        sk.Finalize();

        // ── 부위 (재질별로 모음)
        std::map<std::string, MeshData> parts;
        auto put = [&](const char* mat, MeshData m) { parts[mat].Append(m); };

        for (int s = 0; s < 2; ++s)
        {
            const float x = s == 0 ? -1.0f : 1.0f;
            // 다리·장화
            put("boots", Rigid(Shapes::Limb({ 0.07f * x, 0.47f, 0 }, { 0.07f * x, 0.25f, 0 }, 0.05f, 0.046f, 12, White()), hip[s]));
            put("boots", Rigid(Shapes::Limb({ 0.07f * x, 0.25f, 0 }, { 0.07f * x, 0.02f, 0 }, 0.046f, 0.045f, 12, White()), knee[s]));
            put("boots", Rigid(Shapes::Box({ 0.07f * x, 0.035f, 0.03f }, { 0.048f, 0.035f, 0.08f }, White()), foot[s]));
            // 팔 (망토 소매) + 손
            put("cloak", Rigid(Shapes::Limb({ 0.17f * x, 1.0f, 0 }, { 0.19f * x, 0.86f, 0.02f }, 0.05f, 0.045f, 12, White()), shoulder[s]));
            put("cloak", Rigid(Shapes::Limb({ 0.19f * x, 0.86f, 0.02f }, { 0.20f * x, 0.74f, 0.03f }, 0.045f, 0.042f, 12, White()), elbow[s]));
            put("skin", Ellipsoid({ 0.20f * x, 0.71f, 0.03f }, { 0.04f, 0.045f, 0.04f }, hand[s], 10, 6));
        }

        put("blouse", Cone(0.30f, 0.14f, 0.325f, 0.45f, { 0, 0, 0 }, pelvis, 24));        // 치마
        put("blouse", Cone(0.15f, 0.12f, 0.80f, 0.30f, { 0, 0, 0.02f }, chest, 16));      // 몸통
        {
            // 망토: 허리 아래는 골반, 가슴 위는 가슴 뼈를 따른다 (사이는 섞음)
            MeshData cloak = Shapes::Frustum(0.36f, 0.17f, 0.62f, 28, White());
            cloak.Transform(XMMatrixTranslation(0, 0.41f, -0.03f));
            cloak.skin.resize(cloak.vertices.size());
            for (size_t i = 0; i < cloak.vertices.size(); ++i)
            {
                const float t = std::clamp((cloak.vertices[i].position.y - 0.62f) / 0.24f, 0.0f, 1.0f);
                const uint32_t j[4] = { uint32_t(pelvis), uint32_t(chest), 0, 0 };
                const float wt[4] = { 1 - t, t, 0, 0 };
                cloak.skin[i] = PackSkin(j, wt);
            }
            put("cloak", std::move(cloak));
        }
        put("cloakin", Ellipsoid({ 0, 1.12f, -0.08f }, { 0.22f, 0.14f, 0.16f }, chest));    // 두건
        put("skin", Ellipsoid({ 0, 1.22f, 0 }, { 0.17f, 0.17f, 0.17f }, head, 20, 14));     // 머리
        put("hair", Ellipsoid({ 0, 1.25f, -0.03f }, { 0.185f, 0.176f, 0.185f }, head, 20, 14));
        put("hair", Ellipsoid({ 0, 1.30f, 0.075f }, { 0.165f, 0.07f, 0.11f }, head, 16, 8));   // 앞머리
        for (int s = 0; s < 2; ++s)
        {
            const float x = s == 0 ? -1.0f : 1.0f;
            put("hair", Rigid(Shapes::Limb({ 0.13f * x, 1.22f, 0.02f }, { 0.15f * x, 1.0f, 0.03f }, 0.05f, 0.02f, 10, White()), head));
            // 애니풍 얼굴: 큰 눈 + 눈 하이라이트 + 볼 홍조
            put("eye", Ellipsoid({ 0.062f * x, 1.215f, 0.152f }, { 0.027f, 0.04f, 0.016f }, head, 10, 8));
            put("eyelight", Ellipsoid({ 0.054f * x, 1.232f, 0.166f }, { 0.009f, 0.011f, 0.004f }, head, 6, 4));
            put("blush", Ellipsoid({ 0.10f * x, 1.175f, 0.128f }, { 0.03f, 0.014f, 0.012f }, head, 8, 5));
        }
        // 모자: 챙 + 두 마디 원뿔(끝이 뒤로 꺾임) + 띠 + 라벤더
        put("hat", Cone(0.46f, 0.44f, 1.3475f, 0.025f, { 0, 0, 0 }, head, 32));
        put("hat", Rigid(Shapes::Limb({ 0, 1.36f, -0.02f }, { 0, 1.72f, -0.07f }, 0.2f, 0.11f, 20, White()), head));
        put("hat", Rigid(Shapes::Limb({ 0, 1.72f, -0.07f }, { 0, 1.88f, -0.30f }, 0.11f, 0.015f, 16, White()), head));
        put("band", Cone(0.205f, 0.2f, 1.375f, 0.07f, { 0, 0, 0 }, head, 20));
        {
            const XMFLOAT3 fl[5] = { { -0.17f, 1.43f, 0.08f }, { -0.19f, 1.44f, 0.05f }, { -0.15f, 1.42f, 0.11f },
                                     { -0.2f, 1.42f, 0.1f }, { -0.16f, 1.45f, 0.04f } };
            for (const auto& p : fl) put("lav", Ellipsoid(p, { 0.03f, 0.03f, 0.03f }, head, 8, 5));
        }
        put("bag", Rigid(Shapes::Box({ -0.28f, 0.6f, -0.025f }, { 0.08f, 0.1f, 0.075f }, White()), pelvis));

        for (auto& [mat, mesh] : parts)
            w.parts.push_back({ mat, std::move(mesh) });

        // ── 시험 동작 (키 = 기본 자세에서 더 돌리는 각, 도)
        //   X+ : 앞으로 숙임 / 다리·팔은 뒤로 감 · Z+ : +x 쪽으로 기울임
        auto K = [](AnimationClip& c, int j, float t, XMFLOAT3 e, XMFLOAT3 o = { 0, 0, 0 }) { c.Key(j, t, e, o); };

        // 대기: 숨쉬기
        AnimationClip& idle = w.idle;
        idle.name = "idle"; idle.duration = 3.0f; idle.loop = true;
        K(idle, chest, 0, { 0, 0, 0 });          K(idle, chest, 1.5f, { 2.5f, 0, 0 });
        K(idle, head, 0, { 0, 0, 0 });           K(idle, head, 1.5f, { -1.5f, 0, 2.0f });
        K(idle, shoulder[0], 0, { 0, 0, -4 });   K(idle, shoulder[0], 1.5f, { 0, 0, -6 });
        K(idle, shoulder[1], 0, { 0, 0, 4 });    K(idle, shoulder[1], 1.5f, { 0, 0, 6 });
        K(idle, pelvis, 0, { 0, 0, 0 });         K(idle, pelvis, 1.5f, { 0, 0, 0 }, { 0, -0.006f, 0 });

        // 걷기: 1초에 두 걸음 (보폭 약 0.55m → 1.1m/s에서 속도 1)
        AnimationClip& walk = w.walk;
        walk.name = "walk"; walk.duration = 1.0f; walk.loop = true;
        const float T[4] = { 0, 0.25f, 0.5f, 0.75f };
        const float hipA[4] = { -26, 0, 22, 0 }, kneeA[4] = { 4, 12, 18, 55 }, footA[4] = { -10, 0, 20, 0 };
        const float bob[4] = { -0.02f, 0.01f, -0.02f, 0.01f };
        for (int k = 0; k < 4; ++k)
        {
            const int o = (k + 2) % 4;   // 오른쪽은 반 주기 늦게
            K(walk, hip[0], T[k], { hipA[k], 0, 0 });   K(walk, hip[1], T[k], { hipA[o], 0, 0 });
            K(walk, knee[0], T[k], { kneeA[k], 0, 0 }); K(walk, knee[1], T[k], { kneeA[o], 0, 0 });
            K(walk, foot[0], T[k], { footA[k], 0, 0 }); K(walk, foot[1], T[k], { footA[o], 0, 0 });
            const float swing = k == 0 ? 20.0f : k == 2 ? -20.0f : 0.0f;
            K(walk, shoulder[0], T[k], { swing, 0, -6 }); K(walk, shoulder[1], T[k], { -swing, 0, 6 });
            K(walk, elbow[0], T[k], { -20, 0, 0 });      K(walk, elbow[1], T[k], { -20, 0, 0 });
            const float twist = k == 0 ? 6.0f : k == 2 ? -6.0f : 0.0f;
            K(walk, pelvis, T[k], { 0, twist, 0 }, { 0, bob[k], 0 });
            K(walk, chest, T[k], { 5, -twist * 1.2f, 0 });
            K(walk, head, T[k], { -3, twist * 0.5f, 0 });
        }

        // 채집: 쪼그려 앉아 오른손으로 집고 → 일어나 들여다봄
        AnimationClip& g = w.gather;
        g.name = "gather"; g.duration = 2.6f; g.loop = false;
        const XMFLOAT3 down{ 0, -0.22f, 0.05f };
        K(g, pelvis, 0, { 0, 0, 0 }); K(g, pelvis, 0.5f, { 0, 0, 0 }, down); K(g, pelvis, 1.4f, { 0, 0, 0 }, down);
        K(g, pelvis, 2.0f, { 0, 0, 0 }); K(g, pelvis, 2.6f, { 0, 0, 0 });
        for (int s = 0; s < 2; ++s)
        {
            K(g, hip[s], 0, { 0, 0, 0 });  K(g, hip[s], 0.5f, { -75, 0, s ? 8.0f : -8.0f });  K(g, hip[s], 1.4f, { -75, 0, s ? 8.0f : -8.0f });  K(g, hip[s], 2.0f, { 0, 0, 0 });  K(g, hip[s], 2.6f, { 0, 0, 0 });
            K(g, knee[s], 0, { 0, 0, 0 }); K(g, knee[s], 0.5f, { 110, 0, 0 }); K(g, knee[s], 1.4f, { 110, 0, 0 }); K(g, knee[s], 2.0f, { 0, 0, 0 }); K(g, knee[s], 2.6f, { 0, 0, 0 });
            K(g, foot[s], 0, { 0, 0, 0 }); K(g, foot[s], 0.5f, { -35, 0, 0 }); K(g, foot[s], 1.4f, { -35, 0, 0 }); K(g, foot[s], 2.0f, { 0, 0, 0 }); K(g, foot[s], 2.6f, { 0, 0, 0 });
        }
        K(g, spine, 0, { 0, 0, 0 }); K(g, spine, 0.5f, { 15, 0, 0 }); K(g, spine, 1.4f, { 15, 0, 0 }); K(g, spine, 2.0f, { 0, 0, 0 }); K(g, spine, 2.6f, { 0, 0, 0 });
        K(g, chest, 0, { 0, 0, 0 }); K(g, chest, 0.5f, { 25, 0, 0 }); K(g, chest, 0.9f, { 30, -8, 0 }); K(g, chest, 1.4f, { 20, 0, 0 });
        K(g, chest, 2.0f, { 5, 0, 0 }); K(g, chest, 2.6f, { 0, 0, 0 });
        K(g, head, 0, { 0, 0, 0 }); K(g, head, 0.5f, { 15, 0, 0 }); K(g, head, 1.4f, { 10, 0, 0 }); K(g, head, 2.0f, { 18, -10, 6 }); K(g, head, 2.6f, { 0, 0, 0 });
        K(g, shoulder[1], 0, { 0, 0, 0 }); K(g, shoulder[1], 0.5f, { -50, 0, 10 }); K(g, shoulder[1], 0.9f, { -70, 0, 8 }); K(g, shoulder[1], 1.2f, { -60, 0, 8 });
        K(g, shoulder[1], 1.6f, { -45, 0, 5 }); K(g, shoulder[1], 2.0f, { -40, 0, 0 }); K(g, shoulder[1], 2.6f, { 0, 0, 0 });
        K(g, elbow[1], 0, { 0, 0, 0 }); K(g, elbow[1], 0.5f, { -15, 0, 0 }); K(g, elbow[1], 0.9f, { -5, 0, 0 }); K(g, elbow[1], 1.2f, { -60, 0, 0 });
        K(g, elbow[1], 1.6f, { -100, 0, 0 }); K(g, elbow[1], 2.0f, { -110, 0, 0 }); K(g, elbow[1], 2.6f, { 0, 0, 0 });
        K(g, hand[1], 0, { 0, 0, 0 }); K(g, hand[1], 0.9f, { 20, 0, 0 }); K(g, hand[1], 1.6f, { -10, 0, 0 }); K(g, hand[1], 2.6f, { 0, 0, 0 });
        K(g, shoulder[0], 0, { 0, 0, 0 }); K(g, shoulder[0], 0.5f, { -20, 0, -10 }); K(g, shoulder[0], 1.4f, { -20, 0, -10 }); K(g, shoulder[0], 2.0f, { -30, 0, 0 }); K(g, shoulder[0], 2.6f, { 0, 0, 0 });
        K(g, elbow[0], 0, { 0, 0, 0 }); K(g, elbow[0], 0.5f, { -30, 0, 0 }); K(g, elbow[0], 2.0f, { -70, 0, 0 }); K(g, elbow[0], 2.6f, { 0, 0, 0 });

        // 대화: 오른손 손짓 + 끄덕임, 왼손은 가슴께
        AnimationClip& t = w.talk;
        t.name = "talk"; t.duration = 3.2f; t.loop = true;
        const float tt[4] = { 0, 0.8f, 1.6f, 2.4f };
        const XMFLOAT3 sR[4] = { { -25, 0, 12 }, { -45, 10, 20 }, { -30, -5, 10 }, { -50, 5, 18 } };
        const float eR[4] = { -60, -85, -55, -90 };
        const XMFLOAT3 hd[4] = { { 0, 5, 0 }, { 6, 2, -2 }, { 1, -5, 0 }, { 5, -2, 3 } };
        for (int k = 0; k < 4; ++k)
        {
            K(t, shoulder[1], tt[k], sR[k]);
            K(t, elbow[1], tt[k], { eR[k], 0, 0 });
            K(t, hand[1], tt[k], { 0, k % 2 ? 20.0f : -20.0f, 0 });
            K(t, shoulder[0], tt[k], { -15, 0, -8 });
            K(t, elbow[0], tt[k], { -75, 0, 0 });
            K(t, head, tt[k], hd[k]);
            K(t, chest, tt[k], { 2, k < 2 ? 4.0f : -4.0f, 0 });
        }
        return w;
    }
}
