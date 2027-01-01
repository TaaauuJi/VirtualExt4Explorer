#include "Cli.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "AOWManager.h"
#include "ExplorerFS.h"

namespace {


std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr,
                        nullptr);
    return s;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

bool IsFlag(const std::wstring& a) {
    return !a.empty() && a[0] == L'-';
}

std::string Join(const std::string& dir, const std::string& name) {
    return dir + (dir.size() == 1 && dir.back() == '/' ? "" : "/") + name;
}

void PrintHelp() {
    wprintf(L"Virtual Ext4 Explorer CLI\n"
            L"\n"
            L"Usage:\n"
            L"  VirtualExt4Explorer.exe --fs <path> <command> [args...]\n"
            L"\n"
            L"<path> is a VHD/VHDX/VDI/raw image (ext4) or a GameLoop AOW_Rootfs_*\n"
            L"folder (FLAT + overlay). --root/--vhd alias --fs; omit <path> to\n"
            L"auto-detect an installed AOW rootfs. Commands execute in the order\n"
            L"given, so e.g. --touch --chmod --stat works in one invocation.\n"
            L"\n"
            L"Commands:\n"
            L"  --info                       filesystem/partition/overlay info\n"
            L"  --dump [path]                tree listing (use --depth N; default 3)\n"
            L"  --stat <path>                mode / uid / gid / size / type\n"
            L"  --cat <path>                 print a file to stdout\n"
            L"  --export <src> <hostpath>    copy out (recursive for directories)\n"
            L"  --import <hostpath> <dest>   copy in  (recursive for directories)\n"
            L"  --copy <src> <dst>           copy inside the filesystem\n"
            L"  --move <src> <dst>           move/rename inside the filesystem\n"
            L"  --delete <path>              delete file or directory tree\n"
            L"  --mkdir <path>               create directory\n"
            L"  --touch <path>               create empty file\n"
            L"  --chmod <octal> <path>       set mode (e.g. 0644 or 6777)\n"
            L"  --chown <uid> <gid> <path>   set owner/group\n"
            L"  --help                       this help\n"
            L"\n"
            L"Modifiers:\n"
            L"  --depth N        limit --dump recursion (0 = root only)\n"
            L"  --recursive      apply --chmod/--chown to whole trees\n"
            L"\n"
            L"Examples:\n"
            L"  VirtualExt4Explorer.exe --root \"I:\\...\\AOW_Rootfs_100\" --dump / --depth 2\n"
            L"  VirtualExt4Explorer.exe --root \"I:\\...\\AOW_Rootfs_100\" --stat /init.rc\n"
            L"  VirtualExt4Explorer.exe --vhd disk.vhdx --chmod 6777 /bin/sh --chown 0 0 /bin/sh\n");
}

enum class Cmd {
    Info, Dump, Stat, Cat, Export, Import, Copy, Move, Delete, Mkdir, Touch,
    Chmod, Chown
};

struct Action {
    Cmd cmd;
    std::string a, b, c;
};

void DumpTree(ExplorerFS& fs, const std::string& path, int depth, int maxDepth) {
    std::vector<FileInfo> entries;
    bool isDir = fs.ListDirectoryInfo(path, entries);
    std::string shown = path.empty() ? "/" : path;
    printf("%*s%s%s\n", depth * 2, "", shown.c_str(),
           isDir && shown.back() != '/' ? "/" : "");
    if (!isDir || depth >= maxDepth) return;
    std::sort(entries.begin(), entries.end(),
              [](const FileInfo& x, const FileInfo& y) { return x.name < y.name; });
    for (const auto& e : entries) {
        printf("%*s%s%s  mode=0%04o uid=%u gid=%u size=%llu\n",
               (depth + 1) * 2, "", e.name.c_str(), e.is_dir ? "/" : "",
               e.mode & 07777, e.uid, e.gid, (unsigned long long)e.size);
        if (e.is_dir) DumpTree(fs, Join(path, e.name), depth + 1, maxDepth);
    }
}

bool OpenFilesystem(ExplorerFS& fs, const std::string& path) {
    if (!fs.OpenVHD(path)) {
        wprintf(L"open FAIL: %S\n", fs.GetLastError().c_str());
        return false;
    }
    if (fs.IsExt4()) {
        auto parts = fs.GetPartitions();
        std::vector<int> order;
        for (int i = 0; i < (int)parts.size(); i++)
            if (parts[i].is_ext4) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int x, int y) {
            return parts[x].size > parts[y].size;
        });
        bool mounted = false;
        for (int idx : order) {
            if (fs.MountExt4Partition(idx)) { mounted = true; break; }
        }
        if (!mounted) {
            wprintf(L"mount ext4 FAIL: %S\n", fs.GetLastError().c_str());
            return false;
        }
    }
    return true;
}

