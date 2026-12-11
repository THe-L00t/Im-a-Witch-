#include "Common.h"

#include <cstdarg>
#include <cstdio>
#include <iterator>

// 그래픽 라이브러리는 여기서 링크한다 (정적 라이브러리를 쓰는 실행 파일로 전달됨).
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

namespace witch
{
    void CheckHr(HRESULT hr, const char* expr, const char* file, int line)
    {
        if (SUCCEEDED(hr))
            return;
        char buf[1024];
        snprintf(buf, sizeof(buf), "%s failed (HRESULT 0x%08X)\n%s:%d",
                 expr, static_cast<unsigned>(hr), file, line);
        throw HrError(hr, buf);
    }

    std::wstring Utf8ToWide(const std::string& s)
    {
        if (s.empty()) return {};
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
        return out;
    }

    std::string WideToUtf8(const std::wstring& s)
    {
        if (s.empty()) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
        return out;
    }

    std::wstring ExeDirectory()
    {
        wchar_t path[MAX_PATH * 2]{};
        DWORD len = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        std::wstring p(path, len);
        size_t slash = p.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1);
    }

    void LogLine(const wchar_t* fmt, ...)
    {
        wchar_t buf[2048];
        va_list args;
        va_start(args, fmt);
        vswprintf_s(buf, fmt, args);
        va_end(args);

        std::wstring line = buf;
        line += L"\n";
        OutputDebugStringW(line.c_str());

        static FILE* s_file = nullptr;
        static bool s_tried = false;
        if (!s_tried)
        {
            s_tried = true;
            std::wstring path = ExeDirectory() + L"witch_log.txt";
            _wfopen_s(&s_file, path.c_str(), L"wb");
        }
        if (s_file)
        {
            std::string utf8 = WideToUtf8(line);
            fwrite(utf8.data(), 1, utf8.size(), s_file);
            fflush(s_file);
        }
    }
}
