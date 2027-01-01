#include "AOWManager.h"

#include <algorithm>
#include <cstdio>
#include "StagedFile.h"
#include <cstring>

AOWManager::AOWManager() = default;
AOWManager::~AOWManager() = default;

// ------------------------------------------------------------- path helpers

std::wstring AOWManager::ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string AOWManager::ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr,
                        nullptr);
    return s;
}

std::string AOWManager::Normalize(const std::string& p) {
    std::string s = p;
    std::replace(s.begin(), s.end(), '\\', '/');
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    if (s.empty() || s.front() != '/') s = "/" + s;
    return s;
}

static std::string Join(const std::string& dir, const std::string& name) {
    return dir + (dir.size() == 1 && dir.back() == '/' ? "" : "/") + name;
}

bool AOWManager::LooksLikeAowRoot(const std::string& path) {
    if (path.empty()) return false;
    std::string probe = path;
    while (probe.size() > 1 && (probe.back() == '\\' || probe.back() == '/'))
        probe.pop_back();
    std::string f = probe + "\\rootfs.bin";
    return GetFileAttributesA(f.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string AOWManager::DetectRoot() {
    static const wchar_t* kViews[] = {
        L"SOFTWARE\\WOW6432Node\\Tencent\\MobileGamePC\\",
        L"SOFTWARE\\Tencent\\MobileGamePC\\",
    };
    for (const wchar_t* view : kViews) {
        for (int ver = 100; ver <= 110; ++ver) {
            wchar_t sub[256];
            swprintf_s(sub, L"%sAOW_Rootfs_%d", view, ver);
            HKEY key = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sub, 0, KEY_READ, &key) != ERROR_SUCCESS)
                continue;
            wchar_t val[MAX_PATH] = {0};
            DWORD len = sizeof(val);
            DWORD type = 0;
            LONG rc = RegQueryValueExW(key, L"InstallPath", nullptr, &type,
                                       (BYTE*)val, &len);
            RegCloseKey(key);
            if (rc != ERROR_SUCCESS || type != REG_SZ) continue;
            std::string root = ToUtf8(val);
            if (LooksLikeAowRoot(root)) return root;
            // Some installs point one level above the AOW_Rootfs_* folder.
            std::string child = root + "\\AOW_Rootfs_" + std::to_string(ver);
            if (LooksLikeAowRoot(child)) return child;
        }
    }
    return {};
}

// ---------------------------------------------------------------- lifecycle

bool AOWManager::Open(const std::string& root, std::string& err) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::string r = root;
    if (r.empty()) {
        r = DetectRoot();
        if (r.empty()) {
            err = "GameLoop AOW rootfs not found (registry auto-detect failed). "
                  "Choose the AOW_Rootfs folder manually.";
            return false;
        }
    }
    if (!LooksLikeAowRoot(r)) {
        err = "Not an AOW rootfs folder (rootfs.bin missing): " + r;
        return false;
    }
    auto fs = std::make_unique<MergedFS>();
    if (!fs->init(ToWide(r), err)) return false;
    m_fs = std::move(fs);
    m_root = r;
    m_lastError.clear();
    return true;
}

void AOWManager::Close() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_fs.reset(); // FlatImage destructor closes rootfs.bin
    m_root.clear();
}

bool AOWManager::Resolve(const std::string& path, uint64_t& ino) {
    if (!m_fs) { m_lastError = "No AOW rootfs open"; return false; }
    std::string err;
    if (!m_fs->resolve(ToWide(Normalize(path)), ino, err)) {
        m_lastError = err;
        return false;
    }
    return true;
}

// ------------------------------------------------------------------- reads

bool AOWManager::FileExists(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    return Resolve(path, ino);
}

bool AOWManager::ListDirectoryInfo(const std::string& path,
                                   std::vector<FileInfo>& entries) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    entries.clear();
    uint64_t ino = 0;
    if (!Resolve(path, ino)) return false;
    std::vector<MergedDirEntry> dirs;
    if (!m_fs->readDir(ino, dirs)) {
        m_lastError = "Not a directory: " + path;
        return false;
    }
    for (const auto& e : dirs) {
        if (e.name == "." || e.name == "..") continue;
        NodeInfo ni;
        if (!m_fs->stat(e.ino, ni)) continue;
        FileInfo fi;
        fi.name = e.name;
        fi.is_dir = ni.isDir();
        fi.size = ni.size;
        fi.mode = ni.mode;
        fi.uid = ni.uid;
        fi.gid = ni.gid;
        entries.push_back(fi);
    }
    return true;
}

