#ifndef EXPLORER_FS_H
#define EXPLORER_FS_H

#include <string>
#include <utility>
#include <vector>

#include "AOWManager.h"
#include "VHDManager.h"

// Thin façade that lets the GUI talk to either backend with the same calls.
// The member is still named `vhd` in ExplorerApp, so existing code keeps working.
class ExplorerFS {
public:
    enum class Kind { None, Ext4, Aow };

    Kind GetKind() const { return m_kind; }
    bool IsExt4() const { return m_kind == Kind::Ext4; }
    bool IsAow() const { return m_kind == Kind::Aow; }
    std::string Describe() const;

    VHDManager& Ext4() { return m_vhd; }
    AOWManager& Aow() { return m_aow; }
    const AOWManager& Aow() const { return m_aow; }

    // Opening: a directory with rootfs.bin is treated as an AOW rootfs,
    // everything else goes through the existing VHD/ext4 path.
    bool OpenVHD(const std::string& path);
    bool OpenAow(const std::string& root);

    void CloseVHD();
    bool IsOpen() const;
    std::string GetVHDPath() const;
    std::string GetLastError() const;

    std::vector<PartitionInfo> GetPartitions() const;
    bool MountExt4Partition(int idx);
    void UnmountExt4();
    bool IsExt4Mounted() const;
    int GetMountedPartitionIndex() const;

    bool FileExists(const std::string& path);
    bool DeleteRecursive(const std::string& path);
    bool CopyFileFromHost(const std::string& host, const std::string& dest,
                          ProgressCallback cb = nullptr);
    bool CopyFileToHost(const std::string& src, const std::string& host,
                        ProgressCallback cb = nullptr);
    bool ExportRecursive(const std::string& src, const std::string& host,
                         ProgressCallback cb = nullptr);
    bool ImportRecursive(const std::string& host, const std::string& dest,
                         ProgressCallback cb = nullptr);
    uint64_t GetExt4SizeRecursive(const std::string& path);
    uint64_t GetHostSizeRecursive(const std::string& path);
    bool CopyInternal(const std::string& src, const std::string& dst);
    bool Rename(const std::string& from, const std::string& to);
    bool ListDirectoryInfo(const std::string& path, std::vector<FileInfo>& entries);
    bool ListDirectory(const std::string& path, std::vector<std::string>& entries);
    uint64_t GetFileSize(const std::string& path, bool* ok = nullptr);
    bool SetFilePermissions(const std::string& path, uint32_t mode);
    bool SetFileOwner(const std::string& path, uint32_t uid, uint32_t gid);
    bool SetPermissionsRecursive(const std::string& path, uint32_t mode, bool recurse);
    bool SetOwnerRecursive(const std::string& path, uint32_t uid, uint32_t gid,
                           bool recurse);
    bool MakeDirectory(const std::string& path);
    bool MakeFile(const std::string& path);
    bool GetInfo(const std::string& path, FileInfo& out);
    bool FlushNoLock();



private:
    void SetError(const std::string& e) { m_lastError = e; }

    VHDManager m_vhd;
    AOWManager m_aow;
    Kind m_kind = Kind::None;
    std::string m_lastError;
};

#endif // EXPLORER_FS_H
