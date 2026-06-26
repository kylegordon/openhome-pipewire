#pragma once

#include <algorithm>
#include <cstdint>

inline void SwapEndian(uint8_t* aData, uint32_t aLen, uint32_t aSampleBytes)
{
    if (aSampleBytes <= 1) {
        return;
    }
    for (uint32_t i = 0; i + aSampleBytes <= aLen; i += aSampleBytes) {
        std::reverse(aData + i, aData + i + aSampleBytes);
    }
}
