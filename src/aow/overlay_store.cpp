#include "overlay_store.h"
#include "../StagedFile.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static bool isHexName(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

static std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n,
                        nullptr, nullptr);
    return s;
}

static std::string hexBucket(uint64_t ino) {
    std::ostringstream oss;
    oss << std::hex << ((ino >> 10) & 0x3FF);
    return oss.str();
}

static std::string hexInode(uint64_t ino) {
    std::ostringstream oss;
    oss << std::hex << ino;
    return oss.str();
}

const OverlayInode* OverlayStore::get(uint64_t ino) const {
    auto it = map_.find(ino);
    return it == map_.end() ? nullptr : &it->second;
}

bool OverlayStore::load(const std::wstring& root, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    map_.clear();
    root_ = root;
    std::error_code ec;

    for (int bucket = 0; bucket < 1024; ++bucket) {
        std::ostringstream oss;
        oss << std::hex << bucket;
        fs::path dir = fs::path(root) / fs::path(oss.str());
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;

        for (fs::directory_iterator it(dir, ec), end; it != end && !ec; it.increment(ec)) {
            const fs::path& p = it->path();
            if (!fs::is_regular_file(p, ec)) continue;
            std::string name = narrow(p.filename().wstring());
            if (!isHexName(name)) continue;

            uint64_t ino = std::stoull(name, nullptr, 16);
            fs::path ini = p;
            ini += ".ini";
            if (!fs::exists(ini, ec)) {
                fs::path iniBak = p;
                iniBak += ".ini.bak";
                if (!fs::exists(iniBak, ec)) continue;
                ini = iniBak;
            }

            OverlayMeta meta;
            if (!readMeta(ino, meta)) continue;

            fs::path dataPath = p;
            if (!fs::exists(dataPath, ec)) {
                fs::path bak = p;
                bak += ".bak";
                if (!fs::exists(bak, ec)) continue;
                dataPath = bak;
            }

            OverlayInode in;
            in.ino = ino;
            in.mode = meta.mode;
            in.owner = meta.owner;
            in.group = meta.group;
            in.linkCount = meta.linkCount;
            in.ctime = meta.ctime;
            in.mtime = meta.mtime;
            in.atime = meta.atime;
            in.size = fs::file_size(dataPath, ec);
            if (ec) { ec.clear(); continue; }
            in.dataPath = dataPath.wstring();
            map_[ino] = in;
        }
    }
    // A pristine rootfs (e.g. AOW_Rootfs_101) has no overlay at all. Accept it
    // and let the first write create buckets + the inode counter on demand.
    (void)err;
    return true;
}

std::wstring OverlayStore::dataPath(uint64_t ino) const {
    return (fs::path(root_) / fs::path(hexBucket(ino)) / fs::path(hexInode(ino))).wstring();
}

std::wstring OverlayStore::iniPath(uint64_t ino) const {
    return dataPath(ino) + L".ini";
}

bool OverlayStore::ensureBucket(uint64_t ino) const {
    std::error_code ec;
    fs::path dir = fs::path(root_) / fs::path(hexBucket(ino));
    if (!fs::exists(dir, ec)) fs::create_directories(dir, ec);
    return !ec;
}

