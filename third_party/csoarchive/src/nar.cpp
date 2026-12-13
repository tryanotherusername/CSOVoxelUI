// nar.cpp - CSO NAR reader, see nar.h. Function names/addresses in comments are FileSystem_Nar.dll (x64 KR).
#include "csoarchive/nar.h"

#include <cstring>

#include "binary_file.h"
#include "bzlib.h"

namespace csoarc {
namespace nar {

namespace {

// nar_xor_key @0x18012F460
const uint8_t kXorKey[16] = {0x19, 0x5B, 0x7B, 0x2C, 0x65, 0x5E, 0x79, 0x25, 0x6E, 0x4B, 0x07, 0x21, 0x62, 0x7F, 0x00, 0x29};
const uint32_t kSignature = 0x0052414E;  // "NAR\0"
const uint32_t kVersion = 0x01000000;
const uint32_t kTailXor = 0x4076551F;

const char kErrRead[] = "Error reading nar file.";
const char kErrNotNar[] = "Not a nar file";
const char kErrVersion[] = "Version mismatch";
const char kErrOpen[] = "File open failure";
const char kErrStream[] = "Invalid data stream";

uint32_t LoadU32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// Sequential reader over the decompressed TOC; a short read is an error like the DLL's ReadExact (throws "Error reading")
struct Cursor {
    const uint8_t* p;
    size_t n, pos = 0;
    bool ok = true;
    bool Bytes(void* dst, size_t k) {
        if (!ok || n - pos < k) return ok = false;
        std::memcpy(dst, p + pos, k);
        pos += k;
        return true;
    }
    uint32_t U32() {
        uint8_t b[4] = {};
        Bytes(b, 4);
        return LoadU32(b);
    }
    uint16_t U16() {
        uint8_t b[2] = {};
        Bytes(b, 2);
        return static_cast<uint16_t>(b[0] | (b[1] << 8));
    }
    void Skip(size_t k) {  // sub_1800048B8: skips what is there, no error
        pos += (n - pos < k) ? n - pos : k;
    }
};

// TOC: XOR with kXorKey (Decryptor, dword XOR = byte XOR with key[i % 16]) then bzip2 (Decompressor)
bool DecodeToc(std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    for (size_t i = 0; i < in.size(); ++i) in[i] ^= kXorKey[i % 16];
    bz_stream s;
    std::memset(&s, 0, sizeof s);
    if (BZ2_bzDecompressInit(&s, 0, 0) != BZ_OK) return false;
    s.next_in = reinterpret_cast<char*>(in.data());
    s.avail_in = static_cast<unsigned>(in.size());
    out.clear();
    uint8_t buf[0x10000];
    int rc = BZ_OK;
    do {
        s.next_out = reinterpret_cast<char*>(buf);
        s.avail_out = sizeof buf;
        rc = BZ2_bzDecompress(&s);
        out.insert(out.end(), buf, buf + (sizeof buf - s.avail_out));
    } while (rc == BZ_OK && (s.avail_in != 0 || s.avail_out == 0));
    BZ2_bzDecompressEnd(&s);
    // The DLL stops at the stream end or when its input runs out; what it has decoded until then is used.
    return rc == BZ_OK || rc == BZ_STREAM_END;
}

}  // namespace

void MakeKey(const std::string& path, uint8_t key[16]) {
    int32_t h = 0;
    for (size_t i = 0; i < path.size(); ++i)
        h = static_cast<int32_t>(static_cast<signed char>(path[i])) ^ static_cast<int32_t>(1000003u * static_cast<uint32_t>(h));
    key[0] = static_cast<uint8_t>(109 * (h ^ static_cast<uint8_t>(path.size())) + 57);
    for (int i = 1; i < 16; ++i) key[i] = static_cast<uint8_t>(109 * key[i - 1] + 57);
}

// nar_XorLzssDecode 0x180074A20. Opcode byte c (XORed with the key stream like every input byte):
// c < 0x20 -> c + 1 literal bytes; else length = c >> 5 (7: + next byte), distance = (c & 0x1F) << 8 | next byte,
// copy length + 2 bytes from output - distance - 1. Ends when the output is full or the input is consumed.
uint32_t XorLzssDecode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, const uint8_t key[16]) {
    size_t ip = 0, op = 0;
    uint32_t k = 0;
    auto next = [&](uint32_t& v) -> bool {
        if (ip >= srcLen) return false;
        v = src[ip++] ^ key[k++ % 16];
        return true;
    };
    for (;;) {
        uint32_t c;
        if (!next(c)) return 0;
        if (c < 0x20) {
            uint32_t n = c + 1;
            if (op + n > dstCap) return 0;
            while (n--) {
                uint32_t v;
                if (!next(v)) return 0;
                dst[op++] = static_cast<uint8_t>(v);
            }
        } else {
            uint32_t len = c >> 5, lo;
            if (len == 7) {
                uint32_t extra;
                if (!next(extra)) return 0;
                len = extra + 7;
            }
            if (!next(lo)) return 0;
            const size_t back = ((c & 0x1F) << 8) + lo + 1;
            if (op + len + 2 > dstCap || back > op) return 0;
            for (size_t i = 0, from = op - back; i < len + 2; ++i) dst[op++] = dst[from + i];
        }
        if (op >= dstCap || ip >= srcLen) return static_cast<uint32_t>(op);
    }
}

Archive::Archive() = default;
Archive::~Archive() = default;

bool Archive::IsOpen() const {
    return file_ != nullptr;
}

void Archive::Close() {
    file_.reset();
    entries_.clear();
    index_.clear();
}

bool Archive::Open(const std::string& path) {  // sub_18006EA40
    Close();
    path_ = path;
    error_.clear();
    auto f = std::make_unique<BinaryFile>();
    if (!f->Open(path)) {
        error_ = kErrOpen;
        return false;
    }
    file_ = std::move(f);
    if (!ParseToc(file_->Size())) {
        Close();
        if (error_.empty()) error_ = kErrRead;
        return false;
    }
    return true;
}

bool Archive::ParseToc(uint64_t fileSize) {  // nar_OpenArchive_ParseToc 0x18006EB50
    uint8_t head[8] = {}, tail[8] = {};
    if (file_->ReadAt(0, head, 8) < 4 || LoadU32(head) != kSignature) {
        error_ = kErrNotNar;
        return false;
    }
    if (LoadU32(head + 4) != kVersion) {
        error_ = kErrVersion;
        return false;
    }
    if (fileSize < 16 || file_->ReadAt(fileSize - 8, tail, 8) != 8 || LoadU32(tail + 4) != kSignature) return false;
    const uint32_t tocSize = LoadU32(tail) ^ kTailXor;
    if (uint64_t(tocSize) + 8 > fileSize) return false;
    // the DLL reads from fileSize - tocSize - 8 to the end of the file; bzip2 stops at its stream end
    const uint64_t tocStart = fileSize - tocSize - 8;
    std::vector<uint8_t> raw(static_cast<size_t>(fileSize - tocStart)), toc;
    if (file_->ReadAt(tocStart, raw.data(), raw.size()) != raw.size()) return false;
    if (!DecodeToc(raw, toc)) {
        error_ = kErrStream;
        return false;
    }

    Cursor c{toc.data(), toc.size()};
    const uint32_t count = c.U32();
    for (uint32_t i = 0; i < count && c.ok; ++i) {
        const uint32_t kind = c.U32(), size = c.U32(), aux = c.U32();
        if (!c.ok) break;
        if (kind == 0) {  // nar_ReadFileRecords 0x18006F230
            if (aux > 1) {
                c.Skip(size);
                continue;
            }
            const uint32_t n = c.U32();
            for (uint32_t r = 0; r < n && c.ok; ++r) {
                const uint16_t len = c.U16();
                std::string p(len, '\0');
                if (len) c.Bytes(&p[0], len);
                if (!c.ok) break;
                if (p.empty()) {
                    error_ = kErrStream;
                    return false;
                }
                Entry e;
                e.type = static_cast<uint16_t>(c.U32());
                e.offset = c.U32();
                e.storedSize = c.U32();
                e.size = c.U32();
                if (aux == 1) e.mtime = c.U32();
                e.crc = c.U32();
                MakeKey(p, e.key);  // the key is made from the path before the '/' is added
                if (p[0] != '/') p.insert(p.begin(), '/');
                e.path = std::move(p);
                entries_.push_back(std::move(e));
            }
        } else if (kind == 1) {  // nar_ReadFolderRecords 0x18006FDB0: patch information, not needed here
            if (aux != 0) {
                c.Skip(size);
                continue;
            }
            c.U32();  // pre-patch crc
            c.U32();  // post-patch crc
            const int32_t n = static_cast<int32_t>(c.U32());
            for (int32_t r = 0; r < n && c.ok; ++r) c.Skip(c.U16());
        } else {
            c.Skip(size);
        }
    }
    if (!c.ok) {
        error_ = kErrRead;
        return false;
    }
    index_.reserve(entries_.size());
    for (size_t i = 0; i < entries_.size(); ++i) index_.emplace(entries_[i].path, i);  // first record wins
    return true;
}

const Entry* Archive::Find(const std::string& path) const {
    auto it = index_.find(path);
    return it == index_.end() ? nullptr : &entries_[it->second];
}

bool Archive::Read(const Entry& e, std::vector<uint8_t>& out) const {  // nar_Entry_ReadExtract 0x18006D980
    if (!file_) return false;
    std::vector<uint8_t> buf(e.storedSize);
    if (e.storedSize && file_->ReadAt(e.offset, buf.data(), buf.size()) != buf.size()) return false;
    out.assign(e.size, 0);
    switch (e.type) {
        case 0:
            std::memcpy(out.data(), buf.data(), e.size < e.storedSize ? e.size : e.storedSize);
            return true;
        case 1: {
            const size_t n = e.size < e.storedSize ? e.size : e.storedSize;
            for (size_t i = 0; i < n; ++i) out[i] = buf[i] ^ e.key[i % 16];
            return true;
        }
        case 2:
            return XorLzssDecode(buf.data(), buf.size(), out.data(), out.size(), e.key) != 0;
        default:
            return false;
    }
}

}  // namespace nar
}  // namespace csoarc
