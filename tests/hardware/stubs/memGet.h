#pragma once
#include <cstdint>
struct MemGet {
    uint32_t getFreeHeap() const { return UINT32_MAX; }
    uint32_t getHeapSize() const { return UINT32_MAX; }
    uint32_t getMinFreeHeap() const { return UINT32_MAX; }
};
inline MemGet memGet;