bool AOWManager::ListDirectory(const std::string& path,
                               std::vector<std::string>& entries) {
    std::vector<FileInfo> info;
    if (!ListDirectoryInfo(path, info)) return false;
    entries.clear();
    for (const auto& e : info) entries.push_back(e.name);
    return true;
}

uint64_t AOWManager::GetFileSize(const std::string& path, bool* ok) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    NodeInfo ni;
    if (!Resolve(path, ino) || !m_fs->stat(ino, ni)) {
        if (ok) *ok = false;
        return 0;
    }
    if (ok) *ok = true;
    return ni.size;
}

uint64_t AOWManager::GetSizeRecursive(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<FileInfo> entries;
    uint64_t total = 0;
    if (ListDirectoryInfo(path, entries)) {
        for (const auto& e : entries) {
            total += e.is_dir ? GetSizeRecursive(Join(path, e.name)) : e.size;
        }
    } else {
        uint64_t ino = 0;
        NodeInfo ni;
        if (Resolve(path, ino) && m_fs->stat(ino, ni)) total = ni.size;
    }
    return total;
}

uint64_t AOWManager::GetHostSizeRecursive(const std::string& path) {
    DWORD attr = GetFileAttributesA(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return 0;
        LARGE_INTEGER li{};
        GetFileSizeEx(h, &li);
        CloseHandle(h);
        return (uint64_t)li.QuadPart;
    }
    uint64_t total = 0;
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA((path + "\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;
    do {
        std::string n = fd.cFileName;
        if (n == "." || n == "..") continue;
        std::string sub = path + "\\" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            total += GetHostSizeRecursive(sub);
        else
            total += ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
    return total;
}

// ------------------------------------------------------------------- writes

bool AOWManager::MakeDirectory(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_fs) { m_lastError = "No AOW rootfs open"; return false; }
    uint64_t ino = 0;
    if (!m_fs->createNode(ToWide(Normalize(path)), true, ino)) {
        m_lastError = "Cannot create directory: " + path;
        return false;
    }
    return true;
}

bool AOWManager::MakeFile(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_fs) { m_lastError = "No AOW rootfs open"; return false; }
    uint64_t ino = 0;
    if (!m_fs->createNode(ToWide(Normalize(path)), false, ino)) {
        m_lastError = "Cannot create file: " + path;
        return false;
    }
    return true;
}

bool AOWManager::GetInfo(const std::string& path, FileInfo& out) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    if (!Resolve(path, ino)) return false;
    NodeInfo ni;
    if (!m_fs->stat(ino, ni)) {
        m_lastError = "Cannot stat: " + path;
        return false;
    }
    std::string p = Normalize(path);
    size_t slash = p.find_last_of('/');
    out.name = (slash == std::string::npos) ? p : p.substr(slash + 1);
    out.is_dir = ni.isDir();
    out.size = ni.isDir() ? 0 : ni.size;
    out.mode = ni.mode;
    out.uid = ni.uid;
    out.gid = ni.gid;
    return true;
}

bool AOWManager::Rename(const std::string& from, const std::string& to) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_fs) { m_lastError = "No AOW rootfs open"; return false; }
    if (!m_fs->renameNode(ToWide(Normalize(from)), ToWide(Normalize(to)))) {
        m_lastError = "Cannot rename '" + from + "' to '" + to + "'";
        return false;
    }
    return true;
}

bool AOWManager::DeleteRecursive(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    if (!Resolve(path, ino)) return false;
    NodeInfo ni;
    if (!m_fs->stat(ino, ni)) return false;
    if (ni.isDir()) {
        std::vector<MergedDirEntry> entries;
        if (m_fs->readDir(ino, entries)) {
            for (const auto& e : entries) {
                if (e.name == "." || e.name == "..") continue;
                if (!DeleteRecursive(Join(path, e.name))) return false;
            }
        }
    }
    if (!m_fs->deleteNode(ToWide(Normalize(path)))) {
        m_lastError = "Cannot delete: " + path;
        return false;
    }
    return true;
}

