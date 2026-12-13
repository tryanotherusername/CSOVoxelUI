// pak.cpp - CSO package reader, see pak.h. Function names/addresses in comments are FileSystem_Nar.dll (x64 KR).
#include "csoarchive/pak.h"

#include <cstring>

#include "binary_file.h"
#include "snow2.h"
#include "zlib.h"  // externals/zlib 1.2.11 (the DLL embeds this version), built with Z_PREFIX

namespace csoarc {
namespace pak {

const char16_t kPassphrase[] = u"CqeLFV@*0IfewH(";

namespace {

const uint32_t kMaxNameChars = 0x4000;  // dword_180164A14

// ---- key derivations (128 bytes each; only the first 16 key the cipher) ----
uint32_t HeaderOffset(const std::u16string& fileName) {  // sub_1800EF0B0
    uint32_t sum = 0;
    for (char16_t c : fileName) sum += c;
    return sum % 0x138u + 30;
}
uint32_t IndexGap(const std::u16string& fileName) {  // sub_1800EEF60
    uint32_t sum = 0;
    for (char16_t c : fileName) sum += static_cast<uint32_t>(c) * 3u;
    return sum % 0xD4u + 33;
}
void HeaderKey(const std::u16string& fileName, const std::u16string& pass, uint8_t out[128]) {  // Pkn_DeriveKey 0x1800EEA90
    const std::u16string s = fileName + pass;
    const uint32_t n = static_cast<uint32_t>(s.size());
    for (uint32_t i = 0; i < 128; ++i) out[i] = static_cast<uint8_t>(static_cast<uint8_t>(s[i % n]) + i);
}
void IndexKey(const std::u16string& fileName, const std::u16string& pass, uint8_t out[128]) {  // sub_1800EECE0
    const std::u16string s = fileName + pass;
    const uint32_t n = static_cast<uint32_t>(s.size());
    for (uint32_t i = 0; i < 128; ++i) {
        const int mul = static_cast<int>(i % 3u) + 2;
        const int ch = static_cast<signed char>(static_cast<uint8_t>(s[n - 1 - (i % n)]));
        out[i] = static_cast<uint8_t>(ch * mul + static_cast<int>(i));
    }
}
void DataKey(const std::u16string& name, const uint8_t salt[16], uint8_t out[128]) {  // Package_DeriveKey 0x1800FAC90
    const uint32_t n = static_cast<uint32_t>(name.size());
    for (uint32_t i = 0; i < 128; ++i) {
        const uint32_t ch = n ? static_cast<uint8_t>(name[i % n]) : 0;
        const uint32_t m = i + salt[i & 0xF] - 5u * (i / 5u) + 2u;
        out[i] = static_cast<uint8_t>(i + ch * m);
    }
}

// ---- SnowCipher: decrypt = little-endian dword - keystream word ----
class SnowCipher {
public:
    explicit SnowCipher(const uint8_t key128[128]) {  // Snow2_keysetup(key, 128, IV = 0)
        uint8_t key[16];
        for (int i = 0; i < 16; i += 4) {  // key words are built from SIGNED chars (sign extension)
            const signed char* k = reinterpret_cast<const signed char*>(key128 + i);
            const uint32_t w = static_cast<uint32_t>(k[3] | ((k[2] | ((k[1] | (k[0] * 256)) * 256)) * 256));
            key[i] = static_cast<uint8_t>(w >> 24);
            key[i + 1] = static_cast<uint8_t>(w >> 16);
            key[i + 2] = static_cast<uint8_t>(w >> 8);
            key[i + 3] = static_cast<uint8_t>(w);
        }
        snow_.LoadKey128(key);
    }
    void Decrypt(uint8_t* p, size_t n) {  // n is a multiple of 4
        for (size_t i = 0; i + 4 <= n; i += 4) {
            const uint32_t d = uint32_t(p[i]) | (uint32_t(p[i + 1]) << 8) | (uint32_t(p[i + 2]) << 16) | (uint32_t(p[i + 3]) << 24);
            const uint32_t r = d - snow_.Next();
            p[i] = static_cast<uint8_t>(r);
            p[i + 1] = static_cast<uint8_t>(r >> 8);
            p[i + 2] = static_cast<uint8_t>(r >> 16);
            p[i + 3] = static_cast<uint8_t>(r >> 24);
        }
    }

private:
    Snow2 snow_;
};

// ---- byte sources (Lambda::Stream chain) ----
struct Source {
    virtual ~Source() {}
    virtual size_t Read(void* dst, size_t n) = 0;
};
class MemSource : public Source {  // Lambda::BufferStream
public:
    MemSource(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    size_t Read(void* dst, size_t n) override {
        const size_t k = n_ - pos_ < n ? n_ - pos_ : n;
        if (k) std::memcpy(dst, p_ + pos_, k);
        pos_ += k;
        return k;
    }

private:
    const uint8_t* p_;
    size_t n_, pos_ = 0;
};
class FileSource : public Source {  // buffered sequential reads from a file position (the DLL maps the file for the index)
public:
    FileSource(BinaryFile& f, uint64_t start) : f_(f), pos_(start), start_(start) {}
    size_t Read(void* dstv, size_t n) override {
        uint8_t* dst = static_cast<uint8_t*>(dstv);
        size_t done = 0;
        while (n) {
            if (bufPos_ == buf_.size()) {
                buf_.resize(0x10000);
                buf_.resize(f_.ReadAt(pos_ + done, buf_.data(), buf_.size()));
                bufPos_ = 0;
                if (buf_.empty()) break;
            }
            const size_t k = buf_.size() - bufPos_ < n ? buf_.size() - bufPos_ : n;
            std::memcpy(dst + done, buf_.data() + bufPos_, k);
            bufPos_ += k;
            done += k;
            n -= k;
        }
        pos_ += done;
        return done;
    }
    uint64_t Tell() const { return pos_ - start_; }  // bytes consumed

private:
    BinaryFile& f_;
    uint64_t pos_, start_;
    std::vector<uint8_t> buf_;
    size_t bufPos_ = 0;
};

// Lambda::CipherStream<SnowCipher> (Read 0x1800ECCA0, DecryptRead 0x1800ECD70): every refill is rounded up to 4 bytes;
// with a prefix, only the first `prefix` bytes are encrypted and the rest is passed through.
class CipherStream : public Source {
public:
    CipherStream(Source* src, const uint8_t key128[128], uint32_t prefix)
        : src_(src), snow_(key128), prefix_(prefix), partial_(prefix != 0) {}
    size_t Read(void* dstv, size_t n) override {
        uint8_t* dst = static_cast<uint8_t*>(dstv);
        if (!partial_) return DecryptRead(dst, n);
        if (prefix_ == 0) return src_->Read(dst, n);
        if (prefix_ > n) {
            prefix_ -= n;
            return DecryptRead(dst, n);
        }
        DecryptRead(dst, prefix_);
        src_->Read(dst + prefix_, n - prefix_);
        prefix_ = 0;
        return n;
    }

private:
    size_t DecryptRead(uint8_t* dst, size_t n) {
        size_t done = 0;
        while (n) {
            if (pos_ == buf_.size()) {
                const size_t m = (n + 3) & ~size_t(3);
                buf_.assign(m, 0);
                src_->Read(buf_.data(), m);
                snow_.Decrypt(buf_.data(), m);
                pos_ = 0;
            }
            const size_t k = buf_.size() - pos_ < n ? buf_.size() - pos_ : n;
            std::memcpy(dst + done, buf_.data() + pos_, k);
            pos_ += k;
            done += k;
            n -= k;
        }
        return done;
    }
    Source* src_;
    SnowCipher snow_;
    size_t prefix_;
    bool partial_;
    std::vector<uint8_t> buf_;  // decrypted leftover = buf_[pos_..]
    size_t pos_ = 0;
};

uint32_t ReadU32(Source& s) {
    uint8_t b[4] = {};
    s.Read(b, 4);
    return uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
}

uint32_t RecordChecksum(const Entry& e) {  // sub_18010B220
    uint32_t sum = e.type + e.offset + e.realSize + e.packedSize;
    for (int i = 0; i < 16; ++i) sum += e.baseKey[i];
    if (e.type & kExtended) {
        for (int i = 0; i < 16; ++i) sum += e.ext40[i];
        for (int i = 0; i < 128; ++i) sum += e.ext56[i];
        for (int i = 0; i < 16; ++i) sum += e.ext184[i];
    }
    return sum;
}

// Lambda::ZlibStream: inflate until realSize bytes; Z_BUF_ERROR is tolerated like in the DLL
bool Inflate(Source& in, size_t inLen, uint8_t* out, size_t outLen) {
    std::vector<uint8_t> src(inLen);
    if (inLen) in.Read(src.data(), inLen);
    z_stream z;
    std::memset(&z, 0, sizeof z);
    if (inflateInit2(&z, 15) != Z_OK) return false;
    z.next_in = src.data();
    z.avail_in = static_cast<uInt>(inLen);
    z.next_out = out;
    z.avail_out = static_cast<uInt>(outLen);
    bool ok = true;
    while (z.avail_out != 0) {
        const int rc = inflate(&z, Z_NO_FLUSH);
        if (rc == Z_OK) continue;
        if (rc != Z_STREAM_END && rc != Z_BUF_ERROR) ok = false;
        break;
    }
    inflateEnd(&z);
    return ok;
}

}  // namespace

std::string Utf16ToUtf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80)
            out += static_cast<char>(c);
        else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::u16string Utf8ToUtf16(const std::string& s) {
    std::u16string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const uint8_t b = static_cast<uint8_t>(s[i]);
        uint32_t c = b;
        int extra = 0;
        if (b >= 0xF0) {
            c = b & 0x07;
            extra = 3;
        } else if (b >= 0xE0) {
            c = b & 0x0F;
            extra = 2;
        } else if (b >= 0xC0) {
            c = b & 0x1F;
            extra = 1;
        }
        ++i;
        for (; extra > 0 && i < s.size(); --extra, ++i) c = (c << 6) | (static_cast<uint8_t>(s[i]) & 0x3F);
        if (c >= 0x10000) {
            c -= 0x10000;
            out += static_cast<char16_t>(0xD800 + (c >> 10));
            out += static_cast<char16_t>(0xDC00 + (c & 0x3FF));
        } else
            out += static_cast<char16_t>(c);
    }
    return out;
}

Package::Package() = default;
Package::~Package() = default;

bool Package::IsOpen() const {
    return file_ != nullptr;
}

void Package::Close() {
    file_.reset();
    entries_.clear();
    index_.clear();
    dataBase_ = 0;
}

std::string Package::ErrorText() const {
    switch (errorCode_) {
        case kOk: return "";
        case kOpenFile: return "cannot open the file";
        case kHeaderChecksum: return "header checksum mismatch (wrong file name?)";
        case kHeaderVersion: return "unsupported package version";
        case kRecordChecksum: return "index record checksum mismatch";
        case kDuplicateEntry: return "duplicate entry";
        case kEntryCount: return "entry count mismatch";
        case kInflate: return "zlib error";
        case kRead: return "read error";
        default: return "error " + std::to_string(errorCode_);
    }
}

bool Package::Open(const std::string& path) {  // Package_Create 0x1800EB3B0 (index through the Pkn reader)
    Close();
    path_ = path;
    errorCode_ = kOk;
    auto f = std::make_unique<BinaryFile>();
    if (!f->Open(path)) {
        errorCode_ = kOpenFile;
        return false;
    }
    file_ = std::move(f);
    if (!Parse(file_->Size(), Utf8ToUtf16(FileNameOf(path)))) {
        const int code = errorCode_;
        Close();
        errorCode_ = code;
        return false;
    }
    return true;
}

bool Package::Parse(uint64_t size, const std::u16string& fileName) {  // Pkn_Reader_ReadIndex 0x1800FCC90
    const std::u16string pass = kPassphrase;
    const uint32_t v4 = HeaderOffset(fileName);
    const uint32_t v5 = IndexGap(fileName);
    if (v4 > size) {
        errorCode_ = kHeaderChecksum;
        return false;
    }
    uint8_t key[128];
    // header { u32 chk; u8 version; u32 count }
    HeaderKey(fileName, pass, key);
    FileSource src1(*file_, v4);
    CipherStream s1(&src1, key, 0);
    const uint32_t chk = ReadU32(s1);
    uint8_t ver = 0;
    s1.Read(&ver, 1);
    const uint32_t count = ReadU32(s1);
    if (chk != count + ver) {
        errorCode_ = kHeaderChecksum;
        return false;
    }
    if (ver != 2) {
        errorCode_ = kHeaderVersion;
        return false;
    }
    // index: starts 9 bytes + gap after the header
    const uint32_t v12 = v4 + 9 + v5;
    IndexKey(fileName, pass, key);
    FileSource src2(*file_, v12);
    CipherStream s2(&src2, key, 0);
    entries_.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        Entry e;
        const uint32_t len = ReadU32(s2);
        if (len <= kMaxNameChars && len) {  // longer: empty name, no bytes consumed (like the DLL)
            std::vector<uint8_t> raw(size_t(len) * 2);
            s2.Read(raw.data(), raw.size());
            e.path16.resize(len);
            for (uint32_t c = 0; c < len; ++c) e.path16[c] = static_cast<char16_t>(raw[2 * c] | (raw[2 * c + 1] << 8));
        }
        e.check = ReadU32(s2);  // sub_18010B6A0
        e.type = ReadU32(s2);
        e.offset = ReadU32(s2);
        e.realSize = ReadU32(s2);
        e.packedSize = ReadU32(s2);
        s2.Read(e.baseKey, 16);
        if (e.type & kExtended) {
            e.extended = true;
            s2.Read(e.ext40, 16);
            s2.Read(e.ext56, 128);
            s2.Read(e.ext184, 16);
        }
        if (e.check != RecordChecksum(e)) {
            errorCode_ = kRecordChecksum;
            return false;
        }
        e.name = Utf16ToUtf8(e.path16);
        if (!index_.emplace(e.name, entries_.size()).second) {
            errorCode_ = kDuplicateEntry;
            return false;
        }
        entries_.push_back(std::move(e));
    }
    // data base: the index's end in the file (4-byte refills included), rounded up to 1 KiB
    uint32_t base = static_cast<uint32_t>(src2.Tell()) + v12;
    if (base & 0x3FF) base = base - (base & 0x3FF) + 0x400;
    dataBase_ = base;
    return true;
}

