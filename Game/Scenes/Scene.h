// Scene.h — 씬(화면 단위)의 바탕 클래스와, 씬들이 함께 쓰는 값.
//
// 게임의 흐름 (기획안 5.1의 1~4단계): 시작(타이틀) → 캐릭터 꾸미기·닉네임 → 시작 지형 정하기 → 인게임.
// 씬 하나가 한 화면을 맡는다: 들어올 때 준비하고(OnEnter), 프레임마다 갱신하고(OnUpdate) 그린다(OnRender).
// 씬끼리는 서로를 모른다. 다른 씬으로 가려면 관리자에게 요청하고(SceneManager::Request),
// 넘길 값은 GameSession에 적어 둔다.
#pragma once

#include "../../Engine/Core/Common.h"
#include "../../Engine/Core/Input.h"
#include "../../Engine/Core/Timer.h"
#include "../../Engine/RHI/Device.h"
#include "../../Engine/Render/Renderer.h"

namespace witch
{
    class SceneManager;

    // 순서 = 게임의 흐름
    enum class SceneId
    {
        Title,          // 타이틀
        Customize,      // 플레이어 커스터마이징 (외형·이름)
        WorldSelect,    // 월드에서 시작할 곳 고르기 (기획안의 "시작 지형 정하기")
        InGame,         // 인게임
        Count
    };
    const wchar_t* SceneName(SceneId id);

    // 주인공 꾸미기 결과 (기획안 3장: 외형과 이름은 플레이어가 정한다).
    // 꾸미기 씬이 채우고 인게임 씬이 읽는다. 부위의 종류와 가짓수는 꾸미기 콘텐츠가 정해지면 채운다 — 지금은 자리만.
    struct PlayerProfile
    {
        std::wstring name = L"리네아";   // 가칭 (기획안 3장)
        uint32_t hair = 0;
        uint32_t hat = 0;
        uint32_t cloak = 0;
        uint32_t skinTone = 0;
    };

    // 시작 지형 선택 결과 (기획안 5.1의 4단계: 준비된 시작 지형 중에서만 고른다.
    // 어느 것을 골라도 마을은 헤더브룩으로 같고, 지형·기후·식생만 달라진다).
    struct StartRegion
    {
        uint32_t index = 0;
    };

    // 씬 사이에 넘기는 값
    struct GameSession
    {
        PlayerProfile player;
        StartRegion   start;
    };

    // 씬이 쓰는 엔진 기능과 공유 값. 앱(WitchGame)이 프레임마다 만들어 씬에 넘긴다.
    struct SceneContext
    {
        rhi::Device&  device;
        Renderer&     renderer;
        Input&        input;
        const Timer&  timer;
        SceneManager& scenes;
        GameSession&  session;
    };

    class Scene
    {
    public:
        virtual ~Scene() = default;
        virtual SceneId Id() const = 0;

        virtual void OnEnter(SceneContext& /*ctx*/) {}                    // 이 씬으로 들어올 때
        virtual void OnExit(SceneContext& /*ctx*/) {}                     // 다른 씬으로 나갈 때
        virtual void OnUpdate(SceneContext& /*ctx*/, float /*dt*/) {}
        virtual void OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl) = 0;   // 백버퍼까지 그린다
        virtual void OnResize(SceneContext& /*ctx*/, UINT /*width*/, UINT /*height*/) {}
        virtual void OnShutdown(SceneContext& /*ctx*/) {}                 // 앱이 끝날 때 (한 번이라도 들어온 씬만)
        virtual std::wstring StatusText() const { return {}; }           // 창 제목에 붙일 정보

    protected:
        // 아직 그릴 것이 없는 씬: 백버퍼를 한 색(sRGB 16진수)으로 지운다.
        static void ClearBackBuffer(SceneContext& ctx, ID3D12GraphicsCommandList* cl, uint32_t srgbHex);
    };
}
