// WorldGen.h — 시험 세계 생성: 이어진 하이트맵 지형 + 생태 구역에 맞춘 대역 식생·집·소품 배치.
// 시작 지점(원점 주변 8m)은 셰이딩목업 s1 장면(scene_s1.py)과 같은 구성 — 목업과 나란히 놓고 비교하기 위함.
// 그 바깥은 같은 규칙으로 이어지는 시험 들판. 실제 맵·시작 지형(기획안 5.1)은 맵 구성 단계에서 데이터로 바뀐다.
#pragma once

#include "../Engine/Render/Heightfield.h"
#include "../Engine/Render/InstanceGrid.h"
#include "../Engine/Render/Renderer.h"

namespace witch
{
    struct World
    {
        Heightfield            heightfield;
        InstanceGrid           grid;
        std::vector<float>     waterLevel;    // 높이맵과 같은 크기
        std::vector<uint32_t>  groundColor;   // RGBA8 선형
        std::vector<uint32_t>  liquid;        // 액체 지도 RGBA8: r·g = 흐름 속도 x·z, b = 종류 (0 물, 255 용암) — Renderer::SetTerrain
        DirectX::XMFLOAT2      witchStart{ 0.35f, -0.55f };   // 목업의 마녀 위치
        float                  witchYaw = 0;
    };

    namespace WorldGen
    {
        // 지형·물·지면 색을 만들고 메시·재질을 등록해 인스턴스를 배치한다. 지형은 renderer에 넘긴다.
        void Build(Renderer& renderer, World& world, float cubeHalfSize);
    }
}
