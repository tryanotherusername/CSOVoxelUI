// nar.h - reader for CSO ".nar" archives (Data/*.nar)
//
// Ported from the FileSystem_Nar.dll mirror (cso-cpp-filesystemnar, src/nar_archive.*; findings_x64 section 6) with the
// Win32 file and lock calls replaced by standard C++. Only the table of contents is read by Open; entry bytes are read
// and decoded on demand by Read.
//
// Format: "NAR\0", u32 version 0x01000000, entry data, TOC, u32 (tocSize ^ 0x4076551F), "NAR\0".
// TOC = XOR(16-byte key) -> bzip2 -> blocks {u32 kind, u32 size, u32 aux}; kind 0 = file records
// {u16 len, path, u32 type, offset, storedSize, size, [mtime if aux == 1], crc}.
// Entry types: 0 stored, 1 XOR with a per-path key, 2 XOR + LZSS. The per-path key hashes the path as *signed* chars.
// Paths are lowercase, '/'-separated, with a leading '/' (added when missing) and the archive's top folder
// ("/cstrike/models/v_ak47.mdl"). They are stored as bytes (cp949 for the few non-ASCII names) and returned unchanged.
#ifndef CSOARCHIVE_NAR_H
#define CSOARCHIVE_NAR_H

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace csoarc {

class BinaryFile;

namespace nar {

struct Entry {
    std::string path;     // as stored, with a leading '/'
    uint16_t type = 0;    // 0 stored, 1 XOR, 2 XOR + LZSS
    uint32_t offset = 0;  // absolute file offset of the stored bytes
    uint32_t size = 0;    // extracted size
    uint32_t storedSize = 0;
    uint32_t mtime = 0;   // only present in blocks with aux == 1, else 0
    uint32_t crc = 0;     // CRC of the stored bytes (the game never checks it)
    uint8_t key[16] = {};
};

class Archive {
public:
    Archive();
    ~Archive();
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    // Opens the file (UTF-8 path) and reads its table of contents. On failure returns false and sets Error().
    bool Open(const std::string& path);
    void Close();
    bool IsOpen() const;

    const std::string& Path() const { return path_; }
    const std::string& Error() const { return error_; }
    const std::vector<Entry>& Entries() const { return entries_; }

    // Exact stored path (leading '/', case as stored); the first record of a path wins. nullptr if absent.
    const Entry* Find(const std::string& path) const;

    // Reads and decodes one entry (entry.size bytes). Thread safe. false on a read or decode error.
    bool Read(const Entry& entry, std::vector<uint8_t>& out) const;

private:
    bool ParseToc(uint64_t fileSize);
    std::unique_ptr<BinaryFile> file_;
    std::string path_;
    std::string error_;
    std::vector<Entry> entries_;
    std::unordered_map<std::string, size_t> index_;
};

// The per-path key (inlined in nar_ReadFileRecords): h = c ^ (1000003 * h) over *signed* chars,
// key[0] = 109 * (h ^ (uint8)len) + 57, key[i] = 109 * key[i - 1] + 57.
void MakeKey(const std::string& storedPath, uint8_t key[16]);
// nar_XorLzssDecode: returns the decoded byte count, 0 on error (bounds-checked here; the DLL is not).
uint32_t XorLzssDecode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, const uint8_t key[16]);

}  // namespace nar
}  // namespace csoarc

#endif
