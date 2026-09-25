#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace net {

class ItchFile {
public:
    ItchFile() = default;
    ~ItchFile();
    ItchFile(const ItchFile&)            = delete;
    ItchFile& operator=(const ItchFile&) = delete;

    [[nodiscard]] std::string open(const char* path, bool populate = true);

    [[nodiscard]] const uint8_t* data() const noexcept { return data_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool is_open() const noexcept { return data_ != nullptr; }

private:
    const uint8_t* data_ = nullptr;
    std::size_t    size_ = 0;
};

}
