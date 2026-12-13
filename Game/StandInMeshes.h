// StandInMeshes.h — 엔진 시험용 대역 메시 (코드로 생성).
// 기준: 기획/목업/모델링목업/모델링규칙_v3.md, 셰이딩목업 s1_src (색·구성).
//  - 식물: 사실적 형태 (잎·풀잎은 한 장씩 메시, 빌보드·알파 컷아웃 없음). 실제 식물은 사용자 디자인 → Blender → glTF.
//  - 식물 외(집·소품·인물): 애니풍 형태 + 셀 셰이딩 + 외곽선 (사용자 지시 2026-12-12).
// 좌표: 왼손, y 위, 앞(인물) +z. 목업(Blender, z 위)의 (x, y, z)는 여기서 (x, z, y).
#pragma once

#include "../Engine/Render/Mesh.h"

namespace witch::StandIn
{
    enum class GrassKind { Rye, Poa, Fescue };     // 호밀풀 · 포아풀 · 김의털

    // 잎 아틀라스 (Assets/Textures/standin_leaves.png, 4×4 타일. tools/make_standin_textures.py가 만든다).
    // 모델링 규칙 3.1: 잎맥·가장자리 색은 아틀라스 타일에 그리고, 잎의 UV는 그 타일을 가리킨다.
    // 아래 식물 메시들은 UV가 이미 제 타일에 맞춰져 나온다 (줄기·꽃대는 Plain 타일).
    enum class LeafTile { Plain = 0, Grass = 1, Herb = 2, Oak = 3, Litter = 4 };
    constexpr int kLeafAtlasGrid = 4;
    DirectX::XMFLOAT4 LeafTileRect(LeafTile tile);   // (u0, v0, u1, v1) — 타일 가장자리에서 조금 들어온 범위
    MeshData GrassTussock(GrassKind kind, float height, uint32_t seed);
    MeshData Rush(uint32_t seed);                  // 골풀 (개울가)
    MeshData Daisy(uint32_t seed);
    MeshData Buttercup(uint32_t seed);
    MeshData Harebell(uint32_t seed);
    MeshData Clover(uint32_t seed);
    MeshData LeafLitter(uint32_t seed);            // 참나무 아래 낙엽 한 무더기 (지름 약 1m)

    struct OakParams
    {
        float height = 6.6f, crownRadius = 3.0f, trunkHeight = 1.6f;
        uint32_t seed = 3;
        float leafDensity = 1.0f;   // 잔가지 다발 수 배율 (숲 나무는 수관이 닫히게 크게)
        // 이 상자(나무 기준 좌표) 안에는 잔가지·잎을 두지 않는다 (집 피하기). min.x > max.x 이면 없음.
        DirectX::XMFLOAT3 avoidMin{ 1, 1, 1 }, avoidMax{ 0, 0, 0 };
    };
    // 참나무를 줄기와 가지 묶음으로 나눈 것. 바람에 줄기는 서 있고, 가지 묶음이 붙는 점에서 조금씩 돈다 (Engine/Render/Wind.h).
    // 굵은 가지 하나가 묶음 셋까지 된다: 밑동 쪽 마디 / 그 끝에서 갈라진 곁가지 / 끝 쪽 두 마디. 뒤의 둘은 밑동 쪽 묶음에 붙어 따라 움직인다.
    struct OakPart
    {
        MeshData wood;                         // 줄기·가지 (닫힌 고체). 0번 조각 = 줄기와 뿌리
        MeshData leaves;                       // 그 가지에 달린 잔가지와 잎 (잎 한 장씩, 정점색 = 빛 받는 정도, 법선 = 잎덩이 방향 85%). 줄기에는 없다
        DirectX::XMFLOAT3 pivot{ 0, 0, 0 };    // 붙는 점 (나무 좌표)
        DirectX::XMFLOAT3 reach{ 0, 0, 0 };    // 붙는 점에서 묶음 가운데까지
        int parent = -1;                       // 붙어 있는 밑동 쪽 묶음의 번호. -1 = 줄기에 바로 붙는다 (0번 조각도 -1)
    };
    std::vector<OakPart> OakParts(const OakParams& p);

    // 소품 (애니풍)
    MeshData SteppingStone(uint32_t seed);
    MeshData Rock(uint32_t seed, float radius);
    MeshData MushroomStalk();
    MeshData MushroomCap();
    MeshData OrientedBox(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& size, float yawRad);
}
