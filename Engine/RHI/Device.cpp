#include "Device.h"
#include "D3D12Helpers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace witch::rhi
{
    Device::~Device()
    {
        Shutdown();
    }

    // ────────────────────────────────────────────────────────────── 초기화

    void Device::Initialize(HWND hwnd, UINT width, UINT height, bool enableDebugLayer)
    {
        m_width = width ? width : 1;
        m_height = height ? height : 1;

        CreateDevice(enableDebugLayer);
        CheckFeatures();

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        WITCH_CHECK(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_queue)));

        m_resources.Create(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kResourceDescriptorCount, true, "Bindless");
        m_rtvs.Create(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvDescriptorCount, false, "RTV");
        m_dsvs.Create(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kDsvDescriptorCount, false, "DSV");

        CreateSwapChain(hwnd);
        CreateBackBuffers();

        for (UINT i = 0; i < kFrameCount; ++i)
        {
            WITCH_CHECK(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_allocators[i])));

            m_transient[i] = CreateBuffer(kTransientBytesPerFrame, D3D12_HEAP_TYPE_UPLOAD);
            D3D12_RANGE noRead{ 0, 0 };
            WITCH_CHECK(m_transient[i]->Map(0, &noRead, reinterpret_cast<void**>(&m_transientCpu[i])));
            m_transientSrv[i] = CreateRawSrv(m_transient[i].Get(), kTransientBytesPerFrame);
        }
        WITCH_CHECK(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_allocators[0].Get(), nullptr,
                                                IID_PPV_ARGS(&m_commandList)));
        WITCH_CHECK(m_commandList->Close());

        WITCH_CHECK(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
        m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!m_fenceEvent)
            WITCH_CHECK(HRESULT_FROM_WIN32(GetLastError()));

        LogLine(L"[rhi] 초기화: %s, %ux%u, 바인드리스 서술자 %u개, 테어링 %d",
                m_adapterName.c_str(), m_width, m_height, kResourceDescriptorCount, m_tearingSupported ? 1 : 0);
    }

    void Device::CreateDevice(bool enableDebugLayer)
    {
        UINT factoryFlags = 0;
        if (enableDebugLayer)
        {
            ComPtr<ID3D12Debug> debug;
            if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
            {
                debug->EnableDebugLayer();
                factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
                LogLine(L"[rhi] D3D12 디버그 레이어 켬");
            }
            else
            {
                LogLine(L"[rhi] 디버그 레이어 없음 — 끄고 진행");
            }
        }
        WITCH_CHECK(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&m_factory)));

        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0;
             m_factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND;
             ++i)
        {
            DXGI_ADAPTER_DESC1 desc{};
            adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                continue;
            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&m_device))))
            {
                m_adapterName = desc.Description;
                break;
            }
        }
        if (!m_device)
            throw std::runtime_error("No D3D12 hardware adapter (feature level 12_0) found");

        if (enableDebugLayer && SUCCEEDED(m_device.As(&m_infoQueue)) && IsDebuggerPresent())
        {
            m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
            m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
        }

        ComPtr<IDXGIFactory5> f5;
        if (SUCCEEDED(m_factory.As(&f5)))
        {
            BOOL allow = FALSE;
            if (SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))))
                m_tearingSupported = allow == TRUE;
        }
    }

    void Device::CheckFeatures()
    {
        D3D12_FEATURE_DATA_SHADER_MODEL sm{ D3D_SHADER_MODEL_6_6 };
        if (FAILED(m_device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) ||
            sm.HighestShaderModel < D3D_SHADER_MODEL_6_6)
            throw std::runtime_error("GPU/driver does not support Shader Model 6.6 (needed for bindless)");

        D3D12_FEATURE_DATA_D3D12_OPTIONS opt{};
        WITCH_CHECK(m_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &opt, sizeof(opt)));
        if (opt.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_3)
            throw std::runtime_error("GPU does not support resource binding tier 3 (needed for bindless)");

        D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
        if (SUCCEEDED(m_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5))) &&
            o5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 && SUCCEEDED(m_device.As(&m_device5)))
            m_rayTracing = true;
        LogLine(L"[rhi] 인라인 레이 트레이싱(DXR 1.1): %s", m_rayTracing ? L"사용" : L"없음 → 그림자 맵·화면공간 AO");
    }

    void Device::CreateSwapChain(HWND hwnd)
    {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = m_width;
        sd.Height = m_height;
        sd.Format = kBackBufferFormat;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = kFrameCount;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.SampleDesc.Count = 1;
        sd.Flags = m_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

        ComPtr<IDXGISwapChain1> sc1;
        WITCH_CHECK(m_factory->CreateSwapChainForHwnd(m_queue.Get(), hwnd, &sd, nullptr, nullptr, &sc1));
        WITCH_CHECK(m_factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER));
        WITCH_CHECK(sc1.As(&m_swapChain));
    }

    void Device::CreateBackBuffers()
    {
        D3D12_RENDER_TARGET_VIEW_DESC rv{};
        rv.Format = kBackBufferRtvFormat;
        rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        for (UINT i = 0; i < kFrameCount; ++i)
        {
            WITCH_CHECK(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_backBuffers[i])));
            m_backBufferRtv[i] = AllocateRtv();
            m_device->CreateRenderTargetView(m_backBuffers[i].Get(), &rv, m_backBufferRtv[i]);
        }
        m_backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
    }

    void Device::ReleaseBackBuffers()
    {
        for (UINT i = 0; i < kFrameCount; ++i)
        {
            m_backBuffers[i].Reset();
            if (m_backBufferRtv[i].ptr)
                FreeRtv(m_backBufferRtv[i]);
            m_backBufferRtv[i] = {};
        }
    }

    void Device::Shutdown()
    {
        if (!m_device)
            return;
        WaitForGpu();
        for (UINT i = 0; i < kFrameCount; ++i)
        {
            ReleaseCompleted(i);
            if (m_transient[i] && m_transientCpu[i])
                m_transient[i]->Unmap(0, nullptr);
            m_transientCpu[i] = nullptr;
        }
        m_pendingUploads.clear();
        m_staging.clear();
        DrainDebugMessages();
        if (m_infoQueue)
            LogLine(L"[rhi] D3D12 디버그 메시지 합계: 오류 %u, 경고 %u", m_debugErrors, m_debugWarnings);
        m_infoQueue.Reset();
        if (m_fenceEvent)
        {
            CloseHandle(m_fenceEvent);
            m_fenceEvent = nullptr;
        }
        m_device5.Reset();
        m_device.Reset();
    }

    // ────────────────────────────────────────────────────────────── 동기화

    void Device::WaitForFence(UINT64 value)
    {
        if (value != 0 && m_fence->GetCompletedValue() < value)
        {
            WITCH_CHECK(m_fence->SetEventOnCompletion(value, m_fenceEvent));
            WaitForSingleObject(m_fenceEvent, INFINITE);
        }
    }

    void Device::WaitForGpu()
    {
        if (!m_queue || !m_fence)
            return;
        const UINT64 v = ++m_fenceValue;
        WITCH_CHECK(m_queue->Signal(m_fence.Get(), v));
        WaitForFence(v);
    }

    void Device::Resize(UINT width, UINT height)
    {
        if (width == 0 || height == 0 || (width == m_width && height == m_height))
            return;
        WaitForGpu();
        ReleaseBackBuffers();
        m_width = width;
        m_height = height;
        WITCH_CHECK(m_swapChain->ResizeBuffers(kFrameCount, m_width, m_height, kBackBufferFormat,
                                               m_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0));
        CreateBackBuffers();
    }

    void Device::ReleaseCompleted(UINT slot)
    {
        m_releaseQueue[slot].clear();
        for (uint32_t idx : m_descriptorReleaseQueue[slot])
            m_resources.Free(idx);
        m_descriptorReleaseQueue[slot].clear();
    }

    // ────────────────────────────────────────────────────────────── 프레임

    ID3D12GraphicsCommandList* Device::BeginFrame()
    {
        WaitForFence(m_slotFence[m_frameSlot]);   // 이 프레임 슬롯을 GPU가 다 쓸 때까지
        ReleaseCompleted(m_frameSlot);
        m_transientOffset = 0;

        WITCH_CHECK(m_allocators[m_frameSlot]->Reset());
        WITCH_CHECK(m_commandList->Reset(m_allocators[m_frameSlot].Get(), nullptr));

        ID3D12DescriptorHeap* heaps[] = { m_resources.heap.Get() };
        m_commandList->SetDescriptorHeaps(1, heaps);

        FlushUploads(m_commandList.Get());

        auto toRt = dx::Transition(BackBuffer(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_commandList->ResourceBarrier(1, &toRt);
        return m_commandList.Get();
    }

    void Device::EndFrame(bool vsync)
    {
        ID3D12Resource* bb = BackBuffer();
        const bool capturing = !m_capturePath.empty();

        if (capturing)
        {
            D3D12_RESOURCE_DESC desc = bb->GetDesc();
            UINT64 total = 0;
            m_device->GetCopyableFootprints(&desc, 0, 1, 0, &m_captureFootprint, nullptr, nullptr, &total);
            if (!m_readback || m_readback->GetDesc().Width < total)
                m_readback = CreateBuffer(total, D3D12_HEAP_TYPE_READBACK);

            auto toCopy = dx::Transition(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_commandList->ResourceBarrier(1, &toCopy);
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = m_readback.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = m_captureFootprint;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = bb;
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            m_commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            auto toPresent = dx::Transition(bb, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
            m_commandList->ResourceBarrier(1, &toPresent);

            m_captureActivePath = m_capturePath;
            m_capturePath.clear();
        }
        else
        {
            auto toPresent = dx::Transition(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
            m_commandList->ResourceBarrier(1, &toPresent);
        }

        WITCH_CHECK(m_commandList->Close());
        ID3D12CommandList* lists[] = { m_commandList.Get() };
        m_queue->ExecuteCommandLists(1, lists);

        const UINT flags = (!vsync && m_tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0;
        WITCH_CHECK(m_swapChain->Present(vsync ? 1 : 0, flags));

        const UINT64 v = ++m_fenceValue;
        WITCH_CHECK(m_queue->Signal(m_fence.Get(), v));
        m_slotFence[m_frameSlot] = v;

        if (capturing)
        {
            WaitForGpu();
            WriteCapture();
        }

        m_frameSlot = (m_frameSlot + 1) % kFrameCount;
        m_backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
        DrainDebugMessages();
    }

    // ────────────────────────────────────────────────────────────── 서술자

    void Device::DescriptorPool::Create(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t count, bool shaderVisible, const char* name)
    {
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = type;
        d.NumDescriptors = count;
        d.Flags = shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        WITCH_CHECK(device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap)));
        stride = device->GetDescriptorHandleIncrementSize(type);
        capacity = count;
        next = 0;
        free.clear();
        label = name;
    }

    uint32_t Device::DescriptorPool::Allocate()
    {
        if (!free.empty())
        {
            const uint32_t i = free.back();
            free.pop_back();
            return i;
        }
        if (next >= capacity)
            throw std::runtime_error(std::string(label) + " descriptor heap exhausted");
        return next++;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Device::DescriptorPool::Cpu(uint32_t index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE h = heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += static_cast<SIZE_T>(index) * stride;
        return h;
    }

    uint32_t Device::DescriptorPool::IndexOf(D3D12_CPU_DESCRIPTOR_HANDLE h) const
    {
        return static_cast<uint32_t>((h.ptr - heap->GetCPUDescriptorHandleForHeapStart().ptr) / stride);
    }

    uint32_t Device::AllocateDescriptor() { return m_resources.Allocate(); }

    // 바인드리스 번호는 GPU가 그 프레임을 다 쓴 뒤에 돌려준다 (셰이더가 아직 읽고 있을 수 있다).
    void Device::FreeDescriptor(uint32_t index)
    {
        if (index != kInvalidDescriptor)
            m_descriptorReleaseQueue[m_frameSlot].push_back(index);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Device::CpuDescriptor(uint32_t index) const { return m_resources.Cpu(index); }

    // RTV·DSV는 명령을 기록할 때 복사되므로 바로 돌려줘도 된다.
    D3D12_CPU_DESCRIPTOR_HANDLE Device::AllocateRtv() { return m_rtvs.Cpu(m_rtvs.Allocate()); }
    D3D12_CPU_DESCRIPTOR_HANDLE Device::AllocateDsv() { return m_dsvs.Cpu(m_dsvs.Allocate()); }
    void Device::FreeRtv(D3D12_CPU_DESCRIPTOR_HANDLE h) { m_rtvs.Free(m_rtvs.IndexOf(h)); }
    void Device::FreeDsv(D3D12_CPU_DESCRIPTOR_HANDLE h) { m_dsvs.Free(m_dsvs.IndexOf(h)); }

    uint32_t Device::CreateSrv(ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC& desc)
    {
        const uint32_t idx = AllocateDescriptor();
        m_device->CreateShaderResourceView(resource, &desc, CpuDescriptor(idx));
        return idx;
    }

    uint32_t Device::CreateStructuredSrv(ID3D12Resource* buffer, UINT elementCount, UINT stride)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Buffer.NumElements = elementCount;
        d.Buffer.StructureByteStride = stride;
        return CreateSrv(buffer, d);
    }

    uint32_t Device::CreateRawSrv(ID3D12Resource* buffer, UINT64 byteSize)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_R32_TYPELESS;
        d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Buffer.NumElements = static_cast<UINT>(byteSize / 4);
        d.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        return CreateSrv(buffer, d);
    }

    uint32_t Device::CreateTextureSrv(ID3D12Resource* texture, DXGI_FORMAT format)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = format;
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels = UINT(-1);   // 가진 밉 전부
        return CreateSrv(texture, d);
    }

    uint32_t Device::CreateTextureArraySrv(ID3D12Resource* texture, DXGI_FORMAT format)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = format;
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2DArray.MipLevels = UINT(-1);   // 가진 밉 전부
        d.Texture2DArray.ArraySize = texture->GetDesc().DepthOrArraySize;
        return CreateSrv(texture, d);
    }

    uint32_t Device::CreateAccelerationStructureSrv(D3D12_GPU_VIRTUAL_ADDRESS address)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.RaytracingAccelerationStructure.Location = address;
        return CreateSrv(nullptr, d);
    }

    // ────────────────────────────────────────────────────────────── 자원

    ComPtr<ID3D12Resource> Device::CreateBufferInState(UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state)
    {
        auto hp = dx::HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        auto desc = dx::BufferDesc(size, flags);
        ComPtr<ID3D12Resource> r;
        WITCH_CHECK(m_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)));
        return r;
    }

    ComPtr<ID3D12Resource> Device::CreateBuffer(UINT64 size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_FLAGS flags)
    {
        auto hp = dx::HeapProps(heap);
        auto desc = dx::BufferDesc(size, flags);
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
        if (heap == D3D12_HEAP_TYPE_UPLOAD)   state = D3D12_RESOURCE_STATE_GENERIC_READ;
        if (heap == D3D12_HEAP_TYPE_READBACK) state = D3D12_RESOURCE_STATE_COPY_DEST;
        ComPtr<ID3D12Resource> r;
        WITCH_CHECK(m_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)));
        return r;
    }

    ComPtr<ID3D12Resource> Device::CreateTexture2D(DXGI_FORMAT format, UINT width, UINT height,
                                                   D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES initialState,
                                                   const D3D12_CLEAR_VALUE* clear, UINT16 mipLevels, UINT16 arraySize)
    {
        auto hp = dx::HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        auto desc = dx::Tex2DDesc(format, width, height, flags, mipLevels, arraySize);
        ComPtr<ID3D12Resource> r;
        WITCH_CHECK(m_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, initialState, clear, IID_PPV_ARGS(&r)));
        return r;
    }

    void Device::UploadBuffer(ID3D12Resource* dst, UINT64 dstOffset, const void* data, UINT64 size, D3D12_RESOURCE_STATES readState)
    {
        if (size == 0)
            return;
        PendingUpload u;
        memcpy(AllocateStaging(size, 16, u.staging, u.stagingOffset), data, static_cast<size_t>(size));
        u.dst = dst;
        u.dstOffset = dstOffset;
        u.size = size;
        u.readState = readState;
        m_pendingUploads.push_back(std::move(u));
    }

    void Device::UploadTexture2D(ID3D12Resource* dst, const void* data, UINT rowBytes, D3D12_RESOURCE_STATES finalState, UINT mip)
    {
        D3D12_RESOURCE_DESC desc = dst->GetDesc();
        PendingUpload u;
        UINT64 total = 0;
        UINT rows = 0;
        UINT64 rowSize = 0;
        m_device->GetCopyableFootprints(&desc, mip, 1, 0, &u.footprint, &rows, &rowSize, &total);
        // 텍스처 데이터는 임시 버퍼 안에서 512바이트 경계에 놓아야 한다
        uint8_t* mapped = AllocateStaging(total, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, u.staging, u.stagingOffset);
        const uint8_t* src = static_cast<const uint8_t*>(data);
        for (UINT y = 0; y < rows; ++y)
            memcpy(mapped + static_cast<UINT64>(y) * u.footprint.Footprint.RowPitch, src + static_cast<UINT64>(y) * rowBytes, rowBytes);
        u.footprint.Offset = u.stagingOffset;
        u.dst = dst;
        u.readState = finalState;
        u.isTexture = true;
        u.subresource = mip;
        m_pendingUploads.push_back(std::move(u));
    }

    uint8_t* Device::AllocateStaging(UINT64 size, UINT64 alignment, ID3D12Resource*& buffer, UINT64& offset)
    {
        if (!m_staging.empty())
        {
            StagingChunk& c = m_staging.back();
            const UINT64 at = dx::AlignUp(c.used, alignment);
            if (at + size <= c.size)
            {
                c.used = at + size;
                buffer = c.buffer.Get();
                offset = at;
                return c.cpu + at;
            }
        }
        // 새 덩어리 (큰 업로드는 그 크기만큼). 복사가 끝난 프레임 뒤에 통째로 놓는다.
        StagingChunk c;
        c.size = std::max(size, kStagingChunkBytes);
        c.buffer = CreateBuffer(c.size, D3D12_HEAP_TYPE_UPLOAD);
        D3D12_RANGE noRead{ 0, 0 };
        WITCH_CHECK(c.buffer->Map(0, &noRead, reinterpret_cast<void**>(&c.cpu)));
        c.used = size;
        m_staging.push_back(std::move(c));
        buffer = m_staging.back().buffer.Get();
        offset = 0;
        return m_staging.back().cpu;
    }

    void Device::FlushUploads(ID3D12GraphicsCommandList* cl)
    {
        if (m_pendingUploads.empty())
            return;

        // 버퍼는 COMMON → COPY_DEST로 자동 승격되고, 텍스처는 COPY_DEST로 만들어져 있다.
        std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> touched;
        for (PendingUpload& u : m_pendingUploads)
        {
            if (u.isTexture)
            {
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = u.dst;
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = u.subresource;
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = u.staging;
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint = u.footprint;
                cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            }
            else
            {
                cl->CopyBufferRegion(u.dst, u.dstOffset, u.staging, u.stagingOffset, u.size);
            }
            bool seen = false;
            for (auto& t : touched)
                if (t.first == u.dst) { t.second |= u.readState; seen = true; break; }
            if (!seen)
                touched.emplace_back(u.dst, u.readState);
        }
        if (!m_uploadLogged)
        {
            UINT64 bytes = 0;
            for (const StagingChunk& c : m_staging) bytes += c.used;
            LogLine(L"[rhi] 첫 업로드: %zu건, 임시 버퍼 %zu개 (%.1f MB)", m_pendingUploads.size(), m_staging.size(), double(bytes) / (1 << 20));
            m_uploadLogged = true;
        }
        for (StagingChunk& c : m_staging)
            m_releaseQueue[m_frameSlot].push_back(std::move(c.buffer));   // GPU가 복사를 마친 뒤 놓는다
        m_staging.clear();

        std::vector<D3D12_RESOURCE_BARRIER> barriers;
        for (auto& t : touched)
            barriers.push_back(dx::Transition(t.first, D3D12_RESOURCE_STATE_COPY_DEST, t.second));
        cl->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
        m_pendingUploads.clear();
    }

    void Device::DeferRelease(ComPtr<ID3D12Resource> resource)
    {
        if (resource)
            m_releaseQueue[m_frameSlot].push_back(std::move(resource));
    }

    Device::Transient Device::AllocateTransient(UINT64 size, UINT64 alignment)
    {
        UINT64 offset = dx::AlignUp(m_transientOffset, alignment);
        if (offset + size > kTransientBytesPerFrame)
            throw std::runtime_error("Per-frame transient upload area exhausted");
        m_transientOffset = offset + size;
        Transient t;
        t.cpu = m_transientCpu[m_frameSlot] + offset;
        t.gpu = m_transient[m_frameSlot]->GetGPUVirtualAddress() + offset;
        t.offset = offset;
        return t;
    }

    // ────────────────────────────────────────────────────────────── 진단

    void Device::DrainDebugMessages()
    {
        if (!m_infoQueue)
            return;
        const UINT64 count = m_infoQueue->GetNumStoredMessages();
        for (UINT64 i = 0; i < count; ++i)
        {
            SIZE_T size = 0;
            m_infoQueue->GetMessage(i, nullptr, &size);
            std::vector<uint8_t> storage(size);
            auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            if (FAILED(m_infoQueue->GetMessage(i, msg, &size)))
                continue;
            const wchar_t* sev = nullptr;
            switch (msg->Severity)
            {
            case D3D12_MESSAGE_SEVERITY_CORRUPTION: sev = L"CORRUPTION"; ++m_debugErrors; break;
            case D3D12_MESSAGE_SEVERITY_ERROR:      sev = L"ERROR";      ++m_debugErrors; break;
            case D3D12_MESSAGE_SEVERITY_WARNING:    sev = L"WARNING";    ++m_debugWarnings; break;
            default: break;
            }
            if (sev)
                LogLine(L"[d3d12 %s] %s", sev,
                        Utf8ToWide(std::string(msg->pDescription, msg->DescriptionByteLength ? msg->DescriptionByteLength - 1 : 0)).c_str());
        }
        m_infoQueue->ClearStoredMessages();
    }

    void Device::WriteCapture()
    {
        m_lastCaptureOk = false;
        const UINT w = m_captureFootprint.Footprint.Width;
        const UINT h = m_captureFootprint.Footprint.Height;
        const UINT pitch = m_captureFootprint.Footprint.RowPitch;

        uint8_t* data = nullptr;
        D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(m_captureFootprint.Offset + static_cast<UINT64>(pitch) * h) };
        if (FAILED(m_readback->Map(0, &readRange, reinterpret_cast<void**>(&data))))
        {
            LogLine(L"[rhi] 캡처 Map 실패");
            return;
        }

        const UINT rowBytes = (w * 3 + 3) & ~3u;
        BITMAPFILEHEADER fh{};
        BITMAPINFOHEADER ih{};
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof(fh) + sizeof(ih);
        fh.bfSize = fh.bfOffBits + rowBytes * h;
        ih.biSize = sizeof(ih);
        ih.biWidth = static_cast<LONG>(w);
        ih.biHeight = static_cast<LONG>(h);
        ih.biPlanes = 1;
        ih.biBitCount = 24;
        ih.biCompression = BI_RGB;
        ih.biSizeImage = rowBytes * h;

        FILE* f = nullptr;
        if (_wfopen_s(&f, m_captureActivePath.c_str(), L"wb") != 0 || !f)
        {
            D3D12_RANGE none{ 0, 0 };
            m_readback->Unmap(0, &none);
            LogLine(L"[rhi] 캡처 파일 열기 실패: %s", m_captureActivePath.c_str());
            return;
        }
        fwrite(&fh, sizeof(fh), 1, f);
        fwrite(&ih, sizeof(ih), 1, f);
        std::vector<uint8_t> row(rowBytes, 0);
        const uint8_t* base = data + m_captureFootprint.Offset;
        for (UINT y = h; y-- > 0;)
        {
            const uint8_t* src = base + static_cast<size_t>(y) * pitch;
            for (UINT x = 0; x < w; ++x)
            {
                row[x * 3 + 0] = src[x * 4 + 2];
                row[x * 3 + 1] = src[x * 4 + 1];
                row[x * 3 + 2] = src[x * 4 + 0];
            }
            fwrite(row.data(), 1, rowBytes, f);
        }
        fclose(f);
        D3D12_RANGE none{ 0, 0 };
        m_readback->Unmap(0, &none);
        m_lastCaptureOk = true;
        LogLine(L"[rhi] 캡처 저장: %s (%ux%u)", m_captureActivePath.c_str(), w, h);
    }
}
