#include "merged_fs.h"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <sstream>

static std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n,
                        nullptr, nullptr);
    return s;
}

static std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                                nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

static std::vector<std::string> splitPath(const std::string& path) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string::npos) end = path.size();
        std::string part = path.substr(start, end - start);
        if (!part.empty()) parts.push_back(part);
        if (end == path.size()) break;
        start = end + 1;
    }
    return parts;
}

static uint32_t nowUnix() {
    return static_cast<uint32_t>(std::time(nullptr));
}

bool MergedFS::init(const std::wstring& root, std::string& err) {
    if (!flat_.open(root + L"\\rootfs.bin", err)) return false;
    if (!overlay_.load(root, err)) return false;
    root_ = root;
    return true;
}

bool MergedFS::stat(uint64_t ino, NodeInfo& out) const {
    const OverlayInode* ov = overlay_.get(ino);
    if (ov != nullptr) {
        out.ino = ino;
        out.mode = ov->mode;
        out.uid = ov->owner;
        out.gid = ov->group;
        out.nlink = ov->linkCount;
        out.ctime = ov->ctime;
        out.mtime = ov->mtime;
        out.atime = ov->atime;
        out.size = ov->size;
        return true;
    }
    const FlatInode* in = flat_.inode(ino);
    if (in == nullptr) return false;
    out.ino = ino;
    out.mode = in->mode;
    out.uid = in->uid;
    out.gid = in->gid;
    out.nlink = in->nlink;
    out.ctime = in->ctime;
    out.mtime = in->mtime;
    out.atime = in->atime;
    out.size = in->size;
    return true;
}

bool MergedFS::readDir(uint64_t ino, std::vector<MergedDirEntry>& out) const {
    NodeInfo ni;
    if (!stat(ino, ni) || !ni.isDir()) return false;

    std::vector<MergedDirEntry> result;
    std::vector<FlatDirEntry> base;
    if (flat_.inode(ino) != nullptr) flat_.readDir(ino, base);
    for (const FlatDirEntry& e : base) result.push_back({e.name, e.ino});

    std::vector<OverlayDirEntry> extra;
    overlay_.readDir(ino, extra);
    for (const OverlayDirEntry& e : extra) {
        auto it = std::find_if(result.begin(), result.end(),
                               [&](const MergedDirEntry& x) { return x.name == e.name; });
        if (it != result.end())
            it->ino = e.ino;
        else
            result.push_back({e.name, e.ino});
    }
    out = result;
    return true;
}

bool MergedFS::readFile(uint64_t ino, uint64_t offset, void* buffer, size_t length,
                        size_t& read) const {
    if (overlay_.has(ino)) return overlay_.readFile(ino, offset, buffer, length, read);
    return flat_.readFile(ino, offset, buffer, length, read);
}

bool MergedFS::walk(const std::vector<std::string>& parts, size_t index, uint64_t current,
                    std::vector<uint64_t>& stack, uint64_t& out, int depth) const {
    if (depth > 16) return false;
    if (index >= parts.size()) {
        out = current;
        return true;
    }

    const std::string& part = parts[index];
    if (part.empty() || part == ".") return walk(parts, index + 1, current, stack, out, depth);
    if (part == "..") {
        if (stack.size() <= 1) return walk(parts, index + 1, 0, stack, out, depth);
        stack.pop_back();
        return walk(parts, index + 1, stack.back(), stack, out, depth);
    }

    std::vector<MergedDirEntry> entries;
    if (!readDir(current, entries)) return false;
    auto it = std::find_if(entries.begin(), entries.end(),
                           [&](const MergedDirEntry& e) { return e.name == part; });
    if (it == entries.end()) return false;
    uint64_t child = it->ino;

    NodeInfo ni;
    if (!stat(child, ni)) return false;
    if (ni.isSymlink()) {
        std::string target;
        if (overlay_.has(child)) {
            target = overlay_.symlinkTarget(child);
        } else {
            std::vector<char> buf(static_cast<size_t>(std::min<uint64_t>(ni.size, 65536)) + 1);
            size_t got = 0;
            if (!readFile(child, 0, buf.data(), buf.size() - 1, got)) return false;
            buf[got] = '\0';
            target = buf.data();
        }
        while (!target.empty() && (target.back() == '\r' || target.back() == '\n'))
            target.pop_back();
        std::vector<std::string> tparts = splitPath(target);
        std::vector<uint64_t> tstack;
        if (!target.empty() && target[0] == '/')
            tstack.push_back(0);
        else
            tstack = stack;
        uint64_t resolved = 0;
        if (!walk(tparts, 0, tstack.back(), tstack, resolved, depth + 1)) return false;
        if (index + 1 >= parts.size()) {
            out = resolved;
            return true;
        }
        return walk(parts, index + 1, resolved, tstack, out, depth + 1);
    }

    stack.push_back(child);
    return walk(parts, index + 1, child, stack, out, depth);
}

