#pragma once
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <io.h>
#include <fcntl.h>
#include <filesystem>
#include <string>

inline std::string TemporaryLeaf() {
    static std::atomic<unsigned long> serial{0};
    return ".vee-" + std::to_string(GetCurrentProcessId()) + "-" +
           std::to_string(GetTickCount64()) + "-" + std::to_string(++serial);
}

// Create exclusively alongside the destination. Never truncate the old file.
class StagedFile {
    std::wstring target, temp;
    FILE* stream = nullptr;
public:
    explicit StagedFile(const std::filesystem::path& path) : target(path.wstring()) {
        temp = (path.parent_path() / TemporaryLeaf()).wstring();
        HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) { temp.clear(); return; }
        int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), _O_BINARY | _O_WRONLY);
        if (fd < 0) { CloseHandle(h); return; }
        stream = _fdopen(fd, "wb");
        if (!stream) _close(fd);
    }
    StagedFile(const StagedFile&) = delete;
    StagedFile& operator=(const StagedFile&) = delete;
    FILE* get() const { return stream; }
    bool commit() {
        if (!stream || fflush(stream) || _commit(_fileno(stream))) return false;
        int rc = fclose(stream);
        stream = nullptr;
        if (rc || !MoveFileExW(temp.c_str(), target.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
        temp.clear();
        return true;
    }
    ~StagedFile() {
        if (stream) fclose(stream);
        if (!temp.empty()) DeleteFileW(temp.c_str());
    }
};