bool AOWManager::CopyInternal(const std::string& src, const std::string& dst) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t sino = 0;
    if (!Resolve(src, sino)) return false;
    NodeInfo ni;
    if (!m_fs->stat(sino, ni) || ni.isDir()) {
        m_lastError = "Source is not a file: " + src;
        return false;
    }
    uint64_t dino = 0;
    bool existed = Resolve(dst, dino);
    if (!existed && !m_fs->createNode(ToWide(Normalize(dst)), false, dino)) {
        m_lastError = "Cannot create: " + dst;
        return false;
    }
    if (sino == dino) { m_lastError = "Source and destination are identical"; return false; }
    bool ok = m_fs->replaceFile(dino, [&](FILE* out) {
        std::vector<char> buf(256 * 1024);
        for (uint64_t off = 0; off < ni.size;) {
            size_t want = (size_t)std::min<uint64_t>(buf.size(), ni.size - off);
            size_t got = 0;
            if (!m_fs->readFile(sino, off, buf.data(), want, got) || got != want ||
                fwrite(buf.data(), 1, got, out) != got) return false;
            off += got;
        }
        return true;
    });
    if (!ok) {
        if (!existed) m_fs->deleteNode(ToWide(Normalize(dst)));
        m_lastError = "Cannot commit overlay copy: " + dst;
    }
    return ok;
}

bool AOWManager::WriteHostToNode(const std::string& dest, FILE* hf,
                                 ProgressCallback cb) {
    uint64_t dino = 0;
    bool existed = Resolve(dest, dino);
    if (!existed && !m_fs->createNode(ToWide(Normalize(dest)), false, dino)) {
        m_lastError = "Cannot create: " + dest;
        return false;
    }
    bool ok = m_fs->replaceFile(dino, [&](FILE* out) {
        std::vector<char> buf(256 * 1024);
        while (size_t n = fread(buf.data(), 1, buf.size(), hf)) {
            if (fwrite(buf.data(), 1, n, out) != n) return false;
            if (cb) cb(n);
        }
        return !ferror(hf);
    });
    if (!ok) m_lastError = "Cannot commit overlay import: " + dest;
    if (!ok && !existed) m_fs->deleteNode(ToWide(Normalize(dest)));
    return ok;
}

bool AOWManager::CopyFileFromHost(const std::string& h, const std::string& dest,
                                  ProgressCallback cb) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_fs) { m_lastError = "No AOW rootfs open"; return false; }
    FILE* hf = fopen(h.c_str(), "rb");
    if (!hf) {
        m_lastError = "Cannot open host file: " + h;
        return false;
    }
    bool ok = WriteHostToNode(dest, hf, cb);
    fclose(hf);
    return ok;
}

bool AOWManager::CopyFileToHost(const std::string& src, const std::string& h,
                                ProgressCallback cb) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    if (!Resolve(src, ino)) return false;
    NodeInfo ni;
    if (!m_fs->stat(ino, ni)) return false;
    StagedFile output(h);
    FILE* hf = output.get();
    if (!hf) {
        m_lastError = "Cannot create host file: " + h;
        return false;
    }
    const size_t chunk = 256 * 1024;
    std::vector<char> buf(chunk);
    uint64_t off = 0;
    bool ok = true;
    while (off < ni.size) {
        size_t want = (size_t)std::min<uint64_t>(chunk, ni.size - off);
        size_t got = 0;
        if (!m_fs->readFile(ino, off, buf.data(), want, got)) {
            m_lastError = "Read failed: " + src;
            ok = false;
            break;
        }
        if (got == 0 || fwrite(buf.data(), 1, got, hf) != got) {
            m_lastError = "Error writing host file: " + h;
            ok = false;
            break;
        }
        off += got;
        if (cb) cb(got);
    }
    if (ok && !output.commit()) {
        m_lastError = "Error committing host file: " + h;
        ok = false;
    }
    return ok;
}

