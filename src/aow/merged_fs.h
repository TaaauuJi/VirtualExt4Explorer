#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>

#include "flat_image.h"
#include "overlay_store.h"

struct NodeInfo {
    uint64_t ino = 0;
    uint32_t mode = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    uint32_t nlink = 0;
    uint32_t ctime = 0;
    uint32_t mtime = 0;
    uint32_t atime = 0;
    uint64_t size = 0;

    bool isDir() const { return (mode & 0xF000) == 0x4000; }
    bool isFile() const { return (mode & 0xF000) == 0x8000; }
    bool isSymlink() const { return (mode & 0xF000) == 0xA000; }
};

struct MergedDirEntry {
    std::string name;
    uint64_t ino = 0;
};

class MergedFS {
public:
    bool init(const std::wstring& root, std::string& err);

    bool resolve(const std::wstring& dosPath, uint64_t& ino, std::string& err) const;
    bool stat(uint64_t ino, NodeInfo& out) const;
    bool readDir(uint64_t ino, std::vector<MergedDirEntry>& out) const;
    bool readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                  size_t& read) const;

    const FlatImage& flat() const { return flat_; }
    const OverlayStore& overlay() const { return overlay_; }

    // ---- write support ----
    bool parentAndName(const std::wstring& dosPath, uint64_t& parentIno,
                       std::string& name) const;
    bool exists(const std::wstring& dosPath) const;
    bool createNode(const std::wstring& dosPath, bool directory, uint64_t& ino);
    bool replaceFile(uint64_t ino, const std::function<bool(FILE*)>& writer);
    bool writeData(uint64_t ino, uint64_t offset, const void* buffer, size_t length);
    bool truncate(uint64_t ino, uint64_t size);
    bool deleteNode(const std::wstring& dosPath);
    bool renameNode(const std::wstring& from, const std::wstring& to);
    bool setTimes(uint64_t ino, uint32_t ctime, uint32_t mtime, uint32_t atime);
    bool setMode(uint64_t ino, uint32_t mode);
    bool setOwner(uint64_t ino, uint32_t owner, uint32_t group);

private:
    bool walk(const std::vector<std::string>& parts, size_t index, uint64_t current,
              std::vector<uint64_t>& stack, uint64_t& out, int depth) const;
    bool ensureMaterialized(uint64_t ino);
    bool writeParentEntry(uint64_t parentIno, const std::string& name, uint64_t childIno);
    bool removeParentEntry(uint64_t parentIno, const std::string& name);

    FlatImage flat_;
    OverlayStore overlay_;
    std::wstring root_;
    std::mutex writeMutex_;
};
