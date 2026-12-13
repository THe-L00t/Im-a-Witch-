// Device.h — D3D12 장치 계층 (RHI).
//
// 이 게임에 맞춘 설계:
//  - 바인드리스: 셰이더가 보는 서술자 힙 하나에 모든 SRV를 두고, 셰이더는 번호로 꺼낸다 (SM 6.6).
//    → 식물 종이 수천이 되어도 그리기마다 서술자 테이블을 바꿀 일이 없다.
//  - 비차단 업로드: 정적 데이터 업로드는 큐에 쌓였다가 다음 프레임 맨 앞에서 복사된다 (GPU를 멈추지 않음).
//    → 큐브가 움직이며 세계를 스트리밍할 때 멈칫하지 않게 하는 바탕.
//  - 프레임 업로드 영역: 매 프레임 바뀌는 데이터(상수, 보이는 인스턴스 행렬)는 프레임별 링에 쓰고 버린다.
//  - 지연 해제: GPU가 쓰고 있을 수 있는 자원은 그 프레임이 끝난 뒤 놓는다.
#pragma once

#include "../Core/Common.h"

#include <functional>

namespace witch::rhi
{
    constexpr uint32_t kInvalidDescriptor = 0xFFFFFFFFu;

    class Device
    {
    public:
        static constexpr UINT        kFrameCount = 2;
        static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        static constexpr DXGI_FORMAT kBackBufferRtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        static constexpr UINT        kResourceDescriptorCount = 65536;
        static constexpr UINT        kRtvDescriptorCount = 64;
        static constexpr UINT        kDsvDescriptorCount = 16;
        static constexpr UINT64      kTransientBytesPerFrame = 32ull * 1024 * 1024;

        Device() = default;
        ~Device();
        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;

        void Initialize(HWND hwnd, UINT width, UINT height, bool enableDebugLayer);
        void Shutdown();
        void Resize(UINT width, UINT height);
        void WaitForGpu();

        // ── 프레임 ──────────────────────────────────────────────
        // BeginFrame: 이 프레임 슬롯이 비기를 기다림 → 지연 해제 → 명령 목록 열기 → 대기 중 업로드 복사
        //             → 서술자 힙 설정 → 백버퍼를 렌더 타깃 상태로.
        ID3D12GraphicsCommandList* BeginFrame();
        void EndFrame(bool vsync);          // 백버퍼를 표시 상태로 → 제출 → 표시 (캡처 요청이 있으면 저장)

        ID3D12Resource*             BackBuffer() const { return m_backBuffers[m_backBufferIndex].Get(); }
        D3D12_CPU_DESCRIPTOR_HANDLE BackBufferRtv() const { return m_backBufferRtv[m_backBufferIndex]; }
        UINT  FrameSlot() const { return m_frameSlot; }
        UINT  Width() const { return m_width; }
        UINT  Height() const { return m_height; }
        float AspectRatio() const { return m_height ? float(m_width) / float(m_height) : 1.0f; }

        // ── 서술자 ─────────────────────────────────────────────
        uint32_t AllocateDescriptor();                     // 바인드리스 힙 번호
        void     FreeDescriptor(uint32_t index);           // 지연 해제
        D3D12_CPU_DESCRIPTOR_HANDLE CpuDescriptor(uint32_t index) const;
        ID3D12DescriptorHeap* ResourceHeap() const { return m_resources.heap.Get(); }

        D3D12_CPU_DESCRIPTOR_HANDLE AllocateRtv();
        D3D12_CPU_DESCRIPTOR_HANDLE AllocateDsv();
        void FreeRtv(D3D12_CPU_DESCRIPTOR_HANDLE h);
        void FreeDsv(D3D12_CPU_DESCRIPTOR_HANDLE h);

        uint32_t CreateStructuredSrv(ID3D12Resource* buffer, UINT elementCount, UINT stride);
        uint32_t CreateRawSrv(ID3D12Resource* buffer, UINT64 byteSize);
        uint32_t CreateTextureSrv(ID3D12Resource* texture, DXGI_FORMAT format);
        uint32_t CreateTextureArraySrv(ID3D12Resource* texture, DXGI_FORMAT format);   // Texture2DArray (장 수는 자원에서 읽는다)
        uint32_t CreateAccelerationStructureSrv(D3D12_GPU_VIRTUAL_ADDRESS address);

