# VHD Explorer

![VHD Explorer logo](rust-gpui/assets/logo.png)

## Rust GPUI for Windows x64

### Which executable should I run?

Extract `VHD-Explorer-win-x64.zip` into a trusted folder and double-click
**`vhd-explorer-gpui.exe`**. `ExplorerFS.dll` is embedded inside the
executable (extracted automatically to `%TEMP%\VHDExplorer` when needed), and
it runs as a GUI app with no console window. If you place a separate
`ExplorerFS.dll` beside the executable, that file is used instead. Windows
requests administrator privileges automatically.

The ZIP includes one executable. Local builds also create
`build/vhd-explorer-gpui-admin.exe` for older shortcuts. Both files are
identical and require administrator privileges. You can remove the extra
copy if no shortcuts use it.

**Before writing**, stop the emulator and back up the disk. Changes are
written directly to the image. Some filesystems, including revision 0 ext2,
open read-only even with administrator privileges.

### Windows and mounted disk tabs

Open a disk to get a Mounted disk tab and a This PC tab in the same file list. Browse Windows is also available from the home screen. Use the sidebar to open Windows locations and Ctrl+L to enter an absolute Windows or Linux path.

Select items with Ctrl-click or Ctrl+A, copy with Ctrl+C, switch tabs with Ctrl+Tab and paste with Ctrl+V. Cross-filesystem transfers are copy-only. The Copy to button targets the first open folder on the opposite filesystem. To choose a different destination, paste directly in its tab.

Ctrl+Enter opens a selected folder in a new tab. Ctrl+T duplicates the current tab and Ctrl+W closes it. Space opens Quick View.

### Build from source

Install Git, stable Rust for x64 MSVC, Visual Studio 2022 C++ build tools and
the Windows SDK. From the repository root run the following in Command Prompt.

```bat
requirements.bat
rust-gpui\build.bat release
```

The release command builds the native bridge and the Rust app, embeds the
administrator manifest, and packages `build/VHD-Explorer-win-x64.zip`.
It does not require .NET. Run `cargo test --locked` inside `rust-gpui` for
the standard tests. To include the disk test, set `VHD_TEST_IMAGE` to an
absolute path to a disposable ext4 image and run
`cargo test --locked -- --include-ignored`.

## Virtual Ext4 Explorer for .NET

The default desktop app uses WPF with the existing native ext4 and AOW engines.
Install the x64 .NET 9 SDK alongside the MSVC prerequisites below and run `build.bat`.
Keep the desktop executable with its DLLs and runtime JSON files. It requires
the x64 .NET 9 Desktop Runtime and requests administrator access.

- Open `build/VirtualExt4Explorer.exe` for the new browser.
- Use `build/VirtualExt4ExplorerCLI.exe` for command-line operations.
- Use `build/LegacyExplorer.exe` for the original ImGui interface.

### Desktop workflow

Open a disk or AOW folder. Ctrl+T opens a tab, Ctrl+W closes it, Ctrl+L edits
the path and Ctrl+F focuses the current folder filter. F6 splits the browser.
Drag between panes to copy. Compare selects visible entries with differences
in names or metadata. Find below searches up to 10,000 folders.

Right-click a selection for Linux file actions. F2 renames one item or a batch.
Space previews small images, text or hexadecimal data up to 8 MiB.
Undo and redo cover individual renames and moves during this mount.
Deletion is permanent. Multi-item jobs can finish partially on error.
The shelf holds paths until unmount. Right-click a pinned folder or shelf item
to remove it. Settings in %LOCALAPPDATA%/VHDExplorer include Linux paths
and tags, keyed by source and partition.

Run `dotnet build/VirtualExt4Explorer.dll --smoke` from the project directory
after building to exercise a temporary AOW image and render `build/smoke.png`.

---

## 🚀 Key Features

### 📁 Virtual Disk Support

- **VHD/VHDX:** Native support via Windows VirtDisk API. Supports fixed and dynamic allocation.
- **VDI (VirtualBox):** Custom parser for `.vdi` images, supporting both fixed and dynamic images.
- **Raw Images:** Ability to treat disks as raw block devices.

### 🐧 ext4 Filesystem Mastery

- **Mounting:** Automatically detects and mounts ext4 partitions.
- **Navigation:** Deep directory traversal with a responsive "Back/Forward" history system.
- **Metadata Management:** View and modify Linux file **Permissions (Mode)**, **UID**, and **GID**. Supports **Recursive** application to entire folder trees and **Multi-selection** for batch updates.
- **Run as Administrator:** Automatically requests elevation to handle low-level disk mounting and VirtDisk APIs.

### 🎮 GameLoop AOW RootFS Support

- **Native backend:** Opens GameLoop's `AOW_Rootfs_*` directory directly (FLAT `rootfs.bin` + per-inode overlay) using the parser from AOWExplorer, vendored in `src/aow/`.
- **Auto-detection:** `Mount > Open AOW Rootfs (GameLoop)` finds the installed rootfs via registry; `Open AOW Rootfs (choose folder)...` also opens a folder directly.
- **Full GUI parity:** Browse, import/export, copy/paste, create/delete, rename and edit mode/UID/GID just like with an ext4 image.
- **Read/write overlay:** Changes never touch `rootfs.bin`; base inodes are materialized into the overlay on first write (keep the emulator stopped while mounted).

### 🛠 Advanced File Operations

