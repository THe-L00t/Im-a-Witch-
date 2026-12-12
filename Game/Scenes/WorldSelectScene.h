// WorldSelectScene.h — 월드에서 시작할 곳을 고르는 씬 (기획안 5.1의 4단계 "시작 지형 정하기").
// 화면에 내놓는 이름은 "우리 마을은 어디에...?"다 (사용자 지시 2026-12-12). 마을 이름은 고정이고 고르는 것은 마을이 놓일 곳이다.
//
// 기획안: 준비된 시작 지형 중에서만 고른다. 어느 것을 골라도 외딴 작은 마을 헤더브룩에서 시작하고,
// 마을 이름·NPC·마을 특징은 그대로이며 지형·기후·식생만 달라진다.
//
// 지금은 클래스 구성만 있다: 월드 지도도, 고르는 동작도 없다.
// 앞으로 채울 것: 월드 지도, 후보 목록(지형·기후·식생 소개), 고른 곳의 미리 보기.
//
// 값의 흐름: 확정하면 세션의 StartRegion에 쓴다 → 인게임 씬이 그 값으로 세계를 만든다.
#pragma once

#include "Scene.h"

namespace witch
{
    class WorldSelectScene : public Scene
    {
    public:
        SceneId Id() const override { return SceneId::WorldSelect; }

        void OnEnter(SceneContext& ctx) override;
        void OnUpdate(SceneContext& ctx, float dt) override;
        void OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl) override;
        std::wstring StatusText() const override;

    private:
        // 고를 수 있는 시작 지형 하나. 목록은 지형이 준비되면 채운다 — 지금은 비어 있다.
        struct Candidate
        {
            std::wstring name;
            std::wstring summary;   // 지형·기후·식생 소개
        };

        void Confirm(SceneContext& ctx);   // 고른 곳을 세션에 쓰고 인게임으로

        std::vector<Candidate> m_candidates;
        uint32_t               m_selected = 0;
    };
}
