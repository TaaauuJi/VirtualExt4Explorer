#include "flat_image.h"

#include <algorithm>
#include <cstring>

FlatImage::~FlatImage() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
}

bool FlatImage::open(const std::wstring& file, std::string& err) {
    handle_ = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
        err = "cannot open rootfs.bin";
        return false;
    }

    uint8_t sb[20];
    if (!readAt(0, sb, sizeof(sb))) {
        err = "cannot read FLAT superblock";
        return false;
    }
    if (std::memcmp(sb, "FLAT", 4) != 0) {
        err = "rootfs.bin has no FLAT magic";
        return false;
    }
    uint32_t version = 0, count = 0;
    std::memcpy(&version, sb + 4, 4);
    std::memcpy(&count, sb + 8, 4);
    std::memcpy(&seed_, sb + 12, 4);
    if (version != 1) {
        err = "unsupported FLAT version";
        return false;
    }
    if (count == 0 || count > 10000000) {
        err = "implausible inode count";
        return false;
    }

    std::vector<uint8_t> raw(static_cast<size_t>(count) * 40);
    if (!readAt(20, raw.data(), raw.size())) {
        err = "cannot read FLAT inode table";
        return false;
    }
    inodes_.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* p = raw.data() + static_cast<size_t>(i) * 40;
        uint32_t f[10];
        std::memcpy(f, p, sizeof(f));
        FlatInode& in = inodes_[i];
        in.mode = f[0];
        in.uid = f[1];
        in.gid = f[2];
        in.nlink = f[3];
        in.ctime = f[4];
        in.mtime = f[5];
        in.atime = f[6];
        in.size = f[7];
        in.dataOffset = f[8];
        in.hash = f[9];
    }
    return true;
}

const FlatInode* FlatImage::inode(uint64_t ino) const {
    return ino < inodes_.size() ? &inodes_[static_cast<size_t>(ino)] : nullptr;
}

bool FlatImage::readAt(uint64_t offset, void* buffer, size_t length) const {
    if (handle_ == INVALID_HANDLE_VALUE || length == 0) return false;
    std::lock_guard<std::mutex> lock(ioMutex_);
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(handle_, pos, nullptr, FILE_BEGIN)) return false;
    DWORD got = 0;
    if (!ReadFile(handle_, buffer, static_cast<DWORD>(length), &got, nullptr)) return false;
    return got == length;
}

bool FlatImage::readDir(uint64_t ino, std::vector<FlatDirEntry>& out) const {
    const FlatInode* in = inode(ino);
    if (in == nullptr || (in->mode & 0xF000) != 0x4000 || in->size == 0) return true;
    if (in->size > 64u * 1024u * 1024u) return false;

    std::vector<uint8_t> data(in->size);
    if (!readAt(in->dataOffset, data.data(), data.size())) return false;

    size_t off = 0;
    while (off + 4 <= data.size()) {
        uint32_t nameLen = 0;
        std::memcpy(&nameLen, data.data() + off, 4);
        off += 4;
        if (nameLen == 0 || nameLen > 255 || off + nameLen + 8 > data.size()) return false;
        const char* nameBegin = reinterpret_cast<const char*>(data.data() + off);
        std::string name(nameBegin, nameLen);
        off += nameLen;
        while (!name.empty() && name.back() == '\0') name.pop_back();
        uint32_t child = 0, flags = 0;
        std::memcpy(&child, data.data() + off, 4);
        std::memcpy(&flags, data.data() + off + 4, 4);
        off += 8;
        out.push_back({name, child, flags});
    }
    return true;
}

bool FlatImage::readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                         size_t& read) const {
    read = 0;
    const FlatInode* in = inode(ino);
    if (in == nullptr || (in->mode & 0xF000) == 0x4000) return false;
    if (offset >= in->size) return true;
    uint64_t available = in->size - offset;
    size_t want = static_cast<size_t>(std::min<uint64_t>(length, available));
    if (!readAt(static_cast<uint64_t>(in->dataOffset) + offset, buffer, want)) return false;
    read = want;
    return true;
}
