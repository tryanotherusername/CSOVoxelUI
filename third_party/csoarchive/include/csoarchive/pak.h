// pak.h - reader for CSO ".pak" packages (Data/Packer/*.pak, Lambda::Package in FileSystem_Nar.dll)
//
// Ported from the FileSystem_Nar.dll mirror (cso-cpp-filesystemnar, src/pak_archive.*; findings_x64 section 7) with the
// Win32 file calls replaced by standard C++ and SNOW 2.0 by an own portable implementation. Open reads the header and the
// index only; entry bytes are read and decoded on demand by Read.
//
//   * header offset and index gap come from sums of the UTF-16 code units of the package *file name* (e.g. "kr_00000.pak")
//   * header {u32 check, u8 version 2, u32 count} and index are SNOW 2.0 encrypted with keys derived from the file name and
//     the passphrase; key words are built from *signed* chars
//   * record {u32 nameLen, char16 name[], u32 check, type, offset (KiB from the data base), realSize, packedSize,
//     u8 baseKey[16], [160 more bytes when type & 0x10]}, check = sum of the fields
//   * entry stream: type & 4 -> first 1 KiB encrypted, type & 2 -> whole stream encrypted, type & 1 -> zlib
//     (retail entries are type 6 or 7)
// Entry names are UTF-16 in the file; Entry::name is UTF-8. Retail names start with "lstrike/" and are mostly lowercase
// (the game's lookup lowercases them, see game_archives.h).
#ifndef CSOARCHIVE_PAK_H
#define CSOARCHIVE_PAK_H

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace csoarc {

class BinaryFile;

namespace pak {

enum EntryType : uint32_t { kCompressed = 1, kEncrypted = 2, kEncryptedPrefix = 4, kExtended = 0x10 };

struct Entry {
    std::u16string path16;  // as stored (the per-entry key is derived from it)
    std::string name;       // UTF-8 of path16
    uint32_t check = 0;
    uint32_t type = 0;
    uint32_t offset = 0;  // KiB, relative to the data base
    uint32_t realSize = 0;
    uint32_t packedSize = 0;
    uint8_t baseKey[16] = {};
    bool extended = false;
    uint8_t ext40[16] = {};
    uint8_t ext56[128] = {};
    uint8_t ext184[16] = {};
};

// Error codes (Lambda::PackageException codes of the DLL where one exists)
enum Error : int {
    kOk = 0,
    kOpenFile = 2,
    kHeaderChecksum = 5,
    kHeaderVersion = 6,
    kRecordChecksum = 7,
    kDuplicateEntry = 8,
    kEntryCount = 9,
    kInflate = 10,
    kRead = 11,  // reader-only: short read of an entry window
};

class Package {
public:
    Package();
    ~Package();
    Package(const Package&) = delete;
    Package& operator=(const Package&) = delete;

    // Opens a package (UTF-8 path). The keys depend on the file name part of the path, which must be the original name.
    bool Open(const std::string& path);
    void Close();
    bool IsOpen() const;

    const std::string& Path() const { return path_; }
    int ErrorCode() const { return errorCode_; }
    std::string ErrorText() const;
    const std::vector<Entry>& Entries() const { return entries_; }
    uint32_t DataBase() const { return dataBase_; }

    // Exact stored name (UTF-8, case as stored). nullptr if absent.
    const Entry* Find(const std::string& name) const;

    // Reads and decodes one entry (realSize bytes). Thread safe. false on a read or decode error.
    bool Read(const Entry& entry, std::vector<uint8_t>& out) const;

private:
    bool Parse(uint64_t fileSize, const std::u16string& fileName);
    std::unique_ptr<BinaryFile> file_;
    std::string path_;
    int errorCode_ = kOk;
    std::vector<Entry> entries_;
    std::unordered_map<std::string, size_t> index_;
    uint32_t dataBase_ = 0;
};

// Package passphrase (UTF-16) used by the game's LoadPakDir
extern const char16_t kPassphrase[];

std::string Utf16ToUtf8(const std::u16string& s);
std::u16string Utf8ToUtf16(const std::string& s);

}  // namespace pak
}  // namespace csoarc

#endif
