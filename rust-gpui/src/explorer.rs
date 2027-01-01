// Windows and mounted paths use the same tab state. A mounted path always starts with '/'.
use crate::{
    ExplorerView, TabState,
    fs::{self, Entry},
    transfer,
};
use std::{
    io,
    os::windows::fs::MetadataExt,
    path::{Path, PathBuf},
};
use windows::Win32::{System::Com::CoTaskMemFree, UI::Shell::*};

pub const PC: &str = "This PC";
pub fn host(path: &str) -> bool {
    !path.starts_with('/')
}

pub fn locations() -> Vec<(&'static str, String)> {
    let mut paths = vec![(PC, PC.to_string())];
    for (name, id) in [
        ("Desktop", FOLDERID_Desktop),
        ("Downloads", FOLDERID_Downloads),
        ("Documents", FOLDERID_Documents),
        ("Pictures", FOLDERID_Pictures),
    ] {
        unsafe {
            if let Ok(s) = SHGetKnownFolderPath(&id, KF_FLAG_DONT_VERIFY, None) {
                if let Ok(path) = s.to_string() {
                    paths.push((name, path));
                }
                CoTaskMemFree(Some(s.0.cast()));
            }
        }
    }
    paths
}

pub fn title(path: &str) -> String {
    if path == "/" {
        return "Mounted disk".into();
    }
    if !host(path) {
        return fs::file_name_linux(path);
    }
    Path::new(path)
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or(path)
        .to_string()
}

pub fn parent(path: &str) -> String {
    if host(path) {
        Path::new(path)
            .parent()
            .and_then(|p| p.to_str())
            .filter(|p| !p.is_empty())
            .unwrap_or(PC)
            .into()
    } else {
        fs::parent_linux(path)
    }
}

pub fn crumbs(path: &str) -> Vec<(String, String)> {
    let mut result = Vec::new();
    let mut current = path.to_string();
    loop {
        let label = if current == "/" {
            "Disk /".to_string()
        } else {
            title(&current)
        };
        result.push((label, current.clone()));
        let next = parent(&current);
        if current == next {
            break;
        }
        current = next;
    }
    result.reverse();
    result
}

pub fn normalize(input: &str) -> Result<String, String> {
    if input == PC {
        return Ok(PC.into());
    }
    if host(input) {
        let p = Path::new(input.trim_matches('"'));
        if !p.is_absolute() {
            return Err("Enter an absolute Windows path or disk path starting with /.".into());
        }
        return std::path::absolute(p)
            .map(|p| p.to_string_lossy().into_owned())
            .map_err(|e| e.to_string());
    }
    let mut norm = String::from("/");
    for part in input.split('/').filter(|s| !s.is_empty() && *s != ".") {
        norm = if part == ".." {
            parent(&norm)
        } else {
            fs::join_linux(&norm, part)
        };
    }
    Ok(norm)
}

pub fn list(path: &str) -> Result<Vec<Entry>, String> {
    if !host(path) {
        return fs::list(path);
    }
    if path == PC {
        let mask = unsafe { windows::Win32::Storage::FileSystem::GetLogicalDrives() };
        if mask == 0 {
            return Err(io::Error::last_os_error().to_string());
        }
        return Ok((0..26)
            .filter(|i| mask & (1 << i) != 0)
            .map(|i| {
                let full = format!("{}:\\", (b'A' + i as u8) as char);
                Entry {
                    name: format!("Drive ({})", &full[..2]),
                    full,
                    is_dir: true,
                    bytes: 0,
                    bits: 0x4000,
                    uid: 0,
                    gid: 0,
                }
            })
            .collect());
    }
    let files = std::fs::read_dir(path).map_err(|e| format!("{path}: {e}"))?;
    let mut entries = Vec::new();
    for item in files {
        let item = item.map_err(|e| e.to_string())?;
        let Ok(m) = item.metadata() else { continue };
        let Some(full) = item.path().to_str().map(str::to_owned) else {
            continue;
        };
        let dir = m.file_attributes() & 0x10 != 0;
        let bits = if m.file_attributes() & 0x400 != 0 {
            0xa000
        } else if dir {
            0x4000
        } else {
            0x8000
        };
        entries.push(Entry {
            full,
            name: item.file_name().to_string_lossy().into_owned(),
            is_dir: dir,
            bytes: m.len(),
            bits: bits
                | if m.permissions().readonly() {
                    0o444
                } else {
                    0o666
                },
            uid: 0,
            gid: 0,
        });
    }
    Ok(entries)
}

