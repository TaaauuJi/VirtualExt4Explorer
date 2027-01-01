#pragma once
#include <functional>
#include <cstdio>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <windows.h>

struct OverlayInode {
    uint64_t ino = 0;
    uint32_t mode = 0;
    uint32_t owner = 0;
    uint32_t group = 0;
    uint32_t linkCount = 0;
    uint32_t ctime = 0;
    uint32_t mtime = 0;
    uint32_t atime = 0;
    uint64_t size = 0;
    std::wstring dataPath;
};

struct OverlayMeta {
    uint32_t mode = 0;
    uint32_t owner = 0;
    uint32_t group = 0;
    uint32_t linkCount = 1;
    uint32_t ctime = 0;
    uint32_t mtime = 0;
    uint32_t atime = 0;
};

struct OverlayDirEntry {
    std::string name;
    uint64_t ino = 0;
};

class OverlayStore {
public:
    bool load(const std::wstring& root, std::string& err);

    bool has(uint64_t ino) const { return map_.find(ino) != map_.end(); }
    const OverlayInode* get(uint64_t ino) const;
    size_t count() const { return map_.size(); }

    bool readDir(uint64_t ino, std::vector<OverlayDirEntry>& out) const;
    bool readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                  size_t& read) const;
    std::string symlinkTarget(uint64_t ino) const;

    // ---- write support ----
    std::wstring dataPath(uint64_t ino) const;
    bool allocateInode(uint64_t& ino);
    bool readMeta(uint64_t ino, OverlayMeta& meta) const;
    bool writeMeta(uint64_t ino, const OverlayMeta& meta);
    bool createEmpty(uint64_t ino, const OverlayMeta& meta);
    bool replaceData(uint64_t ino, const std::function<bool(FILE*)>& writer);
    bool writeData(uint64_t ino, uint64_t offset, const void* buffer, size_t length);
    bool truncate(uint64_t ino, uint64_t size);
    bool writeDir(uint64_t ino, const std::vector<OverlayDirEntry>& entries);
    bool removeInode(uint64_t ino);

private:
    std::wstring iniPath(uint64_t ino) const;
    bool ensureBucket(uint64_t ino) const;

    std::wstring root_;
    std::unordered_map<uint64_t, OverlayInode> map_;
    mutable std::mutex mutex_;
};