bool OverlayStore::readMeta(uint64_t ino, OverlayMeta& meta) const {
    std::ifstream f(iniPath(ino), std::ios::binary);
    if (!f) {
        std::wstring bak = iniPath(ino) + L".bak";
        f.open(bak, std::ios::binary);
        if (!f) return false;
    }
    bool haveSection = false, haveMode = false, haveOwner = false;
    bool haveGroup = false, haveLinks = false, haveCtime = false;
    bool haveMtime = false, haveAtime = false;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "[FileAttributes]") {
            haveSection = true;
        } else if (line.rfind("Mode=", 0) == 0) {
            meta.mode = (uint32_t)strtoul(line.c_str() + 5, nullptr, 8);
            haveMode = true;
        } else if (line.rfind("Owner=", 0) == 0) {
            meta.owner = (uint32_t)strtoul(line.c_str() + 6, nullptr, 10);
            haveOwner = true;
        } else if (line.rfind("Group=", 0) == 0) {
            meta.group = (uint32_t)strtoul(line.c_str() + 6, nullptr, 10);
            haveGroup = true;
        } else if (line.rfind("LinkCount=", 0) == 0) {
            meta.linkCount = (uint32_t)strtoul(line.c_str() + 10, nullptr, 10);
            haveLinks = true;
        } else if (line.rfind("CreateTime=", 0) == 0) {
            meta.ctime = (uint32_t)strtoul(line.c_str() + 11, nullptr, 10);
            haveCtime = true;
        } else if (line.rfind("ModifyTime=", 0) == 0) {
            meta.mtime = (uint32_t)strtoul(line.c_str() + 11, nullptr, 10);
            haveMtime = true;
        } else if (line.rfind("AccessTime=", 0) == 0) {
            meta.atime = (uint32_t)strtoul(line.c_str() + 11, nullptr, 10);
            haveAtime = true;
        }
    }
    return haveSection && haveMode && haveOwner && haveGroup && haveLinks &&
           haveCtime && haveMtime && haveAtime;
}

bool OverlayStore::writeMeta(uint64_t ino, const OverlayMeta& meta) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ensureBucket(ino)) return false;
    std::wstring path = iniPath(ino);
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << "[FileAttributes]\r\n";
        f << std::oct << "Mode=" << meta.mode << "\r\n" << std::dec;
        f << "Owner=" << meta.owner << "\r\n";
        f << "Group=" << meta.group << "\r\n";
        f << "LinkCount=" << meta.linkCount << "\r\n";
        f << "CreateTime=" << meta.ctime << "\r\n";
        f << "ModifyTime=" << meta.mtime << "\r\n";
        f << "AccessTime=" << meta.atime << "\r\n";
        f.close();
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) return false;
    OverlayInode in;
    in.ino = ino;
    in.mode = meta.mode;
    in.owner = meta.owner;
    in.group = meta.group;
    in.linkCount = meta.linkCount;
    in.ctime = meta.ctime;
    in.mtime = meta.mtime;
    in.atime = meta.atime;
    std::error_code szec;
    in.size = fs::exists(dataPath(ino), szec) ? fs::file_size(dataPath(ino), szec) : 0;
    in.dataPath = dataPath(ino);
    map_[ino] = in;
    return true;
}

bool OverlayStore::allocateInode(uint64_t& ino) {
    std::lock_guard<std::mutex> lock(mutex_);
    fs::path counter = fs::path(root_) / "inode";
    std::ifstream f(counter);
    uint64_t next = 0;
    if (f) {
        std::string line;
        std::getline(f, line);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) next = std::strtoull(line.c_str(), nullptr, 16);
    }
    f.close();  // Windows cannot rename over a file with an open handle
    if (next == 0) next = 0x10000;
    ino = next;
    if (!ensureBucket(ino)) return false;

    std::wstring tmp = counter.wstring() + L".tmp";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return false;
        o << std::hex << (next + 1) << "\r\n";
        o.close();
        if (!o) return false;
    }
    std::error_code ec;
    fs::rename(tmp, counter, ec);
    if (ec) return false;
    return true;
}

