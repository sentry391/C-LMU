#pragma once
// C-LMU reader for the named-object synchronization protocol.
// Open existing objects only; never create/reset the game's lock.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <optional>
#include <utility>
#define LMU_SHARED_MEMORY_HOLD_EVENT "LMU_Data_HoldEvent"
#define LMU_SHARED_MEMORY_DATA_EVENT "LMU_Data_DataEvent"

namespace clmu::native {
class Handle {
    HANDLE h_ = nullptr;
public:
    explicit Handle(HANDLE h = nullptr) : h_(h) {}
    ~Handle() { if (h_) CloseHandle(h_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : h_(std::exchange(other.h_, nullptr)) {}
    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
};
}

class SharedMemoryUpdateWaiter {
    clmu::native::Handle hold_, data_;
    bool awaitingData_ = false;
    SharedMemoryUpdateWaiter(clmu::native::Handle hold, clmu::native::Handle data)
        : hold_(std::move(hold)), data_(std::move(data)) {}
public:
    SharedMemoryUpdateWaiter(SharedMemoryUpdateWaiter&&) noexcept = default;
    static std::optional<SharedMemoryUpdateWaiter> MakeSharedMemoryUpdateWaiter() {
        clmu::native::Handle hold(OpenEventA(SYNCHRONIZE, FALSE, LMU_SHARED_MEMORY_HOLD_EVENT));
        clmu::native::Handle data(OpenEventA(SYNCHRONIZE, FALSE, LMU_SHARED_MEMORY_DATA_EVENT));
        if (!hold || !data) return std::nullopt;
        return SharedMemoryUpdateWaiter(std::move(hold), std::move(data));
    }
    bool WaitForNextFrame(DWORD timeout) {
        // Preserve a partially observed sequence across nonblocking polls.
        if (!awaitingData_) {
            if (WaitForSingleObject(hold_.get(), timeout) != WAIT_OBJECT_0) return false;
            awaitingData_ = true;
        }
        const DWORD result = WaitForSingleObject(data_.get(), timeout);
        if (result != WAIT_TIMEOUT) awaitingData_ = false;
        return result == WAIT_OBJECT_0;
    }
};

class SharedMemoryLock {
    struct LockWords { volatile LONG waiters; volatile LONG busy; };
    clmu::native::Handle mapping_, wake_;
    LockWords* words_ = nullptr;
    SharedMemoryLock(clmu::native::Handle mapping, clmu::native::Handle wake, LockWords* words)
        : mapping_(std::move(mapping)), wake_(std::move(wake)), words_(words) {}
public:
    ~SharedMemoryLock() { if (words_) UnmapViewOfFile(words_); }
    SharedMemoryLock(SharedMemoryLock&& other) noexcept
        : mapping_(std::move(other.mapping_)), wake_(std::move(other.wake_)),
          words_(std::exchange(other.words_, nullptr)) {}
    static std::optional<SharedMemoryLock> MakeSharedMemoryLock() {
        clmu::native::Handle mapping(OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, "LMU_SharedMemoryLockData"));
        clmu::native::Handle wake(OpenEventA(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, "LMU_SharedMemoryLockEvent"));
        if (!mapping || !wake) return std::nullopt;
        auto* words = static_cast<LockWords*>(MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(LockWords)));
        if (!words) return std::nullopt;
        return SharedMemoryLock(std::move(mapping), std::move(wake), words);
    }
    bool TryLockSpin(std::uint32_t attempts = 1000) {
        for (std::uint32_t i = 0; i < attempts; ++i) {
            if (InterlockedCompareExchange(&words_->busy, 1, 0) == 0) return true;
            YieldProcessor();
        }
        return false;
    }
    bool Lock(DWORD timeout = 100) {
        if (TryLockSpin()) return true;
        const ULONGLONG started = GetTickCount64();
        InterlockedIncrement(&words_->waiters);
        bool locked = false;
        for (;;) {
            if (TryLockSpin(1)) { locked = true; break; }
            const ULONGLONG elapsed = GetTickCount64() - started;
            if (elapsed >= timeout) break;
            if (WaitForSingleObject(wake_.get(), static_cast<DWORD>(timeout - elapsed)) != WAIT_OBJECT_0) break;
        }
        InterlockedDecrement(&words_->waiters);
        return locked;
    }
    void Unlock() {
        InterlockedExchange(&words_->busy, 0);
        if (InterlockedCompareExchange(&words_->waiters, 0, 0) > 0) SetEvent(wake_.get());
    }
};
