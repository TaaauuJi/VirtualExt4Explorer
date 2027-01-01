#include "ExplorerFS.h"
#include <algorithm>
#include <cstdlib>

using Emit = void(__cdecl*)(const char*, int, uint64_t, unsigned, unsigned, unsigned);
static ExplorerFS fs;
static std::string result;

extern "C" __declspec(dllexport) const char* run(const char* op, const char* x,
    const char* y, unsigned n, Emit emit) {
    try {
        std::string cmd(op), a(x), b(y);
        bool ok = false;
        result.clear();
        if (cmd == "detect") result = AOWManager::DetectRoot();
        else if (cmd == "describe") result = (fs.IsExt4() && fs.Ext4().IsReadOnly() ? "Read-only | " : "") + fs.Describe();
        else if (cmd == "open") {
            if (fs.IsOpen()) return "Close the current image first.";
            if (!fs.OpenVHD(a)) {
                result = fs.GetLastError();
                if (result.empty()) result = "Cannot open this image.";
            } else {
                auto parts = fs.GetPartitions();
                std::vector<int> order;
                for (int i=0; i<(int)parts.size(); ++i)
                    if (parts[i].is_ext4) order.push_back(i);
                std::sort(order.begin(), order.end(), [&](int i,int j){return parts[i].size>parts[j].size;});
                for (int i:order) if (fs.MountExt4Partition(i)) return "";
                result = "No mountable ext4 partition. " + fs.GetLastError();
                fs.CloseVHD();
            }
        } else if (cmd == "close") {
            if (fs.IsOpen() && !fs.FlushNoLock()) return "Cannot flush changes. Image remains open.";
            fs.CloseVHD();
        } else if (!fs.IsExt4Mounted() && cmd!="mount" && cmd!="parts") return "No mounted filesystem.";
        else if (cmd=="parts") {
            int i=0;
            for(auto p:fs.GetPartitions()){
                if(p.is_ext4) emit("", i==fs.GetMountedPartitionIndex(),p.size,i,0,0);
                ++i;
            }
        } else {
            if (fs.IsExt4() && fs.Ext4().IsReadOnly() && cmd!="mount" && cmd!="list" &&
                cmd!="export" && cmd!="preview" && cmd!="exists" && cmd!="flush")
                return "Read-only disk. Close the emulator and open the disk as administrator for VHDX writes. Shared-block partitions cannot be edited.";
            if(cmd=="mount") {
                const int previous = fs.GetMountedPartitionIndex();
                if (!fs.FlushNoLock()) return "Could not flush the current partition.";
                ok = fs.MountExt4Partition(n);
                if (!ok && previous >= 0 && !fs.IsExt4Mounted()) {
                    result = fs.GetLastError();
                    if (result.empty()) result = "Cannot mount selected partition.";
                    if (!fs.MountExt4Partition(previous)) result += " Reopen the disk to restore the previous partition.";
                    return result.c_str();
                }
            }
            else if(cmd=="list"){
                std::vector<FileInfo> rows;
                ok=fs.ListDirectoryInfo(a,rows);
                if(ok) for(auto& f:rows)
                    if(f.name!="." && f.name!="..") emit(f.name.c_str(),f.is_dir,f.size,f.mode,f.uid,f.gid);
            }
            else if(cmd=="export") ok=fs.ExportRecursive(a,b);
            else if(cmd=="preview") ok=fs.CopyFileToHost(a,b);
            else if(cmd=="delete") ok=fs.DeleteRecursive(a);
            else if(cmd=="chmod") ok=fs.SetPermissionsRecursive(a,n,b=="recursive");
            else if(cmd=="chown") ok=fs.SetOwnerRecursive(a,n,(unsigned)std::stoul(b),false);
            else if(cmd=="flush") ok=fs.FlushNoLock();
            else if(cmd=="exists") return fs.FileExists(a)?"yes":"";
            else {
                if(fs.FileExists(b)) return "Destination already exists.";
                if(cmd=="copy") ok=fs.CopyInternal(a,b);
                else if(cmd=="move") ok=fs.Rename(a,b);
                else if(cmd=="mkdir") ok=fs.MakeDirectory(b);
                else if(cmd=="touch") ok=fs.MakeFile(b);
                else if(cmd=="import") ok=fs.ImportRecursive(a,b);
                else if(cmd=="importFile") ok=fs.CopyFileFromHost(a,b);
            }
            if(!ok) {
                result=fs.GetLastError();
                if(result.empty()) result=cmd+" failed: "+a+" "+b;
            }
        }
        return result.c_str();
    } catch(...) { return "Filesystem operation failed."; }
}