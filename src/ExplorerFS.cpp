#include "ExplorerFS.h"

#include <algorithm>

std::string ExplorerFS::Describe() const {
    switch (m_kind) {
    case Kind::Aow:  return "GameLoop AOW rootfs: " + m_aow.GetRoot();
    case Kind::Ext4: return "ext4 image: " + m_vhd.GetVHDPath();
    default:         return "No filesystem open";
    }
}

bool ExplorerFS::OpenVHD(const std::string& path) {
    // AOW rootfs is a directory, not a VHD image.
    if (AOWManager::LooksLikeAowRoot(path)) return OpenAow(path);
    m_aow.Close();
    if (!m_vhd.OpenVHD(path)) {
        m_lastError = m_vhd.GetLastError();
        return false;
    }
    m_kind = Kind::Ext4;
    m_lastError.clear();
    return true;
}

bool ExplorerFS::OpenAow(const std::string& root) {
    std::string err;
    if (!m_aow.Open(root, err)) {
        SetError(err);
        return false;
    }
    m_vhd.CloseVHD();
    m_kind = Kind::Aow;
    m_lastError.clear();
    return true;
}

void ExplorerFS::CloseVHD() {
    if (IsAow()) m_aow.Close();
    else m_vhd.CloseVHD();
    m_kind = Kind::None;
    m_lastError.clear();
}

bool ExplorerFS::IsOpen() const {
    return IsAow() ? m_aow.IsOpen() : m_vhd.IsOpen();
}

std::string ExplorerFS::GetVHDPath() const {
    return IsAow() ? m_aow.GetRoot() : m_vhd.GetVHDPath();
}

std::string ExplorerFS::GetLastError() const {
    if (m_kind == Kind::Aow) return m_aow.GetLastError();
    if (m_kind == Kind::Ext4) return m_vhd.GetLastError();
    return m_lastError;
}

std::vector<PartitionInfo> ExplorerFS::GetPartitions() const {
    if (IsAow()) {
        // A single synthetic partition; the AOW rootfs is already mounted.
        return std::vector<PartitionInfo>{{0, 0, 0, true}};
    }
    return m_vhd.GetPartitions();
}

bool ExplorerFS::MountExt4Partition(int idx) {
    if (IsAow()) return true;
    return m_vhd.MountExt4Partition(idx);
}

void ExplorerFS::UnmountExt4() {
    if (!IsAow()) m_vhd.UnmountExt4();
}

bool ExplorerFS::IsExt4Mounted() const {
    if (IsAow()) return m_aow.IsOpen();
    return m_vhd.IsExt4Mounted();
}

int ExplorerFS::GetMountedPartitionIndex() const {
    return IsAow() ? 0 : m_vhd.GetMountedPartitionIndex();
}

bool ExplorerFS::FileExists(const std::string& p) {
    return IsAow() ? m_aow.FileExists(p) : m_vhd.FileExists(p);
}

bool ExplorerFS::DeleteRecursive(const std::string& p) {
    return IsAow() ? m_aow.DeleteRecursive(p) : m_vhd.DeleteRecursive(p);
}

bool ExplorerFS::CopyFileFromHost(const std::string& h, const std::string& e,
                                  ProgressCallback cb) {
    return IsAow() ? m_aow.CopyFileFromHost(h, e, cb)
                   : m_vhd.CopyFileFromHost(h, e, cb);
}

bool ExplorerFS::CopyFileToHost(const std::string& e, const std::string& h,
                                ProgressCallback cb) {
    return IsAow() ? m_aow.CopyFileToHost(e, h, cb)
                   : m_vhd.CopyFileToHost(e, h, cb);
}

bool ExplorerFS::ExportRecursive(const std::string& e, const std::string& h,
                                 ProgressCallback cb) {
    return IsAow() ? m_aow.ExportRecursive(e, h, cb)
                   : m_vhd.ExportRecursive(e, h, cb);
}

bool ExplorerFS::ImportRecursive(const std::string& h, const std::string& e,
                                 ProgressCallback cb) {
    return IsAow() ? m_aow.ImportRecursive(h, e, cb)
                   : m_vhd.ImportRecursive(h, e, cb);
}

uint64_t ExplorerFS::GetExt4SizeRecursive(const std::string& p) {
    return IsAow() ? m_aow.GetSizeRecursive(p) : m_vhd.GetExt4SizeRecursive(p);
}

uint64_t ExplorerFS::GetHostSizeRecursive(const std::string& p) {
    return AOWManager::GetHostSizeRecursive(p);
}

bool ExplorerFS::CopyInternal(const std::string& s, const std::string& d) {
    return IsAow() ? m_aow.CopyInternal(s, d) : m_vhd.CopyInternal(s, d);
}

bool ExplorerFS::Rename(const std::string& o, const std::string& n) {
    return IsAow() ? m_aow.Rename(o, n) : m_vhd.Rename(o, n);
}

bool ExplorerFS::ListDirectoryInfo(const std::string& path,
                                   std::vector<FileInfo>& entries) {
    return IsAow() ? m_aow.ListDirectoryInfo(path, entries)
                   : m_vhd.ListDirectoryInfo(path, entries);
}

bool ExplorerFS::ListDirectory(const std::string& path,
                               std::vector<std::string>& entries) {
    return IsAow() ? m_aow.ListDirectory(path, entries)
                   : m_vhd.ListDirectory(path, entries);
}

uint64_t ExplorerFS::GetFileSize(const std::string& path, bool* ok) {
    return IsAow() ? m_aow.GetFileSize(path, ok) : m_vhd.GetFileSize(path, ok);
}

bool ExplorerFS::SetFilePermissions(const std::string& path, uint32_t mode) {
    return IsAow() ? m_aow.SetFilePermissions(path, mode)
                   : m_vhd.SetFilePermissions(path, mode);
}

bool ExplorerFS::SetFileOwner(const std::string& path, uint32_t uid, uint32_t gid) {
    return IsAow() ? m_aow.SetFileOwner(path, uid, gid)
                   : m_vhd.SetFileOwner(path, uid, gid);
}

bool ExplorerFS::SetPermissionsRecursive(const std::string& path, uint32_t mode,
                                          bool recurse) {
    return IsAow() ? m_aow.SetPermissionsRecursive(path, mode, recurse)
                   : m_vhd.SetPermissionsRecursive(path, mode, recurse);
}

bool ExplorerFS::SetOwnerRecursive(const std::string& path, uint32_t uid,
                                   uint32_t gid, bool recurse) {
    return IsAow() ? m_aow.SetOwnerRecursive(path, uid, gid, recurse)
                   : m_vhd.SetOwnerRecursive(path, uid, gid, recurse);
}

bool ExplorerFS::MakeDirectory(const std::string& path) {
    return IsAow() ? m_aow.MakeDirectory(path) : m_vhd.MakeDirectory(path);
}

bool ExplorerFS::MakeFile(const std::string& path) {
    return IsAow() ? m_aow.MakeFile(path) : m_vhd.MakeFile(path);
}

bool ExplorerFS::GetInfo(const std::string& path, FileInfo& out) {
    return IsAow() ? m_aow.GetInfo(path, out) : m_vhd.GetFileInfo(path, out);
}

bool ExplorerFS::FlushNoLock() {
    return IsAow() ? m_aow.Flush() : m_vhd.FlushNoLock();
}
