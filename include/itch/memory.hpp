#pragma once

#include <cstddef>
#include <utility>

namespace itch {

class LargeBuffer {
public:
    LargeBuffer() noexcept = default;
    explicit LargeBuffer(std::size_t bytes, bool prefault = true);
    ~LargeBuffer();

    LargeBuffer(LargeBuffer&& o) noexcept
        : ptr_(std::exchange(o.ptr_, nullptr)), bytes_(std::exchange(o.bytes_, 0)) {}
    LargeBuffer& operator=(LargeBuffer&& o) noexcept {
        if (this != &o) {
            release();
            ptr_   = std::exchange(o.ptr_, nullptr);
            bytes_ = std::exchange(o.bytes_, 0);
        }
        return *this;
    }
    LargeBuffer(const LargeBuffer&)            = delete;
    LargeBuffer& operator=(const LargeBuffer&) = delete;

    [[nodiscard]] void* data() const noexcept { return ptr_; }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_; }

    template <class T>
    [[nodiscard]] T* as() const noexcept { return static_cast<T*>(ptr_); }

private:
    void release() noexcept;

    void*       ptr_   = nullptr;
    std::size_t bytes_ = 0;
};

}
