// CommandLine.h — 실행 인자 읽기 (예: --capture out.bmp --time 16.5).
#pragma once

#include <string>

namespace witch::CommandLine
{
    bool Has(const wchar_t* name);
    std::wstring Get(const wchar_t* name, const std::wstring& fallback = L"");
    double GetNumber(const wchar_t* name, double fallback);
}
