// binary_file.cpp - see binary_file.h
#include "binary_file.h"

#include <fstream>
#include <system_error>

namespace csoarc {

namespace fs = std::filesystem;

bool BinaryFile::Open(const std::string& path) {
    path_ = fs::u8path(path);
    std::error_code ec;
    const auto size = fs::file_size(path_, ec);
    if (ec || !std::ifstream(path_, std::ios::in | std::ios::binary).is_open()) return open_ = false;
    size_ = static_cast<uint64_t>(size);
    return open_ = true;
}

size_t BinaryFile::ReadAt(uint64_t offset, void* dst, size_t n) const {
    if (!open_ || n == 0 || offset >= size_) return 0;
    std::ifstream stream(path_, std::ios::in | std::ios::binary);
    if (!stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg)) return 0;
    stream.read(static_cast<char*>(dst), static_cast<std::streamsize>(n));
    return static_cast<size_t>(stream.gcount());
}

std::string FileNameOf(const std::string& utf8Path) {
    return fs::u8path(utf8Path).filename().u8string();
}

}  // namespace csoarc
