// game_archives.h - the game's view of its archives: mount order and file lookup of a CSO install
//
// Follows what hw.dll asks FileSystem_Nar.dll to do at start-up (cso-cpp-filesystemnar findings_x64 sections 8 and 8c):
//   1. every regular "*.pak" in Data/Packer is loaded (directory order = file names sorted case-insensitively);
//      a key already loaded from an earlier package is skipped (the first package wins)
//   2. search prefixes ("pak names") in this order, each NAR mounted at its prefix:
//        /fixtrike/ (NAR) ; [locale: /lstrike/locale_<loc>/ (PAK), /cstrike_<loc>/ (NAR)] ; /lstrike/common/ (PAK) ;
//        /fstrike/ /estrike/ /dstrike/ /cstrike/ /valve/ /resource/ (NARs)
//   3. opening a relative name ("models/v_ak47.mdl") tries, per prefix in that order, the packages first
//      (key = canonicalised, lowercased prefix + name) and then the NAR set (lowercased "/prefix/name"; across NARs the
//      first mounted archive wins); the loose file "<install>/Data/<name>" comes last.
// The order was measured on the x64 KR build; the x86 NA build was not checked.
#ifndef CSOARCHIVE_GAME_ARCHIVES_H
#define CSOARCHIVE_GAME_ARCHIVES_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "csoarchive/nar.h"
#include "csoarchive/pak.h"

namespace csoarc {

struct FoundFile {
    enum class Source { None, Package, Nar, Disk };
    Source source = Source::None;
    int archive = -1;                       // index into Packages() or Nars()
    const pak::Entry* pakEntry = nullptr;   // Source::Package
    const nar::Entry* narEntry = nullptr;   // Source::Nar
    std::string archivePath;                // path inside the archives, no leading '/' ("lstrike/common/models/a.mdl",
                                            // "cstrike/models/a.mdl"); the full file path for Source::Disk
    uint64_t size = 0;
};

class GameArchives {
public:
    GameArchives();
    ~GameArchives();
    GameArchives(const GameArchives&) = delete;
    GameArchives& operator=(const GameArchives&) = delete;

    // true if dir (UTF-8) looks like a CSO install root: a "Data" folder with *.nar files or a "Packer" folder
    static bool IsInstallRoot(const std::string& dir);

    // The locales an install root has, sorted, lowercase: "<loc>" of lstrike/locale_<loc>/ entries in the indices of
    // Data/Packer/*.pak and of Data/cstrike_<loc>.nar files. Reads every package index (no file data).
    static std::vector<std::string> ListLocales(const std::string& installRoot);

    // Mounts the archives of an install root. locale ("kr", "na", ...) may be empty. Returns false when nothing could be
    // mounted. Archives that fail to open are skipped and reported in Messages().
    bool Mount(const std::string& installRoot, const std::string& locale);
    void Unmount();
    bool IsMounted() const { return mounted_; }

    const std::string& Root() const { return root_; }
    const std::string& DataDir() const { return dataDir_; }
    const std::string& Locale() const { return locale_; }
    const std::vector<std::string>& Messages() const { return messages_; }
    const std::vector<std::string>& SearchPrefixes() const { return prefixes_; }  // "/fixtrike/", ...
    const std::vector<std::unique_ptr<pak::Package>>& Packages() const { return packages_; }
    const std::vector<std::unique_ptr<nar::Archive>>& Nars() const { return nars_; }

    // Game lookup of a relative name (any case, '\' or '/'). includeDisk: also the loose file under Data (last).
    bool Find(const std::string& name, FoundFile& out, bool includeDisk = true) const;
    bool Exists(const std::string& name, bool includeDisk = true) const;
    bool ReadFile(const std::string& name, std::vector<uint8_t>& out, bool includeDisk = true) const;
    bool Read(const FoundFile& file, std::vector<uint8_t>& out) const;

    // Exact path inside the archives (as FoundFile::archivePath, any case). Packages first, then the NARs.
    bool FindArchivePath(const std::string& archivePath, FoundFile& out) const;
    // The relative game name of an archive path: its search prefix removed ("lstrike/common/models/a.mdl" ->
    // "models/a.mdl"); empty when the path is under no search prefix.
    std::string RelativeName(const std::string& archivePath) const;

    // Every visible archive entry (keys hidden by an earlier package / NAR are skipped): packages first, then NARs.
    void ForEachEntry(const std::function<void(const FoundFile&)>& fn) const;

    // LiveAssist_CanonicalizePath: '\' -> '/', "." dropped and ".." popped after the first segment, a leading '/' dropped,
    // lowercased. Returns false for keys the game can never hit (first segment "." / "..", empty segments).
    static bool PackageKey(const std::string& path, std::string& key);
    // ArchiveSet_NormalizePath: '\' -> '/', lowercased, leading '/', one trailing '/' removed
    static std::string NarKey(const std::string& path);

private:
    struct Ref {
        int archive;
        size_t entry;
    };
    FoundFile MakePak(const Ref& r) const;
    FoundFile MakeNar(const Ref& r) const;

    bool mounted_ = false;
    std::string root_, dataDir_, locale_;
    std::vector<std::string> messages_;
    std::vector<std::string> prefixes_;
    std::vector<std::unique_ptr<pak::Package>> packages_;
    std::vector<std::unique_ptr<nar::Archive>> nars_;
    std::unordered_map<std::string, Ref> pakKeys_;  // canonical lowercase key -> first package entry
    std::unordered_map<std::string, Ref> narKeys_;  // "/lowercase/path" -> first NAR entry
};

}  // namespace csoarc

#endif
