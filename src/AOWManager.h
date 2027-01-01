/* AOW rootfs backend for Virtual Ext4 Explorer.
 *
 * Wraps the FLAT + overlay filesystem from AOWExplorer (GameLoop's
 * AOW_Rootfs_100 directory) behind the same operations the GUI uses for
 * ext4 images.  The on-disk format was reverse engineered in AOWExplorer;
 * the parser/overlay code lives in src/aow/ so this EXE stays self-contained.
 */
#ifndef AOW_MANAGER_H
#define AOW_MANAGER_H

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "VHDManager.h"
#include "aow/merged_fs.h"

class AOWManager {
public:
    AOWManager();
    ~AOWManager();

    AOWManager(const AOWManager&) = delete;
    AOWManager& operator=(const AOWManager&) = delete;

    // root: directory containing rootfs.bin (e.g. ...\AOW_Rootfs_100).
    // Empty root auto-detects GameLoop via the registry.
    bool Open(const std::string& root, std::string& err);
    void Close();
    bool IsOpen() const { return m_fs != nullptr; }
    std::string GetRoot() const { std::lock_guard<std::recursive_mutex> lock(m_mutex);
                                  return m_root; }
    std::string GetLastError() const { std::lock_guard<std::recursive_mutex> lock(m_mutex);
                                       return m_lastError; }

    MergedFS& Fs() { return *m_fs; }
    const MergedFS& Fs() const { return *m_fs; }

    // Same surface as the ext4 manager (paths are '/' separated).
    bool FileExists(const std::string& path);
    bool ListDirectoryInfo(const std::string& path, std::vector<FileInfo>& entries);
    bool ListDirectory(const std::string& path, std::vector<std::string>& entries);
    uint64_t GetFileSize(const std::string& path, bool* ok = nullptr);
    bool DeleteRecursive(const std::string& path);
    bool MakeDirectory(const std::string& path);
    bool MakeFile(const std::string& path);
    bool GetInfo(const std::string& path, FileInfo& out);
    bool Rename(const std::string& from, const std::string& to);
    bool CopyInternal(const std::string& src, const std::string& dst);
    bool CopyFileFromHost(const std::string& host, const std::string& dest,
                          ProgressCallback cb = nullptr);
    bool CopyFileToHost(const std::string& src, const std::string& host,
                        ProgressCallback cb = nullptr);
    bool ExportRecursive(const std::string& src, const std::string& host,
                         ProgressCallback cb = nullptr);
    bool ImportRecursive(const std::string& host, const std::string& dest,
                         ProgressCallback cb = nullptr);
    uint64_t GetSizeRecursive(const std::string& path);
    static uint64_t GetHostSizeRecursive(const std::string& path);

    bool SetFilePermissions(const std::string& path, uint32_t mode);
    bool SetFileOwner(const std::string& path, uint32_t uid, uint32_t gid);
    bool SetPermissionsRecursive(const std::string& path, uint32_t mode, bool recurse);
    bool SetOwnerRecursive(const std::string& path, uint32_t uid, uint32_t gid,
                           bool recurse);
    bool Flush() { return true; } // overlay writes are already on disk

    template <typename F>
    auto WithLock(F&& f) -> decltype(f()) {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return f();
    }

    // True if `path` looks like an AOW rootfs directory.
    static bool LooksLikeAowRoot(const std::string& path);
    // GameLoop registry auto-detection (AOW_Rootfs_100 / _101 / ...).
    static std::string DetectRoot();

    static std::wstring ToWide(const std::string& s);
    static std::string ToUtf8(const std::wstring& w);
    static std::string Normalize(const std::string& p); // leading '/', '/' separators

private:
    bool Resolve(const std::string& path, uint64_t& ino);
    bool WriteHostToNode(const std::string& dest, FILE* hf, ProgressCallback cb);
    void SetError(const std::string& e) { m_lastError = e; }

    std::unique_ptr<MergedFS> m_fs;
    std::string m_root;
    std::string m_lastError;
    mutable std::recursive_mutex m_mutex;
};

#endif // AOW_MANAGER_H