const Entry* Package::Find(const std::string& name) const {
    auto it = index_.find(name);
    return it == index_.end() ? nullptr : &entries_[it->second];
}

bool Package::Read(const Entry& e, std::vector<uint8_t>& out) const {  // Package_OpenEntryStream 0x1800EB970
    if (!file_) return false;
    // window [start, start + packedSize), clamped to the file (the DLL reads short at the end, too)
    const uint64_t start = uint64_t(dataBase_) + (uint64_t(e.offset) << 10);
    std::vector<uint8_t> window(e.packedSize);
    window.resize(e.packedSize ? file_->ReadAt(start, window.data(), window.size()) : 0);
    if (window.size() != e.packedSize) return false;  // truncated package

    // Package_BuildStreamChain 0x1800EBC00: type & 4 -> cipher over the first 1 KiB (innermost), type & 2 -> cipher over
    // the whole stream, type & 1 -> zlib. Each stage has its own cipher with the same key.
    uint8_t key[128];
    DataKey(e.path16, e.baseKey, key);
    MemSource range(window.data(), window.size());
    Source* top = &range;
    std::unique_ptr<CipherStream> c4, c2;
    if (e.type & kEncryptedPrefix) {
        c4 = std::make_unique<CipherStream>(top, key, 1024);
        top = c4.get();
    }
    if (e.type & kEncrypted) {
        c2 = std::make_unique<CipherStream>(top, key, 0);
        top = c2.get();
    }
    out.assign(e.realSize, 0);
    if (e.type & kCompressed) return Inflate(*top, window.size(), out.data(), out.size());
    if (e.realSize) top->Read(out.data(), e.realSize);
    return true;
}

}  // namespace pak
}  // namespace csoarc
