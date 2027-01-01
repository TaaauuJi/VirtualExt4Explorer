#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>

struct FlatInode {
    uint32_t mode = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    uint32_t nlink = 0;
    uint32_t ctime = 0;
    uint32_t mtime = 0;
    uint32_t atime = 0;
    uint32_t size = 0;
    uint32_t dataOffset = 0;
    uint32_t hash = 0;
};

struct FlatDirEntry {
    std::string name;
    uint64_t ino = 0;
    uint32_t flags = 0;
};

class FlatImage {
public:
    ~FlatImage();

    bool open(const std::wstring& file, std::string& err);
    uint64_t inodeCount() const { return inodes_.size(); }
    const FlatInode* inode(uint64_t ino) const;

    bool readDir(uint64_t ino, std::vector<FlatDirEntry>& out) const;
    bool readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                  size_t& read) const;

    uint32_t seed() const { return seed_; }

private:
    bool readAt(uint64_t offset, void* buffer, size_t length) const;

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    mutable std::mutex ioMutex_;
    std::vector<FlatInode> inodes_;
    uint32_t seed_ = 0;
};