bool MergedFS::resolve(const std::wstring& dosPath, uint64_t& ino, std::string& err) const {
    std::string p = toUtf8(dosPath);
    std::replace(p.begin(), p.end(), '\\', '/');
    std::vector<std::string> parts = splitPath(p);
    std::vector<uint64_t> stack;
    stack.push_back(0);
    if (!walk(parts, 0, 0, stack, ino, 0)) {
        err = "path not found: " + p;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- writes

bool MergedFS::parentAndName(const std::wstring& dosPath, uint64_t& parentIno,
                             std::string& name) const {
    std::string p = toUtf8(dosPath);
    std::replace(p.begin(), p.end(), '\\', '/');
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    size_t slash = p.rfind('/');
    std::string parentPath = (slash == std::string::npos) ? "/" : p.substr(0, slash);
    if (parentPath.empty()) parentPath = "/";
    name = (slash == std::string::npos) ? p : p.substr(slash + 1);
    if (name.empty()) return false;
    std::string err;
    return resolve(fromUtf8(parentPath), parentIno, err);
}

bool MergedFS::exists(const std::wstring& dosPath) const {
    uint64_t ino = 0;
    std::string err;
    return resolve(dosPath, ino, err);
}

bool MergedFS::ensureMaterialized(uint64_t ino) {
    if (overlay_.has(ino)) return true;
    NodeInfo ni;
    if (!stat(ino, ni)) return false;

    OverlayMeta meta;
    meta.mode = ni.mode;
    meta.owner = ni.uid;
    meta.group = ni.gid;
    meta.linkCount = ni.nlink ? ni.nlink : 1;
    meta.ctime = ni.ctime;
    meta.mtime = ni.mtime;
    meta.atime = ni.atime;
    if (!overlay_.createEmpty(ino, meta)) return false;

    bool ok = false;
    if (ni.isDir()) {
        std::vector<FlatDirEntry> base;
        if (flat_.readDir(ino, base)) {
            std::vector<OverlayDirEntry> entries;
            for (const auto& e : base) entries.push_back({e.name, e.ino});
            ok = overlay_.writeDir(ino, entries);
        }
    } else {
        ok = overlay_.replaceData(ino, [&](FILE* out) {
            std::vector<char> buf(256 * 1024);
            for (uint64_t off = 0; off < ni.size;) {
                size_t want = (size_t)std::min<uint64_t>(buf.size(), ni.size - off);
                size_t got = 0;
                if (!flat_.readFile(ino, off, buf.data(), want, got) || got != want ||
                    fwrite(buf.data(), 1, got, out) != got) return false;
                off += got;
            }
            return true;
        });
    }
    if (!ok) overlay_.removeInode(ino);
    return ok;
}

bool MergedFS::replaceFile(uint64_t ino, const std::function<bool(FILE*)>& writer) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    NodeInfo ni;
    if (!stat(ino, ni) || !ni.isFile() || !ensureMaterialized(ino)) return false;
    if (!overlay_.replaceData(ino, writer)) return false;
    OverlayMeta meta;
    if (!overlay_.readMeta(ino, meta)) return false;
    meta.mtime = nowUnix();
    return overlay_.writeMeta(ino, meta);
}

bool MergedFS::writeParentEntry(uint64_t parentIno, const std::string& name,
                                uint64_t childIno) {
    if (!ensureMaterialized(parentIno)) return false;
    std::vector<OverlayDirEntry> entries;
    if (!overlay_.readDir(parentIno, entries)) return false;
    auto it = std::find_if(entries.begin(), entries.end(),
                           [&](const OverlayDirEntry& e) { return e.name == name; });
    if (it != entries.end())
        it->ino = childIno;
    else
        entries.push_back({name, childIno});
    return overlay_.writeDir(parentIno, entries);
}

bool MergedFS::removeParentEntry(uint64_t parentIno, const std::string& name) {
    if (!ensureMaterialized(parentIno)) return false;
    std::vector<OverlayDirEntry> entries;
    if (!overlay_.readDir(parentIno, entries)) return false;
    auto it = std::find_if(entries.begin(), entries.end(),
                           [&](const OverlayDirEntry& e) { return e.name == name; });
    if (it == entries.end()) return true;
    entries.erase(it);
    return overlay_.writeDir(parentIno, entries);
}

bool MergedFS::createNode(const std::wstring& dosPath, bool directory, uint64_t& ino) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    uint64_t parentIno = 0;
    std::string name;
    if (!parentAndName(dosPath, parentIno, name)) return false;
    NodeInfo parent;
    if (!stat(parentIno, parent) || !parent.isDir()) return false;
    if (!ensureMaterialized(parentIno)) return false;

    std::vector<MergedDirEntry> entries;
    if (!readDir(parentIno, entries)) return false;
    for (const MergedDirEntry& e : entries) {
        if (e.name == name) return false;  // already exists
    }

    if (!overlay_.allocateInode(ino)) return false;
    OverlayMeta meta;
    meta.mode = directory ? 040755u : 0100644u;
    meta.owner = 0;
    meta.group = 0;
    meta.linkCount = 1;
    meta.ctime = meta.mtime = meta.atime = nowUnix();
    if (!overlay_.createEmpty(ino, meta)) return false;
    if (directory) {
        std::vector<OverlayDirEntry> empty;
        if (!overlay_.writeDir(ino, empty)) return false;
    }
    if (!writeParentEntry(parentIno, name, ino)) return false;
    return true;
}

