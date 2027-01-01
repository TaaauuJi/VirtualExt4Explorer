use crate::fs::{self, Entry};
use std::path::{Path, PathBuf};

fn host_path(path: &Path) -> Result<&str, String> {
    path.to_str()
        .ok_or_else(|| format!("Invalid Windows path: {}", path.display()))
}

pub(crate) fn check_name(name: &str) -> Result<(), String> {
    let stem = name
        .split('.')
        .next()
        .unwrap_or("")
        .trim_end()
        .to_ascii_uppercase();
    let reserved = matches!(
        stem.as_str(),
        "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$"
    ) || ["COM", "LPT"].iter().any(|prefix| {
        stem.strip_prefix(prefix)
            .is_some_and(|s| s.chars().count() == 1 && "0123456789¹²³".contains(s))
    });
    if name.is_empty()
        || name.ends_with(['.', ' '])
        || reserved
        || name
            .chars()
            .any(|c| c.is_control() || r#"<>:"/\|?*"#.contains(c))
    {
        return Err(format!("Invalid Windows filename: {name}"));
    }
    Ok(())
}

pub fn import(paths: &[PathBuf], dest: &str) -> Result<(), String> {
    for path in paths {
        let name = path
            .file_name()
            .and_then(|s| s.to_str())
            .ok_or("Select files or folders, not a drive.")?;
        let target = fs::join_linux(dest, name);
        let op = if path.is_dir() {
            "import"
        } else {
            "importFile"
        };
        fs::call(op, host_path(path)?, &target, 0).map_err(|e| format!("{name}: {e}"))?;
    }
    fs::call("flush", "", "", 0).map(|_| ())
}

// Check every component before joining untrusted Linux names to a Windows path.
pub fn export(entry: &Entry, folder: &Path) -> Result<PathBuf, String> {
    check_name(&entry.name)?;
    let path = folder.join(&entry.name);
    match std::fs::symlink_metadata(&path) {
        Ok(_) => return Err(format!("Already exists: {}", path.display())),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => (),
        Err(e) => return Err(e.to_string()),
    }
    if entry.is_dir && entry.file_type() != "Link" {
        let children = fs::list(&entry.full)?;
        std::fs::create_dir(&path).map_err(|e| e.to_string())?;
        for child in children {
            export(&child, &path)?;
        }
    } else if entry.bits & 0xf000 == 0x8000 {
        fs::call("preview", &entry.full, host_path(&path)?, 0)?;
    } else {
        return Err(format!(
            "Cannot export link or special file: {}",
            entry.full
        ));
    }
    Ok(path)
}

#[cfg(windows)]
fn shell_data(path: &Path) -> windows::core::Result<windows::Win32::System::Com::IDataObject> {
    use windows::{
        Win32::{
            System::Com::IDataObject,
            UI::Shell::{
                BHID_DataObject, IDataObjectAsyncCapability, IShellItem,
                SHCreateItemFromParsingName,
            },
        },
        core::{HSTRING, Interface},
    };
    // This function runs on an OLE-initialized thread.
    unsafe {
        let item: IShellItem = SHCreateItemFromParsingName(&HSTRING::from(path.as_os_str()), None)?;
        let data: IDataObject = item.BindToHandler(None, &BHID_DataObject)?;
        // Finish reading the staged files before the drag loop returns.
        if let Ok(capability) = data.cast::<IDataObjectAsyncCapability>() {
            capability.SetAsyncMode(false)?;
        }
        Ok(data)
    }
}

#[cfg(windows)]
pub fn drag(entry: &Entry) -> Result<bool, String> {
    use windows::Win32::{System::Ole::DROPEFFECT_COPY, UI::Shell::SHDoDragDrop};
    if crate::explorer::host(&entry.full) {
        let data = shell_data(Path::new(&entry.full)).map_err(|e| e.to_string())?;
        return unsafe { SHDoDragDrop(None, &data, None, DROPEFFECT_COPY) }
            .map(|effect| effect == DROPEFFECT_COPY)
            .map_err(|e| e.to_string());
    }
    let staging = std::env::temp_dir().join(format!("VhdDrag-{}", uuid::Uuid::new_v4()));
    std::fs::create_dir(&staging).map_err(|e| e.to_string())?;
    let result = export(entry, &staging).and_then(|path| {
        // GPUI initializes OLE on this thread. Keep the files alive for the entire drag.
        let data = shell_data(&path).map_err(|e| e.to_string())?;
        unsafe { SHDoDragDrop(None, &data, None, DROPEFFECT_COPY) }
            .map(|effect| effect == DROPEFFECT_COPY)
            .map_err(|e| e.to_string())
    });
    std::fs::remove_dir_all(&staging)
        .map_err(|e| format!("Could not clear {}: {e}", staging.display()))?;
    result
}
use crate::ExplorerView;
use gpui::{AppContext, ExternalPaths, Window};

impl ExplorerView {
    pub(crate) fn import_paths(&mut self, paths: &[PathBuf], target: Option<&str>) {
        if self.dragging_out || paths.is_empty() {
            return;
        }
        self.context_menu = None;
        let dest = target.unwrap_or(&self.tab().path).to_owned();
        let Some(paths) = paths
            .iter()
            .map(|p| p.to_str().map(str::to_owned))
            .collect::<Option<Vec<_>>>()
        else {
            self.error_banner = Some("One of the Windows paths cannot be represented.".into());
            return;
        };
        self.transfer_paths(&paths, &dest, false);
    }

    pub(crate) fn pick_import(&mut self, folder: bool) {
        let dialog = rfd::FileDialog::new();
        let paths = if folder {
            dialog.pick_folder().map(|p| vec![p])
        } else {
            dialog.pick_files()
        };
        if let Some(paths) = paths {
            self.import_paths(&paths, None);
        }
    }

    pub(crate) fn pick_export(&mut self) {
        let entries = self.selected_entries();
        if entries.is_empty() {
            self.error_banner = Some("Select a file or folder to export.".into());
            return;
        }
        let Some(dest) = rfd::FileDialog::new()
            .set_title("Export to Windows")
            .pick_folder()
        else {
            return;
        };
        let paths = entries.into_iter().map(|e| e.full).collect::<Vec<_>>();
        if let Some(dest) = dest.to_str() {
            self.transfer_paths(&paths, dest, false);
        }
    }

    #[cfg(windows)]
    pub(crate) fn start_drag(
        entry: &Entry,
        window: &mut Window,
        cx: &mut gpui::App,
        view: gpui::WeakEntity<Self>,
    ) -> gpui::Entity<ExternalPaths> {
        let entry = entry.clone();
        // Start the shell modal loop outside the GPUI event borrow.
        window.defer(cx, move |window, cx| {
            cx.stop_active_drag(window);
            if view
                .update(cx, |this, cx| {
                    this.dragging_out = true;
                    this.context_menu = None;
                    this.selected.clear();
                    this.selected.insert(entry.full.clone());
                    this.status_msg = format!("Preparing {} for Windows…", entry.name);
                    cx.notify();
                })
                .is_err()
            {
                return;
            }
            cx.spawn(async move |cx| {
                let result = drag(&entry);
                let _ = view.update(cx, |this, cx| {
                    this.dragging_out = false;
                    this.status_msg = match result {
                        Ok(true) => format!("Copied {} to Windows", entry.name),
                        Ok(false) => "Drag cancelled".into(),
                        Err(e) => {
                            this.error_banner = Some(e);
                            "Export failed".into()
                        }
                    };
                    cx.notify();
                });
            })
            .detach();
        });
        cx.new(|_| ExternalPaths::default())
    }
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    #[test]
    fn reject_unsafe_windows_names() {
        for name in ["..", "a/b", "a\\b", "file:stream", "NUL.txt", "LPT1", "x."] {
            assert!(check_name(name).is_err(), "{name}");
        }
        check_name("base.apk").unwrap();
    }

    pub(crate) fn round_trip() {
        let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        let name = uuid::Uuid::new_v4().to_string();
        let source = dir.join(&name);
        let dest = dir.join("out");
        std::fs::create_dir_all(source.join("folder")).unwrap();
        std::fs::create_dir(&dest).unwrap();
        std::fs::write(source.join("folder/test.bin"), [0, 1, 255]).unwrap();
        import(std::slice::from_ref(&source), "/").unwrap();
        assert!(import(std::slice::from_ref(&source), "/").is_err());
        let entry = fs::list("/")
            .unwrap()
            .into_iter()
            .find(|e| e.name == name)
            .unwrap();
        let output = export(&entry, &dest).unwrap();
        assert_eq!(
            std::fs::read(output.join("folder/test.bin")).unwrap(),
            [0, 1, 255]
        );
        assert!(export(&entry, &dest).is_err());
        fs::call("delete", &entry.full, "", 0).unwrap();
        std::fs::remove_dir_all(dir).unwrap();
    }
}

#[cfg(all(test, windows))]
#[test]
fn shell_offers_file_and_folder_paths() {
    use windows::Win32::{
        System::{
            Com::{DVASPECT_CONTENT, FORMATETC, TYMED_HGLOBAL},
            Ole::{CF_HDROP, OleInitialize, OleUninitialize, ReleaseStgMedium},
        },
        UI::Shell::{DragQueryFileW, HDROP},
    };
    let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
    std::fs::create_dir(&dir).unwrap();
    let file = dir.join("test file.bin");
    std::fs::write(&file, [0, 1]).unwrap();
    unsafe {
        OleInitialize(None).unwrap();
        for path in [&file, &dir] {
            let data = shell_data(path).unwrap();
            let format = FORMATETC {
                cfFormat: CF_HDROP.0,
                dwAspect: DVASPECT_CONTENT.0,
                lindex: -1,
                tymed: TYMED_HGLOBAL.0 as _,
                ..Default::default()
            };
            let mut medium = data.GetData(&format).unwrap();
            let mut buf = [0u16; 1024];
            let n = DragQueryFileW(HDROP(medium.u.hGlobal.0), 0, Some(&mut buf));
            ReleaseStgMedium(&mut medium);
            assert_eq!(
                PathBuf::from(String::from_utf16(&buf[..n as usize]).unwrap()),
                *path
            );
        }
        OleUninitialize();
    }
    std::fs::remove_dir_all(dir).unwrap();
}