fn copy_local(source: &Path, dest: &Path) -> Result<(), String> {
    let meta = source.symlink_metadata().map_err(|e| e.to_string())?;
    if meta.file_attributes() & 0x400 != 0 {
        return Err("Copying reparse points is unsupported.".into());
    }
    if meta.is_dir() {
        std::fs::create_dir(dest).map_err(|e| format!("{}: {e}", dest.display()))?;
        for child in std::fs::read_dir(source).map_err(|e| e.to_string())? {
            let child = child.map_err(|e| e.to_string())?;
            copy_local(&child.path(), &dest.join(child.file_name()))?;
        }
    } else {
        let mut input = std::fs::File::open(source).map_err(|e| e.to_string())?;
        let mut output =
            std::fs::File::create_new(dest).map_err(|e| format!("{}: {e}", dest.display()))?;
        io::copy(&mut input, &mut output).map_err(|e| e.to_string())?;
    }
    Ok(())
}

pub fn send(paths: &[String], dest: &str, cut: bool) -> Result<(), String> {
    if dest == PC {
        return Err("Open a Windows folder first.".into());
    }
    let mut cached: Option<(String, Vec<Entry>)> = None;
    for src in paths {
        if cut && host(src) != host(dest) {
            return Err(
                "Use Copy between Windows and the mounted disk. Cut works within one filesystem."
                    .into(),
            );
        }
        if host(src) {
            let source = Path::new(src);
            let name = source
                .file_name()
                .ok_or("Select a file or folder, not a drive.")?;
            if !host(dest) {
                transfer::import(&[source.to_owned()], dest)?;
                continue;
            }
            let folder = std::fs::canonicalize(dest).map_err(|e| e.to_string())?;
            let original = std::fs::canonicalize(source).map_err(|e| e.to_string())?;
            if folder.starts_with(&original) {
                return Err("Cannot copy a folder into itself.".into());
            }
            let target = folder.join(name);
            if cut {
                windows_move(source, &target)?;
            } else {
                copy_local(source, &target)?;
            }
        } else if host(dest) {
            let folder = parent(src);
            if cached.as_ref().is_none_or(|(p, _)| *p != folder) {
                cached = Some((folder.clone(), fs::list(&folder)?));
            }
            let item = cached
                .as_ref()
                .unwrap()
                .1
                .iter()
                .find(|e| e.full == *src)
                .ok_or_else(|| format!("Source no longer exists: {src}"))?;
            transfer::export(item, Path::new(dest))?;
        } else {
            if dest == src || dest.starts_with(&format!("{src}/")) {
                return Err("Cannot copy a folder into itself.".into());
            }
            let name = title(src);
            let mut target = fs::join_linux(dest, &name);
            if cut {
                if target != *src {
                    fs::call("move", src, &target, 0)?;
                }
            } else {
                let mut i = 1;
                while fs::call("exists", &target, "", 0)? == "yes" {
                    target = fs::join_linux(dest, &format!("{name} (copy {i})"));
                    i += 1;
                }
                fs::call("copy", src, &target, 0)?;
            }
            fs::call("flush", "", "", 0)?;
        }
    }
    Ok(())
}

fn windows_move(from: &Path, to: &Path) -> Result<(), String> {
    use windows::{Win32::Storage::FileSystem::MoveFileW, core::HSTRING};
    unsafe {
        MoveFileW(
            &HSTRING::from(from.as_os_str()),
            &HSTRING::from(to.as_os_str()),
        )
    }
    .map_err(|e| e.to_string())
}

impl ExplorerView {
    pub fn browsing(&self) -> bool {
        self.mounted || host(&self.tab().path)
    }

    pub fn activate(&mut self, index: usize) {
        if index >= self.tabs.len() {
            return;
        }
        self.context_menu = None;
        self.active_tab = index;
        self.selected.clear();
        self.status_msg = self.tab().path.clone();
        self.reload_active();
    }

    pub fn reset_tabs(&mut self) {
        self.tabs.retain(|t| host(&t.path));
        for t in &mut self.tabs {
            t.back.retain(|p| host(p));
            t.forward.retain(|p| host(p));
        }
        self.tabs.insert(0, TabState::new("/"));
        if self.tabs.len() == 1 {
            self.tabs.push(TabState::new(PC));
        }
        self.active_tab = 0;
    }

    pub fn switch_side(&mut self, windows: bool) {
        if !windows && !self.mounted {
            if let Some(file) = rfd::FileDialog::new()
                .add_filter("Disk images", &["vhd", "vhdx", "vdi", "img", "bin", "raw"])
                .pick_file()
            {
                self.open_source(file.to_string_lossy().into_owned());
            }
            return;
        }
        if let Some(i) = self.tabs.iter().position(|t| host(&t.path) == windows) {
            self.activate(i);
        } else {
            self.new_tab(if windows { PC } else { "/" });
        }
    }