void Fail(const char* what, const std::string& err) {
    wprintf(L"%S FAIL: %S\n", what, err.c_str());
}

} // namespace

bool TryRunCli(int argc, wchar_t** argv, int& exitCode) {
    if (argc < 2) return false;

    bool cli = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--dump" || a == L"--export" ||
            a == L"--import" || a == L"--info" || a == L"--stat" ||
            a == L"--cat" || a == L"--copy" || a == L"--move" ||
            a == L"--rename" || a == L"--delete" || a == L"--mkdir" ||
            a == L"--touch" || a == L"--chmod" || a == L"--chown" ||
            a == L"--help" || a == L"-h" || a == L"/?") {
            cli = true;
            break;
        }
    }
    if (!cli) return false;

    // The GUI EXE has no stdout, so borrow the parent console. The dedicated
    // console EXE already has a valid stdout (possibly a redirected pipe) and
    // must not clobber it with CONOUT$, or scripts cannot capture output.
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        FILE* dummy = nullptr;
        freopen_s(&dummy, "CONOUT$", "w", stdout);
    }

    std::wstring fsArg, dumpPath;
    int depth = 3;
    bool recursive = false, help = false;
    std::vector<Action> actions;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        auto take = [&]() -> std::wstring {
            return (i + 1 < argc) ? argv[++i] : std::wstring();
        };
        if (a == L"--fs" || a == L"--root" || a == L"--vhd") fsArg = take();
        else if (a == L"--depth") depth = _wtoi(take().c_str());
        else if (a == L"--recursive") recursive = true;
        else if (a == L"--help" || a == L"-h" || a == L"/?") help = true;
        else if (a == L"--info") actions.push_back({Cmd::Info});
        else if (a == L"--dump") {
            std::string p;
            if (i + 1 < argc && !IsFlag(argv[i + 1])) p = ToUtf8(take());
            actions.push_back({Cmd::Dump, p});
        } else if (a == L"--stat") actions.push_back({Cmd::Stat, ToUtf8(take())});
        else if (a == L"--cat") actions.push_back({Cmd::Cat, ToUtf8(take())});
        else if (a == L"--export") {
            std::string s = ToUtf8(take()), d = ToUtf8(take());
            actions.push_back({Cmd::Export, s, d});
        } else if (a == L"--import") {
            std::string s = ToUtf8(take()), d = ToUtf8(take());
            actions.push_back({Cmd::Import, s, d});
        } else if (a == L"--copy") {
            std::string s = ToUtf8(take()), d = ToUtf8(take());
            actions.push_back({Cmd::Copy, s, d});
        } else if (a == L"--move" || a == L"--rename") {
            std::string s = ToUtf8(take()), d = ToUtf8(take());
            actions.push_back({Cmd::Move, s, d});
        } else if (a == L"--delete") actions.push_back({Cmd::Delete, ToUtf8(take())});
        else if (a == L"--mkdir") actions.push_back({Cmd::Mkdir, ToUtf8(take())});
        else if (a == L"--touch") actions.push_back({Cmd::Touch, ToUtf8(take())});
        else if (a == L"--chmod") {
            std::string m = ToUtf8(take()), p = ToUtf8(take());
            actions.push_back({Cmd::Chmod, m, p});
        } else if (a == L"--chown") {
            std::string u = ToUtf8(take()), g = ToUtf8(take()), p = ToUtf8(take());
            actions.push_back({Cmd::Chown, u, g, p});
        }
    }

    if (help) {
        PrintHelp();
        exitCode = 0;
        return true;
    }
    if (actions.empty()) {
        PrintHelp();
        exitCode = 1;
        return true;
    }

    std::string path = ToUtf8(fsArg);
    if (path.empty()) path = AOWManager::DetectRoot();
    if (path.empty()) {
        wprintf(L"error: no --fs/--root/--vhd given and no AOW rootfs detected.\n");
        PrintHelp();
        exitCode = 1;
        return true;
    }

    ExplorerFS fs;
    if (!OpenFilesystem(fs, path)) {
        exitCode = 1;
        return true;
    }
    wprintf(L"filesystem: %S\n", fs.Describe().c_str());
    exitCode = 0;

    for (const Action& act : actions) {
        switch (act.cmd) {
        case Cmd::Info:
            if (fs.IsAow())
                wprintf(L"FLAT inodes=%llu overlay inodes=%llu root=%S\n",
                        (unsigned long long)fs.Aow().Fs().flat().inodeCount(),
                        (unsigned long long)fs.Aow().Fs().overlay().count(),
                        fs.Aow().GetRoot().c_str());
            else
                wprintf(L"partitions=%zu mounted=%d\n", fs.GetPartitions().size(),
                        fs.GetMountedPartitionIndex());
            break;

        case Cmd::Dump: {
            std::string start = act.a.empty() ? "/" : act.a;
            DumpTree(fs, start, 0, depth < 0 ? 0 : depth);
            printf("--- dump complete ---\n");
            break;
        }

        case Cmd::Stat: {
            FileInfo fi;
            if (!fs.GetInfo(act.a, fi)) {
                Fail("stat", fs.GetLastError());
                exitCode = 1;
            } else {
                wprintf(L"%S: %ls mode=0%04o uid=%u gid=%u size=%llu\n",
                        act.a.c_str(), fi.is_dir ? L"directory" : L"file",
                        fi.mode & 07777, fi.uid, fi.gid,
                        (unsigned long long)fi.size);
            }
            break;
        }

        case Cmd::Cat: {
            char tmp[MAX_PATH] = {0};
            GetTempPathA(MAX_PATH, tmp);
            strcat_s(tmp, "vee_cli_cat.tmp");
            if (!fs.CopyFileToHost(act.a, tmp)) {
                Fail("cat", fs.GetLastError());
                exitCode = 1;
                break;
            }
            FILE* f = fopen(tmp, "rb");
            if (f) {
                char buf[8192];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
                    fwrite(buf, 1, n, stdout);
                fclose(f);
                fflush(stdout);
            }
            remove(tmp);
            break;
        }

        case Cmd::Export:
            wprintf(L"exporting %S -> %S ...\n", act.a.c_str(), act.b.c_str());
            if (!fs.ExportRecursive(act.a, act.b)) {
                Fail("export", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"export ok\n");
            break;

        case Cmd::Import:
            wprintf(L"importing %S -> %S ...\n", act.a.c_str(), act.b.c_str());
            if (!fs.ImportRecursive(act.a, act.b)) {
                Fail("import", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"import ok\n");
            break;

        case Cmd::Copy:
            if (!fs.CopyInternal(act.a, act.b)) {
                Fail("copy", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"copy ok: %S -> %S\n", act.a.c_str(), act.b.c_str());
            break;

        case Cmd::Move:
            if (!fs.Rename(act.a, act.b)) {
                Fail("move", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"move ok: %S -> %S\n", act.a.c_str(), act.b.c_str());
            break;

        case Cmd::Delete:
            if (!fs.DeleteRecursive(act.a)) {
                Fail("delete", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"deleted %S\n", act.a.c_str());
            break;

        case Cmd::Mkdir:
            if (!fs.MakeDirectory(act.a)) {
                Fail("mkdir", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"created dir %S\n", act.a.c_str());
            break;

        case Cmd::Touch:
            if (!fs.MakeFile(act.a)) {
                Fail("touch", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"created file %S\n", act.a.c_str());
            break;

        case Cmd::Chmod: {
            uint32_t mode = (uint32_t)strtoul(act.a.c_str(), nullptr, 8);
            bool ok = recursive ? fs.SetPermissionsRecursive(act.b, mode, true)
                                : fs.SetFilePermissions(act.b, mode);
            if (!ok) {
                Fail("chmod", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"chmod 0%04o %S ok\n", mode, act.b.c_str());
            break;
        }

        case Cmd::Chown: {
            uint32_t uid = (uint32_t)strtoul(act.a.c_str(), nullptr, 10);
            uint32_t gid = (uint32_t)strtoul(act.b.c_str(), nullptr, 10);
            bool ok = recursive ? fs.SetOwnerRecursive(act.c, uid, gid, true)
                                : fs.SetFileOwner(act.c, uid, gid);
            if (!ok) {
                Fail("chown", fs.GetLastError());
                exitCode = 1;
            } else wprintf(L"chown %u:%u %S ok\n", uid, gid, act.c.c_str());
            break;
        }

        }
        if (exitCode != 0) break;
    }

    if (!fs.FlushNoLock()) { Fail("flush", fs.GetLastError()); exitCode = 1; }
    fs.CloseVHD();
    return true;
}
