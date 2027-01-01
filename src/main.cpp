/*
 * VirtualExt4Explorer
 * Copyright (c) 2026 Taaauu
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <windows.h>
#include <d3d11.h>
#include <tchar.h>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>
#include <algorithm>
#include <commdlg.h>
#include <shlobj.h>
#include <set>
#include <shellapi.h>

#include "../imgui/imgui.h"
#include "../imgui/backends/imgui_impl_win32.h"
#include "../imgui/backends/imgui_impl_dx11.h"
#include "../imgui/misc/cpp/imgui_stdlib.h"
#include "VHDManager.h"
#include "ExplorerFS.h"
#include "AOWManager.h"
#include "Cli.h"
#include <memory>

// Data
static ID3D11Device*            g_pd3dDevice = nullptr;
static ID3D11DeviceContext*     g_pd3dDeviceContext = nullptr;
static IDXGISwapChain*          g_pSwapChain = nullptr;
static ID3D11RenderTargetView*  g_mainRenderTargetView = nullptr;

// Forward declarations
bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Helper to open file dialog
std::string OpenFileDialog() {
    char szFile[260] = { 0 };
    OPENFILENAMEA ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "All Supported (*.vhd, *.vhdx, *.vdi)\0*.vhd;*.vhdx;*.vdi\0VHD Files (*.vhd)\0*.vhd\0VHDX Files (*.vhdx)\0*.vhdx\0VDI Files (*.vdi)\0*.vdi\0All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) return szFile;
    return "";
}

std::string SaveFileDialog(const std::string& default_name) {
    char szFile[260] = { 0 };
    strncpy(szFile, default_name.c_str(), sizeof(szFile));
    OPENFILENAMEA ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) return szFile;
    return "";
}

// Helper to pick a folder
std::string PickFolder() {
    BROWSEINFOA bi = { 0 };
    bi.lpszTitle = "Select Destination Folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
    if (pidl != 0) {
        char path[MAX_PATH];
        if (SHGetPathFromIDListA(pidl, path)) {
            CoTaskMemFree(pidl);
            return path;
        }
        CoTaskMemFree(pidl);
    }
    return "";
}

struct ClipboardItem {
    std::string path;
    bool is_cut;
};

struct ExplorerApp {
    ExplorerFS vhd;
    std::string current_path = "/";
    std::string filter, address, listed_path;
    bool request_export = false;
    bool Matches(const FileInfo& f) const {
        return filter.empty() || f.name.find(filter) != std::string::npos;
    }
    std::vector<FileInfo> files;
    std::atomic<bool> needs_refresh{false};
    std::string error_msg;

    // Selection
    std::set<std::string> selected_items;
    int last_clicked_index = -1;

    // Navigation
    std::vector<std::string> history_back;
    std::vector<std::string> history_forward;

    // Clipboard
    std::vector<ClipboardItem> clipboard;

    // Popups
    std::string rename_old;
    std::string rename_new;
    bool show_rename_popup = false;
    bool show_newfile_popup = false;
    bool show_permissions_popup = false;
    bool show_delete_popup = false;
    bool perm_recurse = false;
    FileInfo perm_target;
    char perm_mode[16];
    char perm_uid[16];
    char perm_gid[16];

    std::thread worker;
    void WaitForWorker() {
        if (worker.joinable()) worker.join();
    }
    ~ExplorerApp() { WaitForWorker(); }

    template<class Job>
    void StartWorker(Job job) {
        WaitForWorker();
        try {
            worker = std::thread([this, job = std::move(job)]() mutable {
                try { job(); }
                catch (...) {
                    SetErrorMsg("Background operation failed unexpectedly.");
                    operation_running = false;
                }
            });
        } catch (...) {
            operation_running = false;
            SetErrorMsg("Cannot start background operation.");
        }
    }

    // Background operations
    std::atomic<bool> operation_running{false};
    std::atomic<uint64_t> operation_total_bytes{0};
    std::atomic<uint64_t> operation_current_bytes{0};
    std::string operation_title;
    std::string operation_status;
    std::mutex state_mutex;

    void SetOperationStatus(const std::string& title, const std::string& status, uint64_t total_bytes = 0) {
        std::lock_guard<std::mutex> lock(state_mutex);
        operation_title = title;
        operation_status = status;
        operation_total_bytes = total_bytes;
        operation_current_bytes = 0;
    }

    void SetErrorMsg(const std::string& msg) {
        std::lock_guard<std::mutex> lock(state_mutex);
        error_msg = msg;
    }

    std::string GetErrorMsg() {
        std::lock_guard<std::mutex> lock(state_mutex);
        return error_msg;
    }

    std::pair<std::string, std::string> GetOperationStatus() {
        std::lock_guard<std::mutex> lock(state_mutex);
        return {operation_title, operation_status};
    }

    void OpenAndMountImage(const std::string& path) {
        if (!vhd.FlushNoLock()) { SetErrorMsg(vhd.GetLastError()); return; }
        if (vhd.OpenVHD(path)) {
            const auto& parts = vhd.GetPartitions();

            // Prefer the largest ext4 partition (the data partition), then fall
            // back to any other ext4 partition that mounts. The first ext4
            // partition is often a tiny one containing only lost+found.
            std::vector<int> order;
            for (int i = 0; i < (int)parts.size(); i++)
                if (parts[i].is_ext4) order.push_back(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                return parts[a].size > parts[b].size;
            });

            bool mounted = false;
            for (int idx : order) {
                if (vhd.MountExt4Partition(idx)) { mounted = true; break; }
            }

            if (mounted) {
                current_path = "/"; clipboard.clear(); filter.clear(); request_export = false;
                history_back.clear();
                history_forward.clear();
                needs_refresh = true;
                SetErrorMsg("");
            } else {
                std::string msg = "No mountable ext4 partition found in this image";
                if (!vhd.GetLastError().empty())
                    msg += " (" + vhd.GetLastError() + ")";
                SetErrorMsg(msg);
            }
        } else {
            SetErrorMsg(vhd.GetLastError());
        }
    }

    void UnmountAndCloseImage() {
        if (operation_running) return;
        if (!vhd.FlushNoLock()) { SetErrorMsg(vhd.GetLastError()); return; }
        vhd.CloseVHD();
        files.clear();
        selected_items.clear();
        last_clicked_index = -1;
        current_path = ""; clipboard.clear(); filter.clear(); request_export = false;
        history_back.clear();
        history_forward.clear();
        SetErrorMsg("");
        needs_refresh = false;
    }

    void Refresh() {
        if (listed_path != current_path) filter.clear();
        address = listed_path = current_path;
        if (vhd.IsExt4Mounted()) {
            files.clear();
            if (!vhd.ListDirectoryInfo(current_path, files)) {
                SetErrorMsg(vhd.GetLastError());
            } else {
                std::string cur = GetErrorMsg();
                if (cur.find("Failed to") == std::string::npos &&
                    cur.find("Please mount") == std::string::npos &&
                    cur.find("No ext4 partition") == std::string::npos &&
                    cur.find("No mountable") == std::string::npos) {
                    SetErrorMsg("");
                }
                std::sort(files.begin(), files.end(), [](const FileInfo& a, const FileInfo& b) {
                    if (a.is_dir != b.is_dir) return a.is_dir;
                    return a.name < b.name;
                });
            }
        }
        selected_items.clear();
        last_clicked_index = -1;
        needs_refresh = false;
    }

    void Navigate(const std::string& path, bool record_history = true) {
        std::string target = path;
        if (path == "..") {
            if (current_path == "/") return;
            size_t pos = current_path.find_last_of('/', current_path.length() - 2);
            target = (pos == std::string::npos) ? "/" : current_path.substr(0, pos + 1);
        }
        if (target == current_path) return;
        if (record_history) {
            history_back.push_back(current_path);
            history_forward.clear();
        }
        current_path = target;
        needs_refresh = true;
        SetErrorMsg("");
    }

    void GoBack() { if (!history_back.empty()) { history_forward.push_back(current_path); current_path = history_back.back(); history_back.pop_back(); needs_refresh = true; SetErrorMsg(""); } }
    void GoForward() { if (!history_forward.empty()) { history_back.push_back(current_path); current_path = history_forward.back(); history_forward.pop_back(); needs_refresh = true; SetErrorMsg(""); } }

    std::string GetFullPath(const std::string& name) {
        std::string p = current_path;
        if (p.back() != '/') p += "/";
        return p + name;
    }

    std::string MakeUniqueDest(const std::string& dest) {
        if (!vhd.FileExists(dest)) return dest;
        size_t slash = dest.find_last_of('/');
        std::string dir = (slash == std::string::npos) ? "" : dest.substr(0, slash + 1);
        std::string base = (slash == std::string::npos) ? dest : dest.substr(slash + 1);
        size_t dot = base.find_last_of('.');
        std::string stem = base, ext = "";
        // Keep leading-dot files (".bashrc") intact: only split if dot > 0.
        if (dot != std::string::npos && dot != 0) { stem = base.substr(0, dot); ext = base.substr(dot); }
        for (int i = 1; i < 1000; i++) {
            std::string cand = dir + stem + " - Copy" + (i > 1 ? " (" + std::to_string(i) + ")" : "") + ext;
            if (!vhd.FileExists(cand)) return cand;
        }
        return dest; // give up: let CopyInternal report the collision
    }

    void DoPaste() {
        if (operation_running) { SetErrorMsg("Please wait for the current operation to finish."); return; }
        SetErrorMsg("");
        for (const auto& item : clipboard) {
            size_t last_slash = item.path.find_last_of('/');
            std::string name = (last_slash == std::string::npos) ? item.path : item.path.substr(last_slash + 1);
            std::string dest = GetFullPath(name);
            bool ok = false;
            if (item.is_cut) {
                if (item.path == dest) continue; // moving onto itself: no-op
                ok = vhd.Rename(item.path, dest);
            } else {
                if (item.path == dest) dest = MakeUniqueDest(dest);
                ok = vhd.CopyInternal(item.path, dest);
            }
            if (!ok) {
                SetErrorMsg(std::string(item.is_cut ? "Failed to move '" : "Failed to copy '") + item.path + "': " + vhd.GetLastError());
                break;
            }
        }
        if (!clipboard.empty() && clipboard[0].is_cut && GetErrorMsg().empty()) clipboard.clear();
        needs_refresh = true;
    }

    ImVec4 GetFileColor(const FileInfo& file) {
        if (file.is_dir) return ImVec4(1.0f, 0.84f, 0.0f, 1.0f);
        size_t dot = file.name.find_last_of('.');
        if (dot != std::string::npos) {
            std::string ext = file.name.substr(dot + 1);
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == "exe" || ext == "bat" || ext == "sh") return ImVec4(0.0f, 1.0f, 0.0f, 1.0f);
            if (ext == "zip" || ext == "tar" || ext == "gz" || ext == "apk") return ImVec4(1.0f, 0.5f, 0.0f, 1.0f);
            if (ext == "so" || ext == "dll") return ImVec4(1.0f, 0.4f, 0.7f, 1.0f);
        }
        return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    }

    void Draw() {
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("Virtual Ext4 Explorer", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_MenuBar);

        if (ImGui::BeginMenuBar()) {
            if (ImGui::BeginMenu("Mount")) {
                if (ImGui::MenuItem("Open Image...")) {
                    if (operation_running) {
                        SetErrorMsg("Please wait for the current operation to finish before opening another image.");
                    } else {
                        std::string p = OpenFileDialog();
                        if (!p.empty()) {
                            OpenAndMountImage(p);
                        }
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Open AOW Rootfs (GameLoop)")) {
                    if (operation_running) {
                        SetErrorMsg("Please wait for the current operation to finish before opening another image.");
                    } else {
                        std::string root = AOWManager::DetectRoot();
                        if (root.empty()) SetErrorMsg("GameLoop AOW rootfs not found; use 'Open AOW Rootfs (choose folder)...'.");
                        else OpenAndMountImage(root);
                    }
                }
                if (ImGui::MenuItem("Open AOW Rootfs (choose folder)...")) {
                    if (operation_running) {
                        SetErrorMsg("Please wait for the current operation to finish before opening another image.");
                    } else {
                        std::string root = PickFolder();
                        if (!root.empty()) OpenAndMountImage(root);
                    }
                }
                ImGui::Separator();
                if (ImGui::BeginMenu("Partitions", vhd.IsOpen() && !operation_running)) {
                    std::vector<PartitionInfo> parts = vhd.GetPartitions();
                    int cur_part = vhd.GetMountedPartitionIndex();
                    for (int i=0; i<(int)parts.size(); i++) {
                        char l[64]; snprintf(l,64,"Part %d (%s)", i, parts[i].is_ext4?"ext4":"other");
                        bool is_mounted = (i == cur_part && vhd.IsExt4Mounted());
                        if (ImGui::MenuItem(l, NULL, is_mounted, parts[i].is_ext4)) {
                            if (!vhd.FlushNoLock() || !vhd.MountExt4Partition(i)) {
                                SetErrorMsg(vhd.GetLastError());
                                continue;
                            }
                            current_path = "/"; clipboard.clear(); filter.clear(); request_export = false;
                            needs_refresh = true;
                            SetErrorMsg(""); history_back.clear(); history_forward.clear();
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Unmount", NULL, false, vhd.IsOpen() && !operation_running)) {
                    UnmountAndCloseImage();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Exit")) PostQuitMessage(0);
                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }

        // Toolbar
        bool toolbar_disabled = operation_running || !vhd.IsExt4Mounted();
        if (ImGui::Button("Open image...") && !operation_running) {
            auto path = OpenFileDialog();
            if (!path.empty()) OpenAndMountImage(path);
        }
        ImGui::SameLine();
        toolbar_disabled = operation_running || !vhd.IsExt4Mounted();
        ImGui::BeginDisabled(toolbar_disabled);
        if (ImGui::Button("<")) GoBack(); ImGui::SameLine();
        if (ImGui::Button(">")) GoForward(); ImGui::SameLine();
        if (ImGui::Button("Up")) Navigate(".."); ImGui::SameLine();
        ImGui::Spacing(); ImGui::SameLine();

        if (ImGui::Button("Import")) ImGui::OpenPopup("ImportMenu");
        if (ImGui::BeginPopup("ImportMenu")) {
            if (ImGui::MenuItem("Files...")) {
                std::string h = OpenFileDialog();
                if (!h.empty()) {
                    size_t s = h.find_last_of("\\/");
                    std::string n = (s == std::string::npos) ? h : h.substr(s + 1);
                    std::string dest = GetFullPath(n);
                    uint64_t total_size = vhd.GetHostSizeRecursive(h);
                    SetOperationStatus("Importing File", "Copying " + n + " from host...", total_size);
                    operation_running = true;
                    StartWorker([this, h, dest, n]() {
                        auto progress_cb = [this](uint64_t increment) {
                            operation_current_bytes += increment;
                        };
                        bool success = vhd.CopyFileFromHost(h, dest, progress_cb);
                        std::lock_guard<std::mutex> lock(state_mutex);
                        if (!success) {
                            error_msg = "Failed to import file '" + n + "': " + vhd.GetLastError();
                        }
                        needs_refresh = true;
                        operation_running = false;
                    });
                }
            }
            if (ImGui::MenuItem("Folder...")) {
                std::string h = PickFolder();
                if (!h.empty()) {
                    size_t s = h.find_last_of("\\/");
                    if (s == h.length() - 1) s = h.find_last_of("\\/", s - 1);
                    std::string n = (s == std::string::npos) ? h : h.substr(s + 1);
                    std::string dest = GetFullPath(n);
                    uint64_t total_size = vhd.GetHostSizeRecursive(h);
                    SetOperationStatus("Importing Folder", "Copying " + n + " from host...", total_size);
                    operation_running = true;
                    StartWorker([this, h, dest, n]() {
                        auto progress_cb = [this](uint64_t increment) {
                            operation_current_bytes += increment;
                        };
                        bool success = vhd.ImportRecursive(h, dest, progress_cb);
                        std::lock_guard<std::mutex> lock(state_mutex);
                        if (!success) {
                            error_msg = "Failed to import folder '" + n + "': " + vhd.GetLastError();
                        }
                        needs_refresh = true;
                        operation_running = false;
                    });
                }
            }
            ImGui::EndPopup();
        } ImGui::SameLine();

        if ((ImGui::Button("Export") || request_export) && !selected_items.empty()) {
            if (selected_items.size() == 1) {
                std::string name = *selected_items.begin();
                bool is_dir = false; for(auto& f:files) if(f.name == name) { is_dir = f.is_dir; break; }
                if (is_dir) {
                    std::string folder = PickFolder();
                    if (!folder.empty()) {
                        std::string src = GetFullPath(name);
                        std::string dest = folder + "\\" + name;
                        uint64_t total_size = vhd.GetExt4SizeRecursive(src);
                        SetOperationStatus("Exporting Directory", "Copying " + name + " to host...", total_size);
                        operation_running = true;
                        StartWorker([this, src, dest, name]() {
                            auto progress_cb = [this](uint64_t increment) {
                                operation_current_bytes += increment;
                            };
                            bool success = vhd.ExportRecursive(src, dest, progress_cb);
                            std::lock_guard<std::mutex> lock(state_mutex);
                            if (!success) {
                                error_msg = "Failed to export directory '" + name + "': " + vhd.GetLastError();
                            }
                            operation_running = false;
                        });
                    }
                } else {
                    std::string h = SaveFileDialog(name);
                    if (!h.empty()) {
                        std::string src = GetFullPath(name);
                        uint64_t total_size = vhd.GetExt4SizeRecursive(src);
                        SetOperationStatus("Exporting File", "Copying " + name + " to host...", total_size);
                        operation_running = true;
                        StartWorker([this, src, h, name]() {
                            auto progress_cb = [this](uint64_t increment) {
                                operation_current_bytes += increment;
                            };
                            bool success = vhd.CopyFileToHost(src, h, progress_cb);
                            std::lock_guard<std::mutex> lock(state_mutex);
                            if (!success) {
                                error_msg = "Failed to export file '" + name + "': " + vhd.GetLastError();
                            }
                            operation_running = false;
                        });
                    }
                }
            } else {
                std::string folder = PickFolder();
                if (!folder.empty()) {
                    std::vector<std::pair<std::string, std::string>> items;
                    uint64_t total_size = 0;
                    for (auto& name : selected_items) {
                        std::string src = GetFullPath(name);
                        total_size += vhd.GetExt4SizeRecursive(src);
                        items.push_back({src, folder + "\\" + name});
                    }
                    SetOperationStatus("Exporting Multiple Items", "Copying items to host...", total_size);
                    operation_running = true;
                    StartWorker([this, items]() {
                        bool success = true;
                        std::string last_error;
                        auto progress_cb = [this](uint64_t increment) {
                            operation_current_bytes += increment;
                        };
                        for (const auto& item : items) {
                            if (!vhd.ExportRecursive(item.first, item.second, progress_cb)) {
                                success = false;
                                last_error = vhd.GetLastError();
                                break;
                            }
                        }
                        std::lock_guard<std::mutex> lock(state_mutex);
                        if (!success) {
                            error_msg = "Failed to export: " + last_error;
                        }
                        operation_running = false;
                    });
                }
            }
        } ImGui::SameLine();

        if (ImGui::Button("New...")) ImGui::OpenPopup("NewMenu");
        if (ImGui::BeginPopup("NewMenu")) {
            if (ImGui::MenuItem("Folder")) { rename_old=""; rename_new="New Folder"; show_rename_popup=true; }
            if (ImGui::MenuItem("File")) { rename_new="new_file.txt"; show_newfile_popup=true; }
            ImGui::Separator();
            if (ImGui::MenuItem("Refresh")) needs_refresh = true;
            ImGui::EndPopup();
        }
        ImGui::EndDisabled();
        request_export = false;
        if (needs_refresh && !operation_running) Refresh();
        auto err = GetErrorMsg();
        if (!err.empty()) ImGui::TextWrapped("%s", err.c_str());
        if (!vhd.IsExt4Mounted() || operation_running) {
            ImGui::Spacing();
            ImGui::TextDisabled("%s", operation_running ? "Working..." : "Open a disk image or choose an Android root from Mount.");
        } else {
            ImGui::BeginDisabled(operation_running);
            if (ImGui::GetContentRegionAvail().x > 720) {
                ImGui::BeginChild("Places", ImVec2(166, 0), ImGuiChildFlags_Borders);
                ImGui::TextDisabled("FILESYSTEM");
                if (ImGui::Selectable("Root   /", current_path == "/")) Navigate("/");
                if (current_path != "/" && ImGui::Selectable("Parent folder")) Navigate("..");
                ImGui::Spacing();
                ImGui::TextDisabled("RECENT FOLDERS");
                int shown = 0;
                for (auto it = history_back.rbegin(); it != history_back.rend() && shown < 8; ++it) {
                    if (*it == "/" || *it == current_path) continue;
                    ImGui::PushID(shown++);
                    bool go = ImGui::Selectable(it->c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", it->c_str());
                    ImGui::PopID();
                    if (go) { Navigate(*it); break; }
                }
                ImGui::Separator();
                ImGui::TextWrapped("%s", vhd.Describe().c_str());
                ImGui::EndChild();
                ImGui::SameLine();
            }
            if (needs_refresh) Refresh();
            ImGui::BeginChild("Directory");
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .64f);
            if (ImGui::InputText("##Path", &address, ImGuiInputTextFlags_EnterReturnsTrue)) {
                if (!address.empty() && address.front() == '/') Navigate(address);
                else SetErrorMsg("Enter an absolute Linux path beginning with /");
            }
            if (ImGui::IsItemDeactivated()) address = current_path;
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Filter", "Filter this folder", &filter)) {
                selected_items.clear();
                last_clicked_index = -1;
            }
            if (needs_refresh) Refresh();
            int visible = 0;
            if (ImGui::BeginTable("LinuxFiles", 5, ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                ImGuiTableFlags_RowBg | ImGuiTableFlags_Hideable, ImVec2(0, -ImGui::GetFrameHeightWithSpacing()))) {
                ImGui::TableSetupScrollFreeze(0, 1);

                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed, 64);
                ImGui::TableSetupColumn("UID : GID", ImGuiTableColumnFlags_WidthFixed, 110);
                ImGui::TableHeadersRow();

                for (int i=0; i<(int)files.size(); i++) {
                    const auto& file = files[i]; if (!Matches(file)) continue; ++visible;
                    ImGui::PushID(i);
                    ImGui::TableNextRow(); ImGui::TableNextColumn();

                    bool is_selected = selected_items.count(file.name) > 0;
                    const auto origin = ImGui::GetCursorScreenPos();
                    const float h = ImGui::GetTextLineHeight();

                    if (ImGui::Selectable("##entry", is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                        if (ImGui::IsMouseDoubleClicked(0) && file.is_dir) {
                            Navigate(GetFullPath(file.name));
                        } else {
                            if (ImGui::GetIO().KeyCtrl) {
                                if (is_selected) selected_items.erase(file.name); else selected_items.insert(file.name);
                            } else if (ImGui::GetIO().KeyShift && last_clicked_index != -1) {
                                selected_items.clear();
                                int start = min(i, last_clicked_index), end = max(i, last_clicked_index);
                                for (int j=start; j<=end; j++) if (Matches(files[j])) selected_items.insert(files[j].name);
                            } else {
                                selected_items.clear(); selected_items.insert(file.name);
                            }
                            last_clicked_index = i;
                        }
                    }
                    auto* draw = ImGui::GetWindowDrawList();
                    auto point = [&](float x, float y) {
                        return ImVec2(origin.x + h*x, origin.y + h*y);
                    };
                    const auto tint = ImGui::GetColorU32(GetFileColor(file));
                    if (file.is_dir) {
                        draw->AddRectFilled(point(0,.12f), point(.51f,.46f), tint, 2);
                        draw->AddRectFilled(point(0,.28f), point(1,.91f), tint, 2);
                    } else {
                        draw->AddRect(point(.12f,.05f), point(.86f,.96f), tint, 2);
                        draw->AddLine(point(.28f,.43f), point(.7f,.43f), tint);
                        draw->AddLine(point(.28f,.66f), point(.6f,.66f), tint);
                    }
                    draw->AddText(point(1.6f,0), ImGui::GetColorU32(ImGuiCol_Text), file.name.c_str());

                    if (ImGui::BeginPopupContextItem()) {
                        if (selected_items.count(file.name) == 0) {
                            selected_items.clear();
                            selected_items.insert(file.name);
                            last_clicked_index = i;
                        }
                        bool single = selected_items.size() == 1;
                        if (single && file.is_dir && ImGui::MenuItem("Open folder")) Navigate(GetFullPath(file.name));
                        if (ImGui::MenuItem("Export to Windows...")) request_export = true;
                        if (ImGui::MenuItem("Copy Linux path", nullptr, false, single))
                            ImGui::SetClipboardText(GetFullPath(file.name).c_str());
                        ImGui::Separator();
                        if (ImGui::MenuItem("Cut")) { clipboard.clear(); for(auto& s:selected_items) clipboard.push_back({GetFullPath(s), true}); }
                        if (ImGui::MenuItem("Copy")) { clipboard.clear(); for(auto& s:selected_items) clipboard.push_back({GetFullPath(s), false}); }
                        if (ImGui::MenuItem("Paste in current folder", NULL, false, !clipboard.empty())) DoPaste();
                        ImGui::Separator();
                        if (ImGui::MenuItem("Rename...", nullptr, false, single)) { rename_old=file.name; rename_new=file.name; show_rename_popup=true; }
                        if (ImGui::MenuItem("Permissions and ownership...")) {
                            perm_target = file;
                            snprintf(perm_mode, 16, "%04o", file.mode & 07777);
                            snprintf(perm_uid, 16, "%u", file.uid);
                            snprintf(perm_gid, 16, "%u", file.gid);
                            show_permissions_popup = true;
                        }
                        if (ImGui::MenuItem("Delete")) { show_delete_popup = true; }
                        ImGui::EndPopup();
                    }

                    ImGui::TableNextColumn();
                    if (file.is_dir) ImGui::Text("Folder");
                    else {
                        const char* ext = strrchr(file.name.c_str(), '.');
                        ImGui::Text("%s", ext ? ext + 1 : "File");
                    }

                    ImGui::TableNextColumn();
                    if (file.is_dir) ImGui::Text("-");
                    else {
                        if (file.size < 1024) ImGui::Text("%llu B", file.size);
                        else if (file.size < 1024 * 1024) ImGui::Text("%.1f KB", file.size / 1024.0f);
                        else if (file.size < 1024 * 1024 * 1024) ImGui::Text("%.1f MB", file.size / (1024.0f * 1024.0f));
                        else ImGui::Text("%.1f GB", file.size / (1024.0f * 1024.0f * 1024.0f));
                    }

                    ImGui::TableNextColumn();
                    ImGui::Text("%04o", file.mode & 07777);
                    ImGui::TableNextColumn();
                    ImGui::Text("%u : %u", file.uid, file.gid);
                    ImGui::PopID();
                }

                if (!visible) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", files.empty() ? "Empty folder" : "No matching names");
                }
                if (ImGui::BeginPopupContextWindow("EmptySpace", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
                    if (ImGui::BeginMenu("New")) {
                        if (ImGui::MenuItem("Folder")) { rename_old=""; rename_new="New Folder"; show_rename_popup=true; }
                        if (ImGui::MenuItem("File")) { rename_new="new_file.txt"; show_newfile_popup=true; }
                        ImGui::EndMenu();
                    }
                    if (ImGui::MenuItem("Paste", NULL, false, !clipboard.empty())) DoPaste();
                    ImGui::Separator();
                    if (ImGui::MenuItem("Copy folder path")) ImGui::SetClipboardText(current_path.c_str());
                    if (ImGui::MenuItem("Refresh")) needs_refresh=true;
                    ImGui::EndPopup();
                }
                ImGui::EndTable();
            }
            ImGui::TextDisabled("%d of %d items    |    %d selected", visible, (int)files.size(), (int)selected_items.size());
            ImGui::EndChild();
            ImGui::EndDisabled();
        }
        if (show_permissions_popup) { ImGui::OpenPopup("Permissions"); show_permissions_popup=false; perm_recurse=false; }
        if (ImGui::BeginPopupModal("Permissions", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (selected_items.size() == 1) ImGui::Text("Item: %s", perm_target.name.c_str());
            else ImGui::Text("Items: %zu selected", selected_items.size());

            ImGui::InputText("Mode (octal)", perm_mode, 16);
            ImGui::InputText("UID", perm_uid, 16);
            ImGui::InputText("GID", perm_gid, 16);
            ImGui::Checkbox("Recursive", &perm_recurse);

            if (ImGui::Button("Apply", ImVec2(120,0))) {
                uint32_t m = strtoul(perm_mode, NULL, 8);
                uint32_t u = strtoul(perm_uid, NULL, 10);
                uint32_t g = strtoul(perm_gid, NULL, 10);
                for (auto& name : selected_items) {
                    vhd.SetPermissionsRecursive(GetFullPath(name), m, perm_recurse);
                    vhd.SetOwnerRecursive(GetFullPath(name), u, g, perm_recurse);
                }
                needs_refresh=true; ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(); if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (show_delete_popup) { ImGui::OpenPopup("Confirm Delete"); show_delete_popup = false; }
        if (ImGui::BeginPopupModal("Confirm Delete", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (selected_items.empty()) {
                ImGui::Text("No items selected for deletion.");
                ImGui::Spacing();
                if (ImGui::Button("Close", ImVec2(120, 0))) { ImGui::CloseCurrentPopup(); }
            } else {
                if (selected_items.size() == 1) {
                    ImGui::Text("Are you sure you want to permanently delete '%s'?", selected_items.begin()->c_str());
                } else {
                    ImGui::Text("Are you sure you want to permanently delete these %zu items?", selected_items.size());
                    ImGui::Spacing();
                    ImGui::BeginChild("DeleteList", ImVec2(300, 100), true);
                    for (const auto& item : selected_items) {
                        ImGui::BulletText("%s", item.c_str());
                    }
                    ImGui::EndChild();
                }
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.1f, 0.15f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.9f, 0.2f, 0.2f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.7f, 0.05f, 0.1f, 1.0f));
                if (ImGui::Button("Delete permanently", ImVec2(160, 0))) {
                    SetErrorMsg("");
                    for (auto& s : selected_items) {
                        if (!vhd.DeleteRecursive(GetFullPath(s))) {
                            SetErrorMsg("Failed to delete: " + vhd.GetLastError());
                        }
                    }
                    needs_refresh = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(3);

                ImGui::SameLine();
                if (ImGui::Button("Cancel", ImVec2(120, 0))) {
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }

        if (show_rename_popup) { ImGui::OpenPopup("Rename Item"); show_rename_popup=false; }
        if (ImGui::BeginPopupModal("Rename Item", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::InputText("Name", &rename_new);

            bool exists = false;
            for (const auto& file : files) {
                if (file.name == rename_new && file.name != rename_old) {
                    exists = true;
                    break;
                }
            }
            if (exists) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Warning: An item with this name already exists!");
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button("OK", ImVec2(120,0))) {
                SetErrorMsg("");
                if (rename_old.empty()) {
                    if (!vhd.MakeDirectory(GetFullPath(rename_new))) {
                        SetErrorMsg("Failed to create directory: " + vhd.GetLastError());
                    }
                } else {
                    if (!vhd.Rename(GetFullPath(rename_old), GetFullPath(rename_new))) {
                        SetErrorMsg("Failed to rename: " + vhd.GetLastError());
                    }
                }
                needs_refresh=true; ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(); if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (show_newfile_popup) { ImGui::OpenPopup("New File"); show_newfile_popup=false; }
        if (ImGui::BeginPopupModal("New File", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::InputText("Filename", &rename_new);

            bool exists = false;
            for (const auto& file : files) {
                if (file.name == rename_new) {
                    exists = true;
                    break;
                }
            }
            if (exists) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Warning: A file with this name already exists!");
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button("Create", ImVec2(120,0))) {
                SetErrorMsg("");
                char tmpPath[MAX_PATH] = {0}, tmpFile[MAX_PATH] = {0};
                bool tmp_ok = GetTempPathA(MAX_PATH, tmpPath) != 0 &&
                              GetTempFileNameA(tmpPath, "vhd", 0, tmpFile) != 0;
                HANDLE h = tmp_ok ? CreateFileA(tmpFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL) : INVALID_HANDLE_VALUE;
                if (h != INVALID_HANDLE_VALUE) {
                    CloseHandle(h); // zero-byte temp; DELETE_ON_CLOSE removes it
                    if (!vhd.CopyFileFromHost(tmpFile, GetFullPath(rename_new))) {
                        SetErrorMsg("Failed to create file: " + vhd.GetLastError());
                    }
                } else {
                    SetErrorMsg("Failed to create local temporary file.");
                    if (tmp_ok) DeleteFileA(tmpFile);
                }
                needs_refresh=true; ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(); if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (operation_running) {
            ImGui::OpenPopup("Background Operation");
        }
        if (ImGui::BeginPopupModal("Background Operation", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
            auto status = GetOperationStatus();
            ImGui::Text("%s", status.first.c_str());
            ImGui::Separator();
            ImGui::Text("%s", status.second.c_str());

            uint64_t total = operation_total_bytes.load();
            uint64_t current = operation_current_bytes.load();
            if (total > 0) {
                float fraction = (float)current / (float)total;
                if (fraction > 1.0f) fraction = 1.0f;
                char buf[128];
                snprintf(buf, sizeof(buf), "%.1f MB / %.1f MB (%.0f%%)", current / (1024.0f * 1024.0f), total / (1024.0f * 1024.0f), fraction * 100.0f);
                ImGui::ProgressBar(fraction, ImVec2(300, 0), buf);
            } else {
                ImGui::Text("Calculating / Processing...");
            }

            ImGui::Spacing();
            if (!operation_running) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::End();
    }
};

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    // Headless diagnostics (no GUI):
    //   --selftest-aow [root]          browse AOW rootfs -> %TEMP%\vee_aow_selftest.txt
    if (lpCmdLine && strstr(lpCmdLine, "--selftest-aow")) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        FILE* c = nullptr;
        freopen_s(&c, "CONOUT$", "w", stdout);
        char logPath[MAX_PATH] = {0};
        GetTempPathA(MAX_PATH, logPath);
        strcat_s(logPath, "vee_aow_selftest.txt");
        FILE* log = nullptr;
        fopen_s(&log, logPath, "w");
#define AOW_LOG(fmt, ...) do { printf(fmt, ##__VA_ARGS__); \
    if (log) { fprintf(log, fmt, ##__VA_ARGS__); fflush(log); } } while (0)
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::string root;
        for (int i = 0; i < argc; i++) {
            if (!wcscmp(argv[i], L"--selftest-aow") && i + 1 < argc &&
                argv[i + 1][0] != L'-') {
                char b[MAX_PATH * 2] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, b, sizeof(b),
                                    nullptr, nullptr);
                root = b;
            }
        }
        int rc = 0;
        if (root.empty()) root = AOWManager::DetectRoot();
        AOW_LOG("[aow] root: %s\n", root.c_str());
        ExplorerFS fs;
        if (root.empty() || !fs.OpenVHD(root)) {
            AOW_LOG("[aow] open FAIL: %s\n", fs.GetLastError().c_str());
            rc = 1;
        } else {
            AOW_LOG("[aow] open OK: FLAT inodes=%llu, overlay=%llu\n",
                    (unsigned long long)fs.Aow().Fs().flat().inodeCount(),
                    (unsigned long long)fs.Aow().Fs().overlay().count());
            std::vector<FileInfo> entries;
            if (!fs.ListDirectoryInfo("/", entries)) {
                AOW_LOG("[aow] list FAIL: %s\n", fs.GetLastError().c_str());
                rc = 1;
            } else {
                AOW_LOG("[aow] root entries=%zu\n", entries.size());
                int shown = 0;
                for (const auto& e : entries) {
                    if (shown++ >= 8) break;
                    AOW_LOG("[aow]   %s%s mode=0%o size=%llu\n", e.name.c_str(),
                            e.is_dir ? "/" : "", e.mode,
                            (unsigned long long)e.size);
                }
                bool ok = false;
                uint64_t sz = fs.GetFileSize("/init.rc", &ok);
                AOW_LOG("[aow] init.rc size=%llu ok=%d\n",
                        (unsigned long long)sz, ok ? 1 : 0);
                char tmp[MAX_PATH] = {0};
                GetTempPathA(MAX_PATH, tmp);
                strcat_s(tmp, "vee_aow_init.rc");
                bool copied = ok && fs.CopyFileToHost("/init.rc", tmp);
                uint64_t got = AOWManager::GetHostSizeRecursive(tmp);
                AOW_LOG("[aow] init.rc export: %s (%llu bytes)\n",
                        copied ? "ok" : "FAIL", (unsigned long long)got);
                if (!copied || got != sz) rc = 1;
                remove(tmp);
                if (!ok) rc = 1;
            }
            fs.CloseVHD();
        }
        if (argv) LocalFree(argv);
        if (log) fclose(log);
        AOW_LOG("[aow] %s\n", rc == 0 ? "PASS" : "FAIL");
        return rc;
#undef AOW_LOG
    }
    // Real CLI mode (--dump/--export/--import/--info/--help).
    // Selftest flags above take precedence and return before this point.
    if (lpCmdLine) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        int cliResult = 0;
        bool handled = argv ? TryRunCli(argc, argv, cliResult) : false;
        if (argv) LocalFree(argv);
        if (handled) return cliResult;
    }

    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, hInstance, nullptr, nullptr, nullptr, nullptr, L"VirtualExt4ExplorerClass", nullptr };
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"Virtual Ext4 Explorer", WS_OVERLAPPEDWINDOW, 100, 100, 1024, 768, nullptr, nullptr, wc.hInstance, nullptr);
    if (!CreateDeviceD3D(hwnd)) return 1;
    ::ShowWindow(hwnd, SW_SHOWDEFAULT); ::UpdateWindow(hwnd);
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    if (GetFileAttributesA("C:/Windows/Fonts/segoeui.ttf") != INVALID_FILE_ATTRIBUTES)
        ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 16);
    auto& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(14, 12);
    style.FramePadding = ImVec2(10, 6);
    style.CellPadding = ImVec2(9, 5);
    style.ItemSpacing = ImVec2(7, 7);
    style.FrameRounding = style.PopupRounding = style.ChildRounding = 7;
    style.Colors[ImGuiCol_WindowBg] = ImColor(21,24,31);
    style.Colors[ImGuiCol_ChildBg] = ImColor(27,31,40);
    style.Colors[ImGuiCol_PopupBg] = ImColor(34,39,50);
    style.Colors[ImGuiCol_Button] = style.Colors[ImGuiCol_FrameBg] = ImColor(42,49,63);
    style.Colors[ImGuiCol_Header] = ImColor(37,77,113);
    style.Colors[ImGuiCol_HeaderHovered] = ImColor(49,83,115);
    ImGui_ImplWin32_Init(hwnd); ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);
    ExplorerApp app;
    bool done = false;
    while (!done) {
        MSG msg; while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) { ::TranslateMessage(&msg); ::DispatchMessage(&msg); if (msg.message == WM_QUIT) done = true; }
        if (done) break;
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        app.Draw();
        ImGui::Render();
        const float clear_color[4] = { 0.15f, 0.15f, 0.15f, 1.00f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);
    }
    app.WaitForWorker();
    if (!app.vhd.FlushNoLock()) MessageBoxA(nullptr, app.vhd.GetLastError().c_str(), "Disk flush failed", MB_ICONERROR);
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    CleanupDeviceD3D(); ::DestroyWindow(hwnd); ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd; ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferDesc.RefreshRate.Numerator = 60; sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hWnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    HRESULT res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, nullptr, &g_pd3dDeviceContext);
    if (res != S_OK) return false;
    CreateRenderTarget(); return true;
}
void CleanupDeviceD3D() { CleanupRenderTarget(); if (g_pSwapChain) g_pSwapChain->Release(); if (g_pd3dDeviceContext) g_pd3dDeviceContext->Release(); if (g_pd3dDevice) g_pd3dDevice->Release(); }
void CreateRenderTarget() { ID3D11Texture2D* p; g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&p)); g_pd3dDevice->CreateRenderTargetView(p, nullptr, &g_mainRenderTargetView); p->Release(); }
void CleanupRenderTarget() { if (g_mainRenderTargetView) g_mainRenderTargetView->Release(); }
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
    case WM_SIZE: if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) { CleanupRenderTarget(); g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0); CreateRenderTarget(); } return 0;
    case WM_SYSCOMMAND: if ((wParam & 0xFFF0) == SC_KEYMENU) return 0; break;
    case WM_DESTROY: ::PostQuitMessage(0); return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}