bool AOWManager::ExportRecursive(const std::string& src, const std::string& h,
                                 ProgressCallback cb) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<FileInfo> entries;
    if (ListDirectoryInfo(src, entries)) {
        if (!CreateDirectoryA(h.c_str(), nullptr) &&
            ::GetLastError() != ERROR_ALREADY_EXISTS) {
            m_lastError = "Cannot create host dir: " + h;
            return false;
        }
        for (const auto& e : entries) {
            std::string sub_s = Join(src, e.name);
            std::string sub_h = h + "\\" + e.name;
            if (e.is_dir) {
                if (!ExportRecursive(sub_s, sub_h, cb)) return false;
            } else if (!CopyFileToHost(sub_s, sub_h, cb)) {
                return false;
            }
        }
        return true;
    }
    return CopyFileToHost(src, h, cb);
}

bool AOWManager::ImportRecursive(const std::string& h, const std::string& dest,
                                 ProgressCallback cb) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    DWORD attr = GetFileAttributesA(h.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        m_lastError = "Cannot access host path: " + h;
        return false;
    }
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        m_lastError = "Refusing to follow a reparse point: " + h;
        return false;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return CopyFileFromHost(h, dest, cb);

    uint64_t ino = 0;
    if (!Resolve(dest, ino) && !m_fs->createNode(ToWide(Normalize(dest)), true, ino)) {
        m_lastError = "Cannot create directory: " + dest;
        return false;
    }
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA((h + "\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        if (::GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        m_lastError = "Cannot enumerate directory: " + h;
        return false;
    }
    bool ok = true;
    do {
        std::string n = fd.cFileName;
        if (n == "." || n == "..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            m_lastError = "Refusing to follow a reparse point: " + h + "/" + n;
            ok = false;
            break;
        }
        std::string sub_h = h + "\\" + n;
        std::string sub_d = Join(dest, n);
        bool child = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                         ? ImportRecursive(sub_h, sub_d, cb)
                         : CopyFileFromHost(sub_h, sub_d, cb);
        if (!child) { ok = false; break; }
    } while (FindNextFileA(hFind, &fd));
    if (ok && ::GetLastError() != ERROR_NO_MORE_FILES) {
        m_lastError = "Directory enumeration interrupted: " + h;
        ok = false;
    }
    FindClose(hFind);
    return ok;
}

bool AOWManager::SetFilePermissions(const std::string& path, uint32_t mode) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    if (!Resolve(path, ino)) return false;
    NodeInfo ni;
    if (!m_fs->stat(ino, ni)) return false;
    // Preserve the file-type bits, like ext4_mode_set does.
    uint32_t full = (ni.mode & 0xF000u) | (mode & 0x0FFFu);
    if (!m_fs->setMode(ino, full)) {
        m_lastError = "Cannot set mode: " + path;
        return false;
    }
    return true;
}

bool AOWManager::SetFileOwner(const std::string& path, uint32_t uid, uint32_t gid) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    uint64_t ino = 0;
    if (!Resolve(path, ino)) return false;
    if (!m_fs->setOwner(ino, uid, gid)) {
        m_lastError = "Cannot set owner: " + path;
        return false;
    }
    return true;
}

bool AOWManager::SetPermissionsRecursive(const std::string& path, uint32_t mode,
                                          bool recurse) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!SetFilePermissions(path, mode)) return false;
    if (recurse) {
        std::vector<FileInfo> entries;
        if (ListDirectoryInfo(path, entries)) {
            for (const auto& e : entries) {
                std::string sub = Join(path, e.name);
                if (e.is_dir) SetPermissionsRecursive(sub, mode, true);
                else SetFilePermissions(sub, mode);
            }
        }
    }
    return true;
}

bool AOWManager::SetOwnerRecursive(const std::string& path, uint32_t uid,
                                   uint32_t gid, bool recurse) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!SetFileOwner(path, uid, gid)) return false;
    if (recurse) {
        std::vector<FileInfo> entries;
        if (ListDirectoryInfo(path, entries)) {
            for (const auto& e : entries) {
                std::string sub = Join(path, e.name);
                if (e.is_dir) SetOwnerRecursive(sub, uid, gid, true);
                else SetFileOwner(sub, uid, gid);
            }
        }
    }
    return true;
}
