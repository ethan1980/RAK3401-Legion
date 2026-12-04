#pragma once
#include <atomic>
#include <cstdint>
namespace Time {
inline std::atomic<uint32_t> now{0};
inline uint32_t getMillis() { return now.load(); }
inline uint32_t getUptimeSecs() { return now.load() / 1000; }
inline uint64_t getMicrosMonotonic() { return uint64_t(now.load()) * 1000; }
}