    pub fn copy_to_tab(&mut self, idx: usize) {
        let paths: Vec<_> = self
            .selected_entries()
            .into_iter()
            .map(|e| e.full)
            .collect();
        if paths.is_empty() {
            self.error_banner = Some("Select files or folders to copy.".into());
            return;
        }
        let dest = self.tabs[idx].path.clone();
        self.transfer_paths(&paths, &dest, false);
    }

    pub fn transfer_paths(&mut self, paths: &[String], dest: &str, cut: bool) {
        let result = send(paths, dest, cut);
        self.reload_active();
        match result {
            Ok(()) => {
                self.status_msg = format!(
                    "{} {} item(s) to {dest}",
                    if cut { "Moved" } else { "Copied" },
                    paths.len()
                )
            }
            Err(e) => self.error_banner = Some(e),
        }
    }

    pub fn windows_edit(&mut self, kind: &crate::InputKind, name: &str) -> Result<(), String> {
        if self.tab().path == PC {
            return Err("Open a Windows folder first.".into());
        }
        transfer::check_name(name)?;
        let dest = PathBuf::from(&self.tab().path).join(name);
        match kind {
            crate::InputKind::NewFolder => std::fs::create_dir(dest).map_err(|e| e.to_string()),
            crate::InputKind::NewFile => std::fs::File::create_new(dest)
                .map(|_| ())
                .map_err(|e| e.to_string()),
            crate::InputKind::Rename => {
                let entries = self.selected_entries();
                if entries.len() != 1 {
                    return Err("Select one item to rename.".into());
                }
                windows_move(Path::new(&entries[0].full), &dest)
            }
            _ => unreachable!(),
        }
    }
}

pub fn recycle(entries: &[Entry]) -> Result<(), String> {
    use windows::core::PCWSTR;
    if entries
        .iter()
        .any(|e| !host(&e.full) || Path::new(&e.full).file_name().is_none())
    {
        return Err("Select Windows files or folders first.".into());
    }
    if rfd::MessageDialog::new().set_title("Delete Windows items?")
        .set_description(format!("Delete {} selected item(s) from Windows? Windows will use the Recycle Bin where available.",entries.len()))
        .set_buttons(rfd::MessageButtons::YesNo).show()!=rfd::MessageDialogResult::Yes {return Ok(());}
    let mut paths = Vec::new();
    for entry in entries {
        paths.extend(entry.full.encode_utf16());
        paths.push(0);
    }
    paths.push(0);
    let mut op = SHFILEOPSTRUCTW {
        wFunc: FO_DELETE,
        pFrom: PCWSTR(paths.as_ptr()),
        fFlags: (FOF_ALLOWUNDO.0 | FOF_WANTNUKEWARNING.0) as u16,
        ..Default::default()
    };
    let code = unsafe { SHFileOperationW(&mut op) };
    if code != 0 {
        return Err(format!("Windows delete failed ({code})."));
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn breadcrumbs_keep_disks_and_windows_separate() {
        assert_eq!(parent(r"C:\"), PC);
        assert_eq!(parent(PC), PC);
        assert_eq!(parent("/"), "/");
        assert_eq!(normalize("/system/bin/../etc").unwrap(), "/system/etc");
        assert_eq!(
            crumbs(r"C:\Work\Files")
                .into_iter()
                .map(|(name, _)| name)
                .collect::<Vec<_>>(),
            vec![PC, r"C:\", "Work", "Files"]
        );
        assert!(normalize("relative").is_err());
    }

    #[test]
    fn windows_browse_preview_and_copy() {
        let temp = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        let dest = temp.join("out");
        std::fs::create_dir_all(&dest).unwrap();
        let file = temp.join("test file.prop");
        std::fs::write(&file, b"test=ok").unwrap();
        let rows = list(temp.to_str().unwrap()).unwrap();
        let entry = rows.iter().find(|e| e.name == "test file.prop").unwrap();
        assert!(
            matches!(crate::preview::read(entry),Ok(crate::preview::Preview::Text(s)) if s=="test=ok")
        );
        send(
            std::slice::from_ref(&entry.full),
            dest.to_str().unwrap(),
            false,
        )
        .unwrap();
        assert_eq!(
            std::fs::read(dest.join("test file.prop")).unwrap(),
            b"test=ok"
        );
        assert!(
            send(
                std::slice::from_ref(&entry.full),
                dest.to_str().unwrap(),
                false
            )
            .is_err()
        );
        assert!(send(std::slice::from_ref(&entry.full), "/", true).is_err());
        std::fs::remove_dir_all(temp).unwrap();
    }
}
