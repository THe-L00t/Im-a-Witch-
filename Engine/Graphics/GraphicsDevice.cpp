#include "GraphicsDevice.h"
#include "D3D12Helpers.h"

#include <cstdio>

namespace witch
{
    GraphicsDevice::~GraphicsDevice()
    {
        Shutdown();
    }

    void GraphicsDevice::Initialize(HWND hwnd, UINT width, UINT height, bool enableDebugLayer)
    {
        m_width = width ? width : 1;
        m_height = height ? height : 1;

        CreateDevice(enableDebugLayer);

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        WITCH_CHECK(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_queue)));

        CreateSwapChain(hwnd);

        D3D12_DESCRIPTOR_HEAP_DESC rtv{};
        rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtv.NumDescriptors = kFrameCount;
        WITCH_CHECK(m_device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&m_rtvHeap)));
        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC dsv{};
        dsv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsv.NumDescriptors = 1;
        WITCH_CHECK(m_device->CreateDescriptorHeap(&dsv, IID_PPV_ARGS(&m_dsvHeap)));

        CreateRenderTargets();
        CreateDepthBuffer();

        for (UINT i = 0; i < kFrameCount; ++i)
        {
            WITCH_CHECK(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_allocators[i])));

            auto heap = dx::HeapProps(D3D12_HEAP_TYPE_UPLOAD);
            auto desc = dx::BufferDesc(kUploadBytesPerFrame);
            WITCH_CHECK(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_uploadBuffers[i])));
            D3D12_RANGE noRead{ 0, 0 };
            WITCH_CHECK(m_uploadBuffers[i]->Map(0, &noRead, reinterpret_cast<void**>(&m_uploadCpu[i])));
        }
        WITCH_CHECK(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_allocators[0].Get(), nullptr,
                                                IID_PPV_ARGS(&m_commandList)));
        WITCH_CHECK(m_commandList->Close());

        WITCH_CHECK(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_immAllocator)));
        WITCH_CHECK(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_immAllocator.Get(), nullptr,
                                                IID_PPV_ARGS(&m_immList)));
        WITCH_CHECK(m_immList->Close());

        WITCH_CHECK(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
        m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!m_fenceEvent)
            WITCH_CHECK(HRESULT_FROM_WIN32(GetLastError()));

        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
        LogLine(L"[gfx] 초기화 완료: %s, %ux%u, tearing=%d", m_adapterName.c_str(), m_width, m_height, m_tearingSupported ? 1 : 0);
    }

    void GraphicsDevice::CreateDevice(bool enableDebugLayer)
    {
        UINT factoryFlags = 0;
        if (enableDebugLayer)
        {
            ComPtr<ID3D12Debug> debug;
            if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
            {
                debug->EnableDebugLayer();
                factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
                LogLine(L"[gfx] D3D12 디버그 레이어 켬");
            }
            else
            {
                LogLine(L"[gfx] 디버그 레이어 없음 (그래픽 도구 선택적 기능 미설치) — 끄고 진행");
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
            throw std::runtime_error("No D3D12 (feature level 12_0) hardware adapter found");

        if (enableDebugLayer && SUCCEEDED(m_device.As(&m_infoQueue)))
        {
            if (IsDebuggerPresent())
            {
                m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
                m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
            }
        }

        ComPtr<IDXGIFactory5> f5;
        if (SUCCEEDED(m_factory.As(&f5)))
        {
            BOOL allow = FALSE;
            if (SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))))
                m_tearingSupported = allow == TRUE;
        }
    }

    void GraphicsDevice::CreateSwapChain(HWND hwnd)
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

    void GraphicsDevice::CreateRenderTargets()
    {
        D3D12_CPU_DESCRIPTOR_HANDLE h = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        D3D12_RENDER_TARGET_VIEW_DESC rv{};
        rv.Format = kRenderTargetFormat;
        rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        for (UINT i = 0; i < kFrameCount; ++i)
        {
            WITCH_CHECK(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_backBuffers[i])));
            m_device->CreateRenderTargetView(m_backBuffers[i].Get(), &rv, h);
            h.ptr += m_rtvDescriptorSize;
        }
    }

    void GraphicsDevice::CreateDepthBuffer()
    {
        auto heap = dx::HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        auto desc = dx::Tex2DDesc(kDepthFormat, m_width, m_height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        D3D12_CLEAR_VALUE clear{};
        clear.Format = kDepthFormat;
        clear.DepthStencil.Depth = 1.0f;
        WITCH_CHECK(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&m_depthBuffer)));

        D3D12_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = kDepthFormat;
        dv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        m_device->CreateDepthStencilView(m_depthBuffer.Get(), &dv, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    }

    void GraphicsDevice::Shutdown()
    {
        if (!m_device)
            return;
        WaitForGpu();
        DrainDebugMessages();
        if (m_infoQueue)
            LogLine(L"[gfx] D3D12 디버그 메시지 합계: 오류 %u, 경고 %u", m_debugErrors, m_debugWarnings);
        m_infoQueue.Reset();
        for (UINT i = 0; i < kFrameCount; ++i)
        {
            if (m_uploadBuffers[i] && m_uploadCpu[i])
                m_uploadBuffers[i]->Unmap(0, nullptr);
            m_uploadCpu[i] = nullptr;
        }
        if (m_fenceEvent)
        {
            CloseHandle(m_fenceEvent);
            m_fenceEvent = nullptr;
        }
        m_device.Reset();
    }

    void GraphicsDevice::WaitForGpu()
    {
        if (!m_queue || !m_fence)
            return;
        const UINT64 v = ++m_fenceValue;
        WITCH_CHECK(m_queue->Signal(m_fence.Get(), v));
        if (m_fence->GetCompletedValue() < v)
        {
            WITCH_CHECK(m_fence->SetEventOnCompletion(v, m_fenceEvent));
            WaitForSingleObject(m_fenceEvent, INFINITE);
        }
    }

    void GraphicsDevice::WaitForFrame(UINT frameIndex)
    {
        const UINT64 v = m_frameFenceValues[frameIndex];
        if (v != 0 && m_fence->GetCompletedValue() < v)
        {
            WITCH_CHECK(m_fence->SetEventOnCompletion(v, m_fenceEvent));
            WaitForSingleObject(m_fenceEvent, INFINITE);
        }
    }

    void GraphicsDevice::SignalFrame()
    {
        const UINT64 v = ++m_fenceValue;
        WITCH_CHECK(m_queue->Signal(m_fence.Get(), v));
        m_frameFenceValues[m_frameIndex] = v;
    }

    void GraphicsDevice::Resize(UINT width, UINT height)
    {
        if (width == 0 || height == 0 || (width == m_width && height == m_height))
            return;
        WaitForGpu();
        for (auto& bb : m_backBuffers)
            bb.Reset();
        m_depthBuffer.Reset();

        m_width = width;
        m_height = height;
        WITCH_CHECK(m_swapChain->ResizeBuffers(kFrameCount, m_width, m_height, kBackBufferFormat,
                                               m_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0));
        for (auto& v : m_frameFenceValues)
            v = m_fenceValue;
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
        CreateRenderTargets();
        CreateDepthBuffer();
    }

    ID3D12GraphicsCommandList* GraphicsDevice::BeginFrame(const float clearColorLinear[4])
    {
        WaitForFrame(m_frameIndex);
        m_uploadOffset = 0;

        WITCH_CHECK(m_allocators[m_frameIndex]->Reset());
        WITCH_CHECK(m_commandList->Reset(m_allocators[m_frameIndex].Get(), nullptr));

        auto toRt = dx::Transition(m_backBuffers[m_frameIndex].Get(),
                                   D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_commandList->ResourceBarrier(1, &toRt);

        D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += static_cast<SIZE_T>(m_frameIndex) * m_rtvDescriptorSize;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

        m_commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        m_commandList->ClearRenderTargetView(rtv, clearColorLinear, 0, nullptr);
        m_commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        D3D12_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
        D3D12_RECT sc{ 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
        m_commandList->RSSetViewports(1, &vp);
        m_commandList->RSSetScissorRects(1, &sc);

        m_inFrame = true;
        return m_commandList.Get();
    }

    void GraphicsDevice::EndFrame(bool vsync)
    {
        ID3D12Resource* bb = m_backBuffers[m_frameIndex].Get();
        bool capturing = !m_capturePath.empty();

        if (capturing)
        {
            D3D12_RESOURCE_DESC bbDesc = bb->GetDesc();
            UINT64 total = 0;
            m_device->GetCopyableFootprints(&bbDesc, 0, 1, 0, &m_captureFootprint, nullptr, nullptr, &total);
            if (!m_readback || m_readback->GetDesc().Width < total)
            {
                m_readback.Reset();
                auto heap = dx::HeapProps(D3D12_HEAP_TYPE_READBACK);
                auto desc = dx::BufferDesc(total);
                WITCH_CHECK(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_readback)));
            }

            auto toCopy = dx::Transition(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_commandList->ResourceBarrier(1, &toCopy);

            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = m_readback.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = m_captureFootprint;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = bb;
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.SubresourceIndex = 0;
            m_commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

            auto toPresent = dx::Transition(bb, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
            m_commandList->ResourceBarrier(1, &toPresent);

            m_captureRecordedPath = m_capturePath;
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

        UINT flags = (!vsync && m_tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0;
        WITCH_CHECK(m_swapChain->Present(vsync ? 1 : 0, flags));

        SignalFrame();
        m_inFrame = false;

        if (capturing)
        {
            WaitForGpu();
            WriteCaptureFile();
        }

        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
        DrainDebugMessages();
    }

    void GraphicsDevice::DrainDebugMessages()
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
            const wchar_t* sev = L"INFO";
            switch (msg->Severity)
            {
            case D3D12_MESSAGE_SEVERITY_CORRUPTION: sev = L"CORRUPTION"; ++m_debugErrors; break;
            case D3D12_MESSAGE_SEVERITY_ERROR:      sev = L"ERROR";      ++m_debugErrors; break;
            case D3D12_MESSAGE_SEVERITY_WARNING:    sev = L"WARNING";    ++m_debugWarnings; break;
            default: break;
            }
            if (msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
                LogLine(L"[d3d12 %s] %s", sev, Utf8ToWide(std::string(msg->pDescription, msg->DescriptionByteLength ? msg->DescriptionByteLength - 1 : 0)).c_str());
        }
        m_infoQueue->ClearStoredMessages();
    }

    void GraphicsDevice::WriteCaptureFile()
    {
        m_lastCaptureOk = false;
        const UINT w = m_captureFootprint.Footprint.Width;
        const UINT h = m_captureFootprint.Footprint.Height;
        const UINT pitch = m_captureFootprint.Footprint.RowPitch;

        uint8_t* data = nullptr;
        D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(m_captureFootprint.Offset + static_cast<UINT64>(pitch) * h) };
        if (FAILED(m_readback->Map(0, &readRange, reinterpret_cast<void**>(&data))))
        {
            LogLine(L"[gfx] 캡처 Map 실패");
            return;
        }

        const UINT rowBytes = (w * 3 + 3) & ~3u;
        const UINT imageBytes = rowBytes * h;

        BITMAPFILEHEADER fh{};
        BITMAPINFOHEADER ih{};
        fh.bfType = 0x4D42; // 'BM'
        fh.bfOffBits = sizeof(fh) + sizeof(ih);
        fh.bfSize = fh.bfOffBits + imageBytes;
        ih.biSize = sizeof(ih);
        ih.biWidth = static_cast<LONG>(w);
        ih.biHeight = static_cast<LONG>(h); // 아래에서 위로
        ih.biPlanes = 1;
        ih.biBitCount = 24;
        ih.biCompression = BI_RGB;
        ih.biSizeImage = imageBytes;

        FILE* f = nullptr;
        if (_wfopen_s(&f, m_captureRecordedPath.c_str(), L"wb") != 0 || !f)
        {
            m_readback->Unmap(0, nullptr);
            LogLine(L"[gfx] 캡처 파일 열기 실패: %s", m_captureRecordedPath.c_str());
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
                row[x * 3 + 0] = src[x * 4 + 2]; // B
                row[x * 3 + 1] = src[x * 4 + 1]; // G
                row[x * 3 + 2] = src[x * 4 + 0]; // R
            }
            fwrite(row.data(), 1, rowBytes, f);
        }
        fclose(f);

        D3D12_RANGE noWrite{ 0, 0 };
        m_readback->Unmap(0, &noWrite);
        m_lastCaptureOk = true;
        LogLine(L"[gfx] 캡처 저장: %s (%ux%u)", m_captureRecordedPath.c_str(), w, h);
    }

    GraphicsDevice::UploadAllocation GraphicsDevice::AllocateUpload(UINT64 size, UINT64 alignment)
    {
        UINT64 offset = dx::AlignUp(m_uploadOffset, alignment);
        if (offset + size > kUploadBytesPerFrame)
            throw std::runtime_error("Per-frame upload arena exhausted");
        m_uploadOffset = offset + size;

        UploadAllocation a;
        a.cpu = m_uploadCpu[m_frameIndex] + offset;
        a.gpu = m_uploadBuffers[m_frameIndex]->GetGPUVirtualAddress() + offset;
        return a;
    }

    void GraphicsDevice::ExecuteImmediate(const std::function<void(ID3D12GraphicsCommandList*)>& record)
    {
        WITCH_CHECK(m_immAllocator->Reset());
        WITCH_CHECK(m_immList->Reset(m_immAllocator.Get(), nullptr));
        record(m_immList.Get());
        WITCH_CHECK(m_immList->Close());
        ID3D12CommandList* lists[] = { m_immList.Get() };
        m_queue->ExecuteCommandLists(1, lists);
        WaitForGpu();
    }

    ComPtr<ID3D12Resource> GraphicsDevice::CreateStaticBuffer(const void* data, UINT64 size, D3D12_RESOURCE_STATES finalState)
    {
        ComPtr<ID3D12Resource> buffer;
        auto defaultHeap = dx::HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        auto desc = dx::BufferDesc(size);
        WITCH_CHECK(m_device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&buffer)));

        ComPtr<ID3D12Resource> staging;
        auto uploadHeap = dx::HeapProps(D3D12_HEAP_TYPE_UPLOAD);
        WITCH_CHECK(m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)));

        void* mapped = nullptr;
        D3D12_RANGE noRead{ 0, 0 };
        WITCH_CHECK(staging->Map(0, &noRead, &mapped));
        memcpy(mapped, data, static_cast<size_t>(size));
        staging->Unmap(0, nullptr);

        ExecuteImmediate([&](ID3D12GraphicsCommandList* cl)
        {
            // 버퍼는 COMMON에서 COPY_DEST로 암묵 승격된다.
            cl->CopyBufferRegion(buffer.Get(), 0, staging.Get(), 0, size);
            auto b = dx::Transition(buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
            cl->ResourceBarrier(1, &b);
        });
        return buffer;
    }
}
