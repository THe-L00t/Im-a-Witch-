#include "Texture.h"

#include <wincodec.h>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "windowscodecs.lib")

using namespace DirectX;

namespace witch
{
    namespace
    {
        // sRGB 8비트 ↔ 선형. 표를 한 번 만들어 둔다.
        struct SrgbTable
        {
            float toLinear[256];
            SrgbTable()
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float c = float(i) / 255.0f;
                    toLinear[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
                }
            }
        };
        const SrgbTable& Table() { static const SrgbTable t; return t; }

        uint8_t LinearToSrgb8(float v)
        {
            v = std::clamp(v, 0.0f, 1.0f);
            const float s = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
            return static_cast<uint8_t>(s * 255.0f + 0.5f);
        }

        bool FileExists(const std::wstring& path)
        {
            const DWORD a = GetFileAttributesW(path.c_str());
            return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
        }
    }

    TextureData LoadTextureFile(const std::wstring& path)
    {
        // COM은 이 스레드에서 한 번만 열면 된다. 이미 다른 방식으로 열려 있어도 WIC는 쓸 수 있다.
        static const HRESULT comInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        (void)comInit;

        ComPtr<IWICImagingFactory> factory;
        WITCH_CHECK(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));

        ComPtr<IWICBitmapDecoder> decoder;
        HRESULT hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
        if (FAILED(hr))
            throw HrError(hr, "Cannot open texture file: " + WideToUtf8(path));

        ComPtr<IWICBitmapFrameDecode> frame;
        WITCH_CHECK(decoder->GetFrame(0, &frame));
        ComPtr<IWICFormatConverter> converter;
        WITCH_CHECK(factory->CreateFormatConverter(&converter));
        WITCH_CHECK(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                          WICBitmapPaletteTypeCustom));

        TextureData t;
        UINT w = 0, h = 0;
        WITCH_CHECK(converter->GetSize(&w, &h));
        t.width = w;
        t.height = h;
        t.rgba.resize(size_t(w) * h * 4);
        WITCH_CHECK(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(t.rgba.size()), t.rgba.data()));
        return t;
    }

    TextureData Downsample(const TextureData& src)
    {
        TextureData dst;
        dst.srgb = src.srgb;
        dst.width = std::max(1u, src.width / 2);
        dst.height = std::max(1u, src.height / 2);
        dst.rgba.resize(size_t(dst.width) * dst.height * 4);
        const SrgbTable& table = Table();
        for (uint32_t y = 0; y < dst.height; ++y)
        {
            const uint32_t y0 = std::min(y * 2, src.height - 1), y1 = std::min(y * 2 + 1, src.height - 1);
            for (uint32_t x = 0; x < dst.width; ++x)
            {
                const uint32_t x0 = std::min(x * 2, src.width - 1), x1 = std::min(x * 2 + 1, src.width - 1);
                const uint8_t* p[4] = { &src.rgba[(size_t(y0) * src.width + x0) * 4], &src.rgba[(size_t(y0) * src.width + x1) * 4],
                                        &src.rgba[(size_t(y1) * src.width + x0) * 4], &src.rgba[(size_t(y1) * src.width + x1) * 4] };
                uint8_t* out = &dst.rgba[(size_t(y) * dst.width + x) * 4];
                for (int c = 0; c < 4; ++c)
                {
                    if (src.srgb && c < 3)
                        out[c] = LinearToSrgb8(0.25f * (table.toLinear[p[0][c]] + table.toLinear[p[1][c]] + table.toLinear[p[2][c]] + table.toLinear[p[3][c]]));
                    else
                        out[c] = static_cast<uint8_t>((p[0][c] + p[1][c] + p[2][c] + p[3][c] + 2) / 4);
                }
            }
        }
        return dst;
    }

    XMFLOAT3 AverageColorLinear(const TextureData& t, const XMFLOAT4& r)
    {
        if (t.width == 0 || t.height == 0)
            return { 1, 1, 1 };
        const uint32_t x0 = std::min(uint32_t(std::max(r.x, 0.0f) * t.width), t.width - 1), x1 = std::clamp(uint32_t(r.z * t.width + 0.5f), x0 + 1, t.width);
        const uint32_t y0 = std::min(uint32_t(std::max(r.y, 0.0f) * t.height), t.height - 1), y1 = std::clamp(uint32_t(r.w * t.height + 0.5f), y0 + 1, t.height);
        const SrgbTable& table = Table();
        double sum[3] = { 0, 0, 0 };
        for (uint32_t y = y0; y < y1; ++y)
            for (uint32_t x = x0; x < x1; ++x)
            {
                const uint8_t* p = &t.rgba[(size_t(y) * t.width + x) * 4];
                for (int c = 0; c < 3; ++c)
                    sum[c] += t.srgb ? table.toLinear[p[c]] : p[c] / 255.0;
            }
        const double n = double(x1 - x0) * double(y1 - y0);
        return { float(sum[0] / n), float(sum[1] / n), float(sum[2] / n) };
    }

    std::wstring AssetPath(const std::wstring& relative)
    {
        std::wstring dir = ExeDirectory();
        for (int up = 0; up < 5; ++up)
        {
            const std::wstring candidate = dir + L"Assets\\" + relative;
            if (FileExists(candidate))
                return candidate;
            dir += L"..\\";
        }
        return ExeDirectory() + L"Assets\\" + relative;   // 못 찾으면 기본 자리를 돌려준다 (읽는 쪽이 오류를 낸다)
    }

    std::wstring AssetDirectory(const std::wstring& relative)
    {
        std::wstring dir = ExeDirectory();
        for (int up = 0; up < 5; ++up)
        {
            const std::wstring candidate = dir + L"Assets\\" + relative;
            const DWORD a = GetFileAttributesW(candidate.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY))
                return candidate + L"\\";
            dir += L"..\\";
        }
        return {};
    }
}