bool OverlayStore::createEmpty(uint64_t ino, const OverlayMeta& meta) {
    if (!ensureBucket(ino)) return false;
    std::wstring dp = dataPath(ino);
    std::error_code ec;
    if (!fs::exists(dp, ec)) {
        std::ofstream f(dp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
    }
    return writeMeta(ino, meta);
}

bool OverlayStore::replaceData(uint64_t ino, const std::function<bool(FILE*)>& writer) {
    // The writer may read another inode in this same store.
    StagedFile staged(dataPath(ino));
    if (!staged.get() || !writer(staged.get())) return false;
    const auto size = _ftelli64(staged.get());
    if (size < 0) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(ino);
    if (it == map_.end() || !staged.commit()) return false;
    it->second.size = static_cast<uint64_t>(size);
    return true;
}

bool OverlayStore::writeData(uint64_t ino, uint64_t offset, const void* buffer,
                             size_t length) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ensureBucket(ino)) return false;
    std::wstring dp = dataPath(ino);
    std::fstream f(dp, std::ios::binary | std::ios::in | std::ios::out);
    if (!f.is_open()) {
        f.open(dp, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!f.is_open()) return false;
    }
    f.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    f.write(static_cast<const char*>(buffer), static_cast<std::streamsize>(length));
    f.flush();
    bool ok = static_cast<bool>(f);
    f.close();
    if (ok) {
        std::error_code ec;
        auto it = map_.find(ino);
        if (it != map_.end()) it->second.size = fs::file_size(dp, ec);
    }
    return ok;
}

bool OverlayStore::truncate(uint64_t ino, uint64_t size) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ensureBucket(ino)) return false;
    std::wstring dp = dataPath(ino);
    std::error_code ec;
    if (!fs::exists(dp, ec)) {
        std::ofstream f(dp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
    }
    fs::resize_file(dp, size, ec);
    if (ec) return false;
    auto it = map_.find(ino);
    if (it != map_.end()) it->second.size = size;
    return true;
}

bool OverlayStore::writeDir(uint64_t ino, const std::vector<OverlayDirEntry>& entries) {
    std::ostringstream oss;
    for (const OverlayDirEntry& e : entries)
        oss << e.name << "=" << std::hex << e.ino << "\r\n" << std::dec;
    std::string data = oss.str();
    return replaceData(ino, [&](FILE* out) {
        return fwrite(data.data(), 1, data.size(), out) == data.size();
    });
}

bool OverlayStore::removeInode(uint64_t ino) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    for (const std::wstring& p : {dataPath(ino), dataPath(ino) + L".bak",
                                  iniPath(ino), iniPath(ino) + L".bak"}) {
        if (fs::exists(p, ec)) fs::remove(p, ec);
    }
    map_.erase(ino);
    return true;
}

bool OverlayStore::readDir(uint64_t ino, std::vector<OverlayDirEntry>& out) const {
    const OverlayInode* in = get(ino);
    if (in == nullptr || (in->mode & 0xF000) != 0x4000) return true;
    std::ifstream f(in->dataPath, std::ios::binary);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        size_t eq = line.rfind('=');
        if (eq == std::string::npos || eq == 0 || eq + 1 >= line.size()) continue;
        // strtoull instead of stoull: this EXE builds without /EHsc, so an
        // exception here would skip C++ unwinding.
        unsigned long long child = strtoull(line.c_str() + eq + 1, nullptr, 16);
        out.push_back({line.substr(0, eq), child});
    }
    return true;
}

bool OverlayStore::readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                            size_t& read) const {
    read = 0;
    const OverlayInode* in = get(ino);
    if (in == nullptr || (in->mode & 0xF000) == 0x4000) return false;
    if (offset >= in->size) return true;
    std::ifstream f(in->dataPath, std::ios::binary);
    if (!f) return false;
    f.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    size_t want = static_cast<size_t>(std::min<uint64_t>(length, in->size - offset));
    f.read(static_cast<char*>(buffer), static_cast<std::streamsize>(want));
    read = static_cast<size_t>(f.gcount());
    return true;
}

std::string OverlayStore::symlinkTarget(uint64_t ino) const {
    const OverlayInode* in = get(ino);
    if (in == nullptr || (in->mode & 0xF000) != 0xA000) return {};
    std::ifstream f(in->dataPath, std::ios::binary);
    if (!f) return {};
    std::string target;
    std::getline(f, target);
    if (!target.empty() && target.back() == '\r') target.pop_back();
    return target;
}
