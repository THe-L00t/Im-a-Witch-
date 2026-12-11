// GraphicsDevice.h — D3D12 장치, 스왑체인, 프레임 동기화, 프레임별 업로드 영역, 화면 캡처.
#pragma once

#include "../Core/Common.h"

#include <functional>

namespace witch
{
    class GraphicsDevice
    {
    public:
        static constexpr UINT        kFrameCount = 2;
        static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        static constexpr DXGI_FORMAT kRenderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; // 셰이더는 선형으로 쓴다
        static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
        static constexpr UINT64      kUploadBytesPerFrame = 8ull * 1024 * 1024;

        GraphicsDevice() = default;
        ~GraphicsDevice();
        GraphicsDevice(const GraphicsDevice&) = delete;
        GraphicsDevice& operator=(const GraphicsDevice&) = delete;

        void Initialize(HWND hwnd, UINT width, UINT height, bool enableDebugLayer);
        void Shutdown();
        void Resize(UINT width, UINT height);
        void WaitForGpu();

        // 프레임: BeginFrame이 돌려준 명령 목록에 그리고 EndFrame으로 제출·표시.
        ID3D12GraphicsCommandList* BeginFrame(const float clearColorLinear[4]);
        void EndFrame(bool vsync);

        // 이번 프레임이 끝나면 백버퍼를 BMP로 저장한다.
        void RequestCapture(const std::wstring& bmpPath) { m_capturePath = bmpPath; }
        bool LastCaptureSucceeded() const { return m_lastCaptureOk; }

        // 이번 프레임 동안만 유효한 CPU 쓰기·GPU 읽기 메모리 (상수 버퍼 등).
        struct UploadAllocation
        {
            void* cpu = nullptr;
            D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
        };
        UploadAllocation AllocateUpload(UINT64 size, UINT64 alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);

        // 기본 힙 버퍼를 만들고 data를 올린다 (끝날 때까지 기다림 — 로딩용).
        ComPtr<ID3D12Resource> CreateStaticBuffer(const void* data, UINT64 size, D3D12_RESOURCE_STATES finalState);

        // 즉시 실행하고 GPU 완료까지 기다린다 (로딩용).
        void ExecuteImmediate(const std::function<void(ID3D12GraphicsCommandList*)>& record);

        ID3D12Device*       Device() const { return m_device.Get(); }
        ID3D12CommandQueue* Queue() const { return m_queue.Get(); }
        UINT  Width() const { return m_width; }
        UINT  Height() const { return m_height; }
        float AspectRatio() const { return m_height ? static_cast<float>(m_width) / static_cast<float>(m_height) : 1.0f; }
        const std::wstring& AdapterName() const { return m_adapterName; }

        // 디버그 레이어가 켜져 있으면 쌓인 D3D12 메시지를 로그로 옮긴다. 경고·오류 누적 수.
        void DrainDebugMessages();
        UINT DebugErrorCount() const { return m_debugErrors; }
        UINT DebugWarningCount() const { return m_debugWarnings; }

    private:
        void CreateDevice(bool enableDebugLayer);
        void CreateSwapChain(HWND hwnd);
        void CreateRenderTargets();
        void CreateDepthBuffer();
        void WaitForFrame(UINT frameIndex);
        void SignalFrame();
        void WriteCaptureFile();

        ComPtr<IDXGIFactory6>             m_factory;
        ComPtr<ID3D12Device>              m_device;
        ComPtr<ID3D12CommandQueue>        m_queue;
        ComPtr<IDXGISwapChain3>           m_swapChain;
        ComPtr<ID3D12DescriptorHeap>      m_rtvHeap;
        ComPtr<ID3D12DescriptorHeap>      m_dsvHeap;
        ComPtr<ID3D12Resource>            m_backBuffers[kFrameCount];
        ComPtr<ID3D12Resource>            m_depthBuffer;
        ComPtr<ID3D12CommandAllocator>    m_allocators[kFrameCount];
        ComPtr<ID3D12GraphicsCommandList> m_commandList;

        ComPtr<ID3D12CommandAllocator>    m_immAllocator;
        ComPtr<ID3D12GraphicsCommandList> m_immList;

        ComPtr<ID3D12InfoQueue> m_infoQueue;
        UINT                    m_debugErrors = 0;
        UINT                    m_debugWarnings = 0;

        ComPtr<ID3D12Fence> m_fence;
        HANDLE              m_fenceEvent = nullptr;
        UINT64              m_fenceValue = 0;
        UINT64              m_frameFenceValues[kFrameCount]{};

        ComPtr<ID3D12Resource> m_uploadBuffers[kFrameCount];
        uint8_t*               m_uploadCpu[kFrameCount]{};
        UINT64                 m_uploadOffset = 0;

        std::wstring                       m_capturePath;
        std::wstring                       m_captureRecordedPath;
        ComPtr<ID3D12Resource>             m_readback;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_captureFootprint{};
        bool                               m_lastCaptureOk = false;

        UINT  m_rtvDescriptorSize = 0;
        UINT  m_frameIndex = 0;
        UINT  m_width = 0;
        UINT  m_height = 0;
        bool  m_tearingSupported = false;
        bool  m_inFrame = false;
        std::wstring m_adapterName;
    };
}
