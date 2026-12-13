// Texture.h — 텍스처 데이터: 그림 파일 읽기, 밉 만들기.
//
// 기획안 10장·모델링 규칙 3.1의 전제: 에셋은 텍스처(아틀라스)를 가진다. 식물의 잎맥·가장자리 색·무늬처럼
// 종을 가르는 세부는 텍스처에 그려지고, UV가 아틀라스의 제 타일을 가리킨다.
// 엔진에서의 색 = 재질 기본색 × 정점색 × 텍스처 (Mesh.hlsl). 텍스처에는 고유색만 담는다 (그늘·AO는 렌더러가 계산).
//
// 읽기는 Windows Imaging Component로 한다 (PNG·JPG·BMP·TIFF 등. 외부 라이브러리 없음).
#pragma once

#include "../Core/Common.h"

namespace witch
{
    struct TextureData
    {
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> rgba;   // RGBA 8비트, 위 줄부터. 크기 = width × height × 4
        bool srgb = true;            // 색 텍스처 = true: GPU가 선형으로 풀어 읽는다. 값 그대로 쓰는 자료(마스크 등) = false
    };

    // 그림 파일을 읽는다. 실패하면 예외를 던진다 (파일 없음, 알 수 없는 형식).
    TextureData LoadTextureFile(const std::wstring& path);

    // 한 단계 작은 밉 (가로·세로 절반, 2×2 평균). 색 텍스처는 선형 공간에서 평균한다 (sRGB 값을 그대로 평균하면 어두워진다).
    TextureData Downsample(const TextureData& src);

    // 평균색 (선형). 재질이 주변에 되비치는 색(bounceColor)을 정할 때 쓴다. uvRect = (u0, v0, u1, v1): 아틀라스의 한 타일만 잴 때.
    DirectX::XMFLOAT3 AverageColorLinear(const TextureData& texture, const DirectX::XMFLOAT4& uvRect = { 0, 0, 1, 1 });

    // 에셋 파일의 전체 경로. 실행 파일 옆의 Assets\, 없으면 위 폴더들의 Assets\를 찾는다 (개발 중에는 저장소 루트의 Assets\).
    std::wstring AssetPath(const std::wstring& relative);
    // 에셋 폴더의 전체 경로 (끝에 \\ 가 붙는다). 같은 순서로 찾고, 없으면 빈 문자열.
    std::wstring AssetDirectory(const std::wstring& relative);
}
