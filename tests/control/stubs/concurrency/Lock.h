#pragma once
#include <mutex>
#include <cstdint>
namespace concurrency
{
class Lock {
    std::mutex mutex;
  public:
    void lock() { mutex.lock(); }
    bool lock(uint32_t timeout) {
        if (!timeout)
            return mutex.try_lock();
        mutex.lock();
        return true;
    }
    void unlock() { mutex.unlock(); }
};
}