- **Recursive Import/Export:** Transfer entire directory trees between the host (Windows) and the guest (ext4) with a single click.
- **Internal Clipboard:** Full support for **Cut**, **Copy**, and **Paste** operations within the virtual disk.
- **Creation & Cleanup:** Create new files/folders and perform recursive deletions of non-empty directories.
- **Enhanced Visibility:** Fixed UI columns displaying **File Type** and **Formatted Size** (B, KB, MB, GB).

### 🖱 UX/UI

- **Shortcuts:** Supports Mouse Side Buttons (X1/X2) and `Alt + Arrow` keys for browser-like navigation.
- **Multi-Selection:** Standard `Ctrl + Click` and `Shift + Click` (range selection) support.
- **Visual Cues:** Color-coded entries:
  - 🟡 **Folders (Gold)**
  - 🟢 **Executables (Green)**
  - 🟠 **Archives (Orange)**
  - 💗 **Libraries (Pink)**

---

## 🛠 Technical Specifications

| Feature                   | Detail                                     |
| :------------------------ | :----------------------------------------- |
| **Framework**       | WPF / Dear ImGui (legacy)                  |
| **Backend**         | C++ / Win32                         |
| **Filesystem Core** | lwext4 (Modified for dynamic disk support) |
| **Binary Size**     | Desktop app with companion DLLs                   |
| **Privileges**      | Administrator (UAC Manifest embedded)      |
| **Dependencies**    | .NET 9 Desktop Runtime (x64)     |

---

## 📖 Usage Guide

### Opening a Disk

1. Click `Mount > Open Image...` and select your file.
2. If the disk has multiple partitions, use `Mount > Partitions` to switch.

### Managing Permissions

1. Select one or more files/folders.
2. Right-click and select **Permissions**.
3. Edit the octal mode (e.g., `777` for full access) or the User/Group IDs.
4. Check **Recursive** if you want to apply changes to all items within selected folders.
5. Click **Apply**.

### Opening a GameLoop AOW RootFS

1. `Mount > Open AOW Rootfs (GameLoop)` auto-detects the installed `AOW_Rootfs_*` folder, or choose it manually with `Open AOW Rootfs (choose folder)...` (you can also drag the folder onto the window).
2. Browse the merged FLAT + overlay tree exactly like an ext4 image. All file operations and the Permissions dialog work the same way.

### Command Line

Any action flag switches the EXE into CLI mode instead of opening the GUI.
`--fs` accepts a VHD/VHDX/VDI image or a GameLoop AOW rootfs folder; `--root`
and `--vhd` are aliases. If `--fs` is omitted, an installed AOW rootfs is
auto-detected. Commands run in the order given, so several can be combined.

Use `VirtualExt4ExplorerCLI.exe` (built alongside the GUI) for scripting — it is
a console binary, so stdout/exit codes are captured normally. The GUI EXE also
accepts the same flags.

```
--info                        filesystem / partition / overlay info
--dump [path]                 tree listing (--depth N, default 3)
--stat <path>                 mode / uid / gid / size / type
--cat <path>                  print file contents
--export <src> <hostpath>     copy out (recursive for directories)
--import <hostpath> <dest>    copy in  (recursive for directories)
--copy <src> <dst>            copy inside the filesystem
--move <src> <dst>            move/rename inside the filesystem
--delete <path>               delete file or directory tree
--mkdir <path>                create directory
--touch <path>                create empty file
--chmod <octal> <path>        set mode, e.g. 0644 or 6777 (--recursive)
--chown <uid> <gid> <path>    set owner/group (--recursive)
--help
```

Examples:

```powershell
VirtualExt4ExplorerCLI.exe --root "I:\...\AOW_Rootfs_100" --dump / --depth 2
VirtualExt4ExplorerCLI.exe --root "I:\...\AOW_Rootfs_100" --stat /init.rc
VirtualExt4ExplorerCLI.exe --vhd disk.vhdx --touch /bin/new --chmod 0755 /bin/new --chown 0 0 /bin/new
VirtualExt4ExplorerCLI.exe --root "I:\...\AOW_Rootfs_100" --export /init.rc .\init.rc
```

Headless diagnostics: `--selftest-aow [root]`.

### Importing Files & Folders

Stop any emulator using the image before editing. Imports and internal copies to ext4 require a new destination file. Existing files are left untouched. Recursive imports stop on the first error or reparse point. Files already imported remain in place.

- **Using the Toolbar:** Click **Import > Files...** or **Import > Folder...** to browse and select the files/folders you want to import.

---

## 🔨 Building from Source

### Requirements

- **Visual Studio 2022**
- **Windows SDK**

### Build Process

1. Open a terminal (PowerShell or Command Prompt).
2. Run `requirements.bat` to automatically download and configure the dependencies (Dear ImGui and lwext4).
3. Run `build.bat`.
4. The script will automatically locate your Visual Studio installation, compile the resources (manifest for Admin privileges), and build the legacy app, CLI, native bridge and .NET desktop app in `build/`.

For the Rust GPUI release, follow [Build from source](#build-from-source).

---

## 📜 License

This project is licensed under the **[GPLv3 License](LICENSE)**.

## 🤝 Credits

- [Dear ImGui](https://github.com/ocornut/imgui) - Graphical Interface
- [lwext4](https://github.com/gabr1el/lwext4) - ext4 implementation
