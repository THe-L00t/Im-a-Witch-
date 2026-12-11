// WitchModel.h — 꼬마마녀 대역: 애니풍 형태(셰이딩목업 _old_witch.py 비율) + 뼈대 + 시험 동작.
// 실제 캐릭터는 사용자가 애니풍으로 디자인한다. 그 모델·동작이 오면 같은 뼈대·클립 구조로 바꿔 끼운다.
#pragma once

#include "../Engine/Anim/Animation.h"
#include "../Engine/Render/Mesh.h"

namespace witch
{
    struct WitchPart
    {
        std::string material;   // 재질 이름 (WitchGame에서 재질 번호로 바꿈)
        MeshData    mesh;       // 스킨 포함
    };

    struct WitchAsset
    {
        Skeleton               skeleton;
        std::vector<WitchPart> parts;
        AnimationClip          idle, walk, gather, talk;
    };

    WitchAsset BuildWitch();
}