bool MergedFS::writeData(uint64_t ino, uint64_t offset, const void* buffer, size_t length) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (!ensureMaterialized(ino)) return false;
    NodeInfo ni;
    if (!stat(ino, ni) || ni.isDir()) return false;
    if (!overlay_.writeData(ino, offset, buffer, length)) return false;
    OverlayMeta meta;
    if (overlay_.readMeta(ino, meta)) {
        meta.mtime = nowUnix();
        overlay_.writeMeta(ino, meta);
    }
    return true;
}

bool MergedFS::truncate(uint64_t ino, uint64_t size) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (!ensureMaterialized(ino)) return false;
    NodeInfo ni;
    if (!stat(ino, ni) || ni.isDir()) return false;
    if (!overlay_.truncate(ino, size)) return false;
    OverlayMeta meta;
    if (overlay_.readMeta(ino, meta)) {
        meta.mtime = nowUnix();
        overlay_.writeMeta(ino, meta);
    }
    return true;
}

bool MergedFS::deleteNode(const std::wstring& dosPath) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    uint64_t ino = 0, parentIno = 0;
    std::string name;
    std::string err;
    if (!resolve(dosPath, ino, err)) return false;
    if (!parentAndName(dosPath, parentIno, name)) return false;
    if (!removeParentEntry(parentIno, name)) return false;
    return overlay_.removeInode(ino);
}

bool MergedFS::renameNode(const std::wstring& from, const std::wstring& to) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    uint64_t ino = 0, fromParent = 0, toParent = 0;
    std::string fromName, toName;
    std::string err;
    if (!resolve(from, ino, err)) return false;
    if (!parentAndName(from, fromParent, fromName)) return false;
    if (!parentAndName(to, toParent, toName)) return false;
    NodeInfo dstParent;
    if (!stat(toParent, dstParent) || !dstParent.isDir()) return false;
    if (!ensureMaterialized(fromParent) || !ensureMaterialized(toParent)) return false;
    if (!removeParentEntry(fromParent, fromName)) return false;
    return writeParentEntry(toParent, toName, ino);
}

bool MergedFS::setTimes(uint64_t ino, uint32_t ctime, uint32_t mtime, uint32_t atime) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (!ensureMaterialized(ino)) return false;
    OverlayMeta meta;
    if (!overlay_.readMeta(ino, meta)) return false;
    meta.ctime = ctime;
    meta.mtime = mtime;
    meta.atime = atime;
    return overlay_.writeMeta(ino, meta);
}

bool MergedFS::setMode(uint64_t ino, uint32_t mode) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (!ensureMaterialized(ino)) return false;
    OverlayMeta meta;
    if (!overlay_.readMeta(ino, meta)) return false;
    meta.mode = mode;
    return overlay_.writeMeta(ino, meta);
}

bool MergedFS::setOwner(uint64_t ino, uint32_t owner, uint32_t group) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (!ensureMaterialized(ino)) return false;
    OverlayMeta meta;
    if (!overlay_.readMeta(ino, meta)) return false;
    meta.owner = owner;
    meta.group = group;
    return overlay_.writeMeta(ino, meta);
}
