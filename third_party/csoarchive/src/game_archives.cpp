// game_archives.cpp - see game_archives.h
#include "csoarchive/game_archives.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>

#include "binary_file.h"

namespace csoarc {

namespace fs = std::filesystem;

namespace {

char Lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}
char Upper(char c) {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}
std::string ToLower(std::string s) {
    for (char& c : s) c = Lower(c);
    return s;
}
std::string Slashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}
bool HasNar(const fs::path& dataDir) {
    std::error_code ec;
    for (fs::directory_iterator it(dataDir, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".nar") return true;
    return false;
}

}  // namespace

GameArchives::GameArchives() = default;
GameArchives::~GameArchives() = default;

bool GameArchives::IsInstallRoot(const std::string& dir) {
    std::error_code ec;
    const fs::path data = fs::u8path(dir) / "Data";
    if (!fs::is_directory(data, ec)) return false;
    return fs::is_directory(data / "Packer", ec) || HasNar(data);
}

std::vector<std::string> GameArchives::ListLocales(const std::string& installRoot) {
    std::set<std::string> locales;
    const fs::path data = fs::u8path(installRoot) / "Data";
    std::error_code ec;

    // Data/cstrike_<loc>.nar
    for (fs::directory_iterator it(data, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = ToLower(it->path().filename().u8string());
        static const std::string prefix = "cstrike_", suffix = ".nar";
        if (name.size() > prefix.size() + suffix.size() && name.compare(0, prefix.size(), prefix) == 0 &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
            locales.insert(name.substr(prefix.size(), name.size() - prefix.size() - suffix.size()));
    }

    // lstrike/locale_<loc>/ in the package indices
    static const std::string localeDir = "lstrike/locale_";
    for (fs::directory_iterator it(data / "Packer", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2) || it->path().extension() != ".pak") continue;
        pak::Package pkg;
        if (!pkg.Open(it->path().u8string())) continue;
        std::string key;
        for (const auto& entry : pkg.Entries()) {
            if (!PackageKey(entry.name, key) || key.compare(0, localeDir.size(), localeDir) != 0) continue;
            const size_t slash = key.find('/', localeDir.size());
            if (slash != std::string::npos && slash > localeDir.size())
                locales.insert(key.substr(localeDir.size(), slash - localeDir.size()));
        }
    }

    return std::vector<std::string>(locales.begin(), locales.end());
}

bool GameArchives::PackageKey(const std::string& path, std::string& key) {
    const std::string s = Slashes(path);
    std::vector<std::string> segs;
    size_t start = 0;
    for (size_t i = 0;; ++i) {
        size_t end = s.find('/', start);
        std::string seg = s.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (i == 0) {
            if (seg == "." || seg == "..") return false;  // kept verbatim -> never matches a key
            segs.push_back(seg);
        } else if (seg == ".") {
        } else if (seg == "..") {
            if (!segs.empty()) segs.pop_back();
        } else
            segs.push_back(seg);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    key.clear();
    for (size_t i = 0; i < segs.size(); ++i) {
        if (segs[i].empty()) {
            if (key.empty()) continue;  // a leading '/' disappears
            return false;               // "a//b" or a trailing '/': kept, so no key matches
        }
        if (!key.empty()) key += '/';
        key += segs[i];
    }
    key = ToLower(key);
    return !key.empty();
}

std::string GameArchives::NarKey(const std::string& path) {
    std::string k = ToLower(Slashes(path));
    if (k.empty() || k[0] != '/') k.insert(k.begin(), '/');
    if (k.size() > 1 && k.back() == '/') k.pop_back();
    return k;
}

void GameArchives::Unmount() {
    mounted_ = false;
    pakKeys_.clear();
    narKeys_.clear();
    packages_.clear();
    nars_.clear();
    prefixes_.clear();
    messages_.clear();
    root_.clear();
    dataDir_.clear();
    locale_.clear();
}

bool GameArchives::Mount(const std::string& installRoot, const std::string& locale) {
    Unmount();
    root_ = installRoot;
    locale_ = ToLower(locale);
    const fs::path data = fs::u8path(installRoot) / "Data";
    dataDir_ = data.u8string();
    std::error_code ec;

    // 1. LoadPakDir("Packer"): regular files with the extension ".pak" (case-sensitive), directory order
    std::vector<fs::path> paks;
    for (fs::directory_iterator it(data / "Packer", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_regular_file(ec2) && it->path().extension() == ".pak") paks.push_back(it->path());
    }
    std::sort(paks.begin(), paks.end(), [](const fs::path& a, const fs::path& b) {  // NTFS order: upper-cased names
        const std::string x = a.filename().u8string(), y = b.filename().u8string();
        return std::lexicographical_compare(x.begin(), x.end(), y.begin(), y.end(),
                                            [](char p, char q) { return static_cast<unsigned char>(Upper(p)) <
                                                                        static_cast<unsigned char>(Upper(q)); });
    });
    std::set<std::string> stems;
    for (const fs::path& p : paks) {
        const std::string name = p.filename().u8string();
        if (name.empty() || name[0] == '.') continue;                 // Package_LoadPkn: skipped
        if (!stems.insert(ToLower(p.stem().u8string())).second) continue;  // stem already loaded
        if (fs::file_size(p, ec) == 0 || ec) continue;                // Package_FindPakFile: 0 bytes -> not loaded
        auto pkg = std::make_unique<pak::Package>();
        if (!pkg->Open(p.u8string())) {
            messages_.push_back("LoadPkn failed - " + name + " (" + pkg->ErrorText() + ")");
            continue;
        }
        const int idx = static_cast<int>(packages_.size());
        const auto& entries = pkg->Entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            std::string key;
            if (PackageKey(entries[i].name, key)) pakKeys_.emplace(key, Ref{idx, i});  // first package wins
        }
        packages_.push_back(std::move(pkg));
    }

    // 2. search prefixes and NARs in the engine's mount order
    auto addNar = [&](const std::string& n) {
        prefixes_.push_back("/" + n + "/");
        const fs::path p = data / (n + ".nar");
        auto a = std::make_unique<nar::Archive>();
        if (!a->Open(p.u8string())) {
            if (fs::exists(p, ec)) messages_.push_back("AddArchive failed - " + p.u8string() + " (" + a->Error() + ")");
            return;
        }
        const int idx = static_cast<int>(nars_.size());
        const auto& entries = a->Entries();
        for (size_t i = 0; i < entries.size(); ++i) narKeys_.emplace(NarKey(entries[i].path), Ref{idx, i});  // first wins
        nars_.push_back(std::move(a));
    };
    addNar("fixtrike");
    if (!locale_.empty()) {
        prefixes_.push_back("/lstrike/locale_" + locale_ + "/");
        addNar("cstrike_" + locale_);
    }
    prefixes_.push_back("/lstrike/common/");
    for (const char* n : {"fstrike", "estrike", "dstrike", "cstrike", "valve", "resource"}) addNar(n);

    mounted_ = !packages_.empty() || !nars_.empty();
    return mounted_;
}

FoundFile GameArchives::MakePak(const Ref& r) const {
    FoundFile f;
    f.source = FoundFile::Source::Package;
    f.archive = r.archive;
    f.pakEntry = &packages_[r.archive]->Entries()[r.entry];
    f.archivePath = Slashes(f.pakEntry->name);
    while (!f.archivePath.empty() && f.archivePath[0] == '/') f.archivePath.erase(0, 1);
    f.size = f.pakEntry->realSize;
    return f;
}

FoundFile GameArchives::MakeNar(const Ref& r) const {
    FoundFile f;
    f.source = FoundFile::Source::Nar;
    f.archive = r.archive;
    f.narEntry = &nars_[r.archive]->Entries()[r.entry];
    f.archivePath = f.narEntry->path.substr(1);
    f.size = f.narEntry->size;
    return f;
}

bool GameArchives::Find(const std::string& name, FoundFile& out, bool includeDisk) const {
    if (!mounted_ || name.empty()) return false;
    const std::string n = Slashes(name);
    for (const std::string& prefix : prefixes_) {
        const std::string full = prefix + n;
        std::string key;
        if (!pakKeys_.empty() && PackageKey(full, key)) {
            auto it = pakKeys_.find(key);
            if (it != pakKeys_.end()) {
                out = MakePak(it->second);
                return true;
            }
        }
        auto it = narKeys_.find(NarKey(full));
        if (it != narKeys_.end()) {
            out = MakeNar(it->second);
            return true;
        }
    }
    if (includeDisk) {
        std::error_code ec;
        const fs::path p = fs::u8path(dataDir_) / fs::u8path(n);
        if (fs::is_regular_file(p, ec)) {
            out = FoundFile();
            out.source = FoundFile::Source::Disk;
            out.archivePath = p.u8string();
            out.size = fs::file_size(p, ec);
            return true;
        }
    }
    return false;
}

bool GameArchives::Exists(const std::string& name, bool includeDisk) const {
    FoundFile f;
    return Find(name, f, includeDisk);
}

bool GameArchives::Read(const FoundFile& f, std::vector<uint8_t>& out) const {
    switch (f.source) {
        case FoundFile::Source::Package: return packages_[f.archive]->Read(*f.pakEntry, out);
        case FoundFile::Source::Nar: return nars_[f.archive]->Read(*f.narEntry, out);
        case FoundFile::Source::Disk: {
            BinaryFile file;
            if (!file.Open(f.archivePath)) return false;
            out.resize(static_cast<size_t>(file.Size()));
            return file.ReadAt(0, out.data(), out.size()) == out.size();
        }
        default: return false;
    }
}

bool GameArchives::ReadFile(const std::string& name, std::vector<uint8_t>& out, bool includeDisk) const {
    FoundFile f;
    return Find(name, f, includeDisk) && Read(f, out);
}

bool GameArchives::FindArchivePath(const std::string& archivePath, FoundFile& out) const {
    if (!mounted_) return false;
    std::string key;
    if (PackageKey(archivePath, key)) {
        auto it = pakKeys_.find(key);
        if (it != pakKeys_.end()) {
            out = MakePak(it->second);
            return true;
        }
    }
    auto it = narKeys_.find(NarKey(archivePath));
    if (it != narKeys_.end()) {
        out = MakeNar(it->second);
        return true;
    }
    return false;
}

std::string GameArchives::RelativeName(const std::string& archivePath) const {
    const std::string p = NarKey(archivePath);  // "/lowercase/path"
    for (const std::string& prefix : prefixes_)
        if (p.size() > prefix.size() && p.compare(0, prefix.size(), prefix) == 0) return p.substr(prefix.size());
    return std::string();
}

void GameArchives::ForEachEntry(const std::function<void(const FoundFile&)>& fn) const {
    for (size_t a = 0; a < packages_.size(); ++a) {
        const auto& entries = packages_[a]->Entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            std::string key;
            if (!PackageKey(entries[i].name, key)) continue;
            auto it = pakKeys_.find(key);
            if (it != pakKeys_.end() && it->second.archive == static_cast<int>(a) && it->second.entry == i)
                fn(MakePak(it->second));
        }
    }
    for (size_t a = 0; a < nars_.size(); ++a) {
        const auto& entries = nars_[a]->Entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            auto it = narKeys_.find(NarKey(entries[i].path));
            if (it != narKeys_.end() && it->second.archive == static_cast<int>(a) && it->second.entry == i)
                fn(MakeNar(it->second));
        }
    }
}

}  // namespace csoarc
