#include "CommandLine.h"
#include "Common.h"

#include <shellapi.h>
#include <cwchar>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace witch::CommandLine
{
    namespace
    {
        const std::vector<std::wstring>& Args()
        {
            static std::vector<std::wstring> s_args = []
            {
                std::vector<std::wstring> out;
                int argc = 0;
                LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
                if (argv)
                {
                    for (int i = 1; i < argc; ++i)
                        out.emplace_back(argv[i]);
                    LocalFree(argv);
                }
                return out;
            }();
            return s_args;
        }
    }

    bool Has(const wchar_t* name)
    {
        for (const auto& a : Args())
            if (a == name) return true;
        return false;
    }

    std::wstring Get(const wchar_t* name, const std::wstring& fallback)
    {
        const auto& args = Args();
        for (size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i] == name) return args[i + 1];
        return fallback;
    }

    double GetNumber(const wchar_t* name, double fallback)
    {
        std::wstring v = Get(name);
        if (v.empty()) return fallback;
        wchar_t* end = nullptr;
        double d = std::wcstod(v.c_str(), &end);
        return end == v.c_str() ? fallback : d;
    }
}
