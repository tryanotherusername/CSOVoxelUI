// binary_file.h - a read-only file with thread-safe positional reads (standard C++ only).
// The file is only held open during a read: an install can have more archives than the C runtime has
// streams (512 with MSVC), and all of them stay mounted.
#ifndef CSOARCHIVE_BINARY_FILE_H
#define CSOARCHIVE_BINARY_FILE_H

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace csoarc {

class BinaryFile {
public:
    // path is UTF-8 (wide API on Windows through std::filesystem)
    bool Open(const std::string& path);
    bool IsOpen() const { return open_; }
    uint64_t Size() const { return size_; }
    // reads up to n bytes at offset; returns the count read (short at the end of the file)
    size_t ReadAt(uint64_t offset, void* dst, size_t n) const;

private:
    std::filesystem::path path_;
    uint64_t size_ = 0;
    bool open_ = false;
};

// file name part of a UTF-8 path, UTF-8
std::string FileNameOf(const std::string& utf8Path);

}  // namespace csoarc

#endif
