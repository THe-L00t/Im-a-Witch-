// Common.h — 엔진 공통 include, ComPtr 별칭, HRESULT 검사, 로그.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <wrl/client.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <stdexcept>

namespace witch
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    // HRESULT 실패를 담는 예외. what()은 UTF-8.
    class HrError : public std::runtime_error
    {
    public:
        HrError(HRESULT hr, const std::string& what) : std::runtime_error(what), m_hr(hr) {}
        HRESULT Code() const { return m_hr; }
    private:
        HRESULT m_hr;
    };

    void CheckHr(HRESULT hr, const char* expr, const char* file, int line);

    // 디버거 출력 + 실행 파일 옆 witch_log.txt (UTF-8).
    void LogLine(const wchar_t* fmt, ...);

    std::wstring ExeDirectory();
    std::wstring Utf8ToWide(const std::string& s);
    std::string  WideToUtf8(const std::wstring& s);
}

#define WITCH_CHECK(expr) ::witch::CheckHr((expr), #expr, __FILE__, __LINE__)