        // 인라인 레이 트레이싱 (DXR 1.1, RayQuery). 없으면 그림자 맵·화면공간 AO로 대체한다.
        bool          RayTracingSupported() const { return m_rayTracing; }
        ID3D12Device5* Native5() const { return m_device5.Get(); }

        // ── 자원 ───────────────────────────────────────────────
        ComPtr<ID3D12Resource> CreateBuffer(UINT64 size, D3D12_HEAP_TYPE heap = D3D12_HEAP_TYPE_DEFAULT,
                                            D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);
        // 상태를 직접 정하는 버퍼 (가속 구조: RAYTRACING_ACCELERATION_STRUCTURE, 스크래치: UNORDERED_ACCESS)
        ComPtr<ID3D12Resource> CreateBufferInState(UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state);
        ComPtr<ID3D12Resource> CreateTexture2D(DXGI_FORMAT format, UINT width, UINT height,
                                               D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES initialState,
                                               const D3D12_CLEAR_VALUE* clear = nullptr, UINT16 mipLevels = 1, UINT16 arraySize = 1);

        // 정적 버퍼의 일부를 채운다. 다음 BeginFrame에서 복사되고, 그 프레임 안에서 readState로 읽을 수 있다.
        // (버퍼는 명령 목록이 끝나면 COMMON으로 돌아가고, 다음 프레임에 읽을 때 자동 승격된다.)
        void UploadBuffer(ID3D12Resource* dst, UINT64 dstOffset, const void* data, UINT64 size,
                          D3D12_RESOURCE_STATES readState);
        // COPY_DEST 상태로 만든 2D 텍스처의 밉 하나를 채운다. 텍스처는 그 프레임의 복사가 끝난 뒤 finalState로 바뀐다.
        // 밉이 여러 개면 모든 밉을 같은 프레임 안에 넣어야 한다 (상태 전환이 자원 단위다).
        void UploadTexture2D(ID3D12Resource* dst, const void* data, UINT rowBytes, D3D12_RESOURCE_STATES finalState, UINT mip = 0);

        void DeferRelease(ComPtr<ID3D12Resource> resource);

        // ── 프레임 업로드 영역 ──────────────────────────────────
        struct Transient
        {
            uint8_t* cpu = nullptr;
            D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
            UINT64 offset = 0;     // 이 프레임 영역 안 바이트 위치
        };
        Transient AllocateTransient(UINT64 size, UINT64 alignment = 256);
        uint32_t  TransientSrv() const { return m_transientSrv[m_frameSlot]; }   // ByteAddressBuffer

        // ── 진단 ───────────────────────────────────────────────
        void RequestCapture(const std::wstring& bmpPath) { m_capturePath = bmpPath; }
        bool LastCaptureSucceeded() const { return m_lastCaptureOk; }
        void DrainDebugMessages();
        UINT DebugErrorCount() const { return m_debugErrors; }
        UINT DebugWarningCount() const { return m_debugWarnings; }

        ID3D12Device*       Native() const { return m_device.Get(); }
        ID3D12CommandQueue* Queue() const { return m_queue.Get(); }
        const std::wstring& AdapterName() const { return m_adapterName; }

    private:
        struct PendingUpload
        {
            ID3D12Resource*        staging = nullptr;   // 임시 버퍼 덩어리 (m_staging이 들고 있다)
            UINT64                 stagingOffset = 0;
            ID3D12Resource*        dst = nullptr;
            UINT64                 dstOffset = 0;
            UINT64                 size = 0;
            D3D12_RESOURCE_STATES  readState = D3D12_RESOURCE_STATE_COMMON;
            bool                   isTexture = false;
        UINT                   subresource = 0;     // 텍스처: 밉 번호
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        };

