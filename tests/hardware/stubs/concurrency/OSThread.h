#pragma once
#include <atomic>
namespace concurrency {
struct InterruptableDelay {
    std::atomic<unsigned> interruptions{0};
    void interrupt() { ++interruptions; }
};
inline InterruptableDelay mainDelay;
}