        // 정적 업로드의 임시 버퍼. 업로드마다 버퍼를 하나씩 만들지 않고 큰 덩어리를 잘라 쓴다
        // (메시·재질 수백 건을 올려도 버퍼는 몇 개 — 세계를 스트리밍할 때 자원 생성으로 멈칫하지 않게).
        struct StagingChunk
        {
            ComPtr<ID3D12Resource> buffer;
            uint8_t* cpu = nullptr;
            UINT64   size = 0, used = 0;
        };
        static constexpr UINT64 kStagingChunkBytes = 8ull * 1024 * 1024;
        uint8_t* AllocateStaging(UINT64 size, UINT64 alignment, ID3D12Resource*& buffer, UINT64& offset);

        // 서술자 힙 하나와 빈 자리 목록. 세 힙(바인드리스·RTV·DSV)이 같은 방식으로 번호를 내준다.
        struct DescriptorPool
        {
            ComPtr<ID3D12DescriptorHeap> heap;
            UINT                  stride = 0;
            uint32_t              capacity = 0, next = 0;
            std::vector<uint32_t> free;
            const char*           label = "";

            void     Create(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t count, bool shaderVisible, const char* name);
            uint32_t Allocate();
            void     Free(uint32_t index) { free.push_back(index); }
            D3D12_CPU_DESCRIPTOR_HANDLE Cpu(uint32_t index) const;
            uint32_t IndexOf(D3D12_CPU_DESCRIPTOR_HANDLE h) const;
        };

        void CreateDevice(bool enableDebugLayer);
        void CheckFeatures();
        void WaitForFence(UINT64 value);
        uint32_t CreateSrv(ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC& desc);
        void CreateSwapChain(HWND hwnd);
        void CreateBackBuffers();
        void ReleaseBackBuffers();
        void FlushUploads(ID3D12GraphicsCommandList* cl);
        void ReleaseCompleted(UINT slot);
        void WriteCapture();

        ComPtr<IDXGIFactory6>             m_factory;
        ComPtr<ID3D12Device>              m_device;
        ComPtr<ID3D12Device5>             m_device5;
        bool                              m_rayTracing = false;
        ComPtr<ID3D12CommandQueue>        m_queue;
        ComPtr<IDXGISwapChain3>           m_swapChain;
        ComPtr<ID3D12InfoQueue>           m_infoQueue;

        DescriptorPool                    m_resources, m_rtvs, m_dsvs;   // 바인드리스(셰이더가 봄), RTV, DSV

        ComPtr<ID3D12Resource>            m_backBuffers[kFrameCount];
        D3D12_CPU_DESCRIPTOR_HANDLE       m_backBufferRtv[kFrameCount]{};
        UINT                              m_backBufferIndex = 0;

        ComPtr<ID3D12CommandAllocator>    m_allocators[kFrameCount];
        ComPtr<ID3D12GraphicsCommandList> m_commandList;
        ComPtr<ID3D12Fence>               m_fence;
        HANDLE                            m_fenceEvent = nullptr;
        UINT64                            m_fenceValue = 0;
        UINT64                            m_slotFence[kFrameCount]{};
        UINT                              m_frameSlot = 0;

        ComPtr<ID3D12Resource>            m_transient[kFrameCount];
        uint8_t*                          m_transientCpu[kFrameCount]{};
        uint32_t                          m_transientSrv[kFrameCount]{};
        UINT64                            m_transientOffset = 0;

        std::vector<PendingUpload>              m_pendingUploads;
        std::vector<StagingChunk>               m_staging;         // 아직 복사되지 않은 업로드가 쓰는 덩어리들
        bool                                    m_uploadLogged = false;
        std::vector<ComPtr<ID3D12Resource>>     m_releaseQueue[kFrameCount];
        std::vector<uint32_t>                   m_descriptorReleaseQueue[kFrameCount];

        std::wstring                       m_capturePath, m_captureActivePath;
        ComPtr<ID3D12Resource>             m_readback;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_captureFootprint{};
        bool                               m_lastCaptureOk = false;

        UINT m_debugErrors = 0, m_debugWarnings = 0;
        UINT m_width = 0, m_height = 0;
        bool m_tearingSupported = false;
        std::wstring m_adapterName;
    };
}
