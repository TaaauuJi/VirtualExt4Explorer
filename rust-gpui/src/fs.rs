use libloading::{Library, Symbol};
use std::ffi::{CStr, CString, c_char, c_int, c_uint};
use std::path::PathBuf;
use std::sync::{Mutex, OnceLock};

type EmitFn = extern "C" fn(*const c_char, c_int, u64, c_uint, c_uint, c_uint);
type RunFn = unsafe extern "C" fn(
    op: *const c_char,
    x: *const c_char,
    y: *const c_char,
    n: c_uint,
    emit: Option<EmitFn>,
) -> *const c_char;

struct Bridge {
    _lib: Library,
    run: RunFn,
}

unsafe impl Send for Bridge {}

static BRIDGE: OnceLock<Result<Mutex<Bridge>, String>> = OnceLock::new();
thread_local! {
    static EMIT_BUF: std::cell::RefCell<Vec<RawEmit>> = const { std::cell::RefCell::new(Vec::new()) };
}

struct RawEmit {
    name: String,
    is_dir: bool,
    bytes: u64,
    mode: u32,
    uid: u32,
    gid: u32,
}

extern "C" fn emit_cb(
    name: *const c_char,
    dir: c_int,
    bytes: u64,
    mode: c_uint,
    uid: c_uint,
    gid: c_uint,
) {
    let s = if name.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(name) }
            .to_string_lossy()
            .into_owned()
    };
    EMIT_BUF.with(|buf| {
        buf.borrow_mut().push(RawEmit {
            name: s,
            is_dir: dir != 0,
            bytes,
            mode,
            uid,
            gid,
        });
    });
}

const EMBEDDED_DLL: &[u8] = include_bytes!("../../build/ExplorerFS.dll");

fn find_dll() -> Result<PathBuf, String> {
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    let local = exe.with_file_name("ExplorerFS.dll");
    if local.is_file() {
        return Ok(local);
    }
    // Cargo binaries live under rust-gpui/target/<profile> (tests in deps).
    if let Some(project) = exe.ancestors().find(|p| p.ends_with("rust-gpui")) {
        let dll = project.join("../build/ExplorerFS.dll");
        if dll.is_file() {
            return Ok(dll);
        }
    }
    // Fallback: extract embedded ExplorerFS.dll so the exe works standalone.
    let temp_dir = std::env::temp_dir().join("VHDExplorer");
    std::fs::create_dir_all(&temp_dir)
        .map_err(|e| format!("Failed to create temp dir {}: {e}", temp_dir.display()))?;
    let dll_path = temp_dir.join(format!("ExplorerFS-{}.dll", EMBEDDED_DLL.len()));
    let needs_write = std::fs::metadata(&dll_path)
        .map(|m| m.len() != EMBEDDED_DLL.len() as u64)
        .unwrap_or(true);
    if needs_write {
        std::fs::write(&dll_path, EMBEDDED_DLL)
            .map_err(|e| format!("Failed to extract ExplorerFS.dll: {e}"))?;
    }
    Ok(dll_path)
}
fn get_bridge() -> Result<&'static Mutex<Bridge>, String> {
    let res = BRIDGE.get_or_init(|| {
        let dll = find_dll()?;
        let lib = unsafe { Library::new(&dll) }
            .map_err(|e| format!("Failed to load {}: {e}", dll.display()))?;
        let sym: Symbol<RunFn> = unsafe { lib.get(b"run\0") }
            .map_err(|e| format!("Missing 'run' export in ExplorerFS.dll: {e}"))?;
        let run = *sym;
        Ok(Mutex::new(Bridge { _lib: lib, run }))
    });
    res.as_ref().map_err(|e| e.clone())
}

#[derive(Clone, Debug)]
pub struct Entry {
    pub full: String,
    pub name: String,
    pub is_dir: bool,
    pub bytes: u64,
    pub bits: u32,
    pub uid: u32,
    pub gid: u32,
}

impl Entry {
    pub fn file_type(&self) -> String {
        if (self.bits & 0xf000) == 0xa000 {
            return "Link".to_string();
        }
        if self.is_dir {
            return "Folder".to_string();
        }
        if let Some(ext) = self.name.rsplit_once('.').map(|(_, e)| e) {
            if !ext.is_empty() && !self.name.starts_with('.') {
                return ext.to_uppercase();
            }
        }
        "File".to_string()
    }

    pub fn mode_octal(&self) -> String {
        format!("{:04o}", self.bits & 0o7777)
    }

    pub fn owner_str(&self) -> String {
        format!("{} : {}", self.uid, self.gid)
    }

    pub fn size_str(&self) -> String {
        if self.is_dir {
            String::new()
        } else {
            format_size(self.bytes)
        }
    }
}

pub fn format_size(n: u64) -> String {
    if n < 1024 {
        format!("{n} B")
    } else if n < 1024 * 1024 {
        format!("{:.1} KB", n as f64 / 1024.0)
    } else if n < 1024 * 1024 * 1024 {
        format!("{:.1} MB", n as f64 / (1024.0 * 1024.0))
    } else if n < 1024u64 * 1024 * 1024 * 1024 {
        format!("{:.2} GB", n as f64 / (1024.0 * 1024.0 * 1024.0))
    } else {
        format!("{:.2} TB", n as f64 / (1024.0 * 1024.0 * 1024.0 * 1024.0))
    }
}

pub fn symbolic_mode(m: u32) -> String {
    let chars = b"rwxrwxrwx";
    let mut s = [b'-'; 9];
    for i in 0..9 {
        if ((m >> (8 - i)) & 1) != 0 {
            s[i] = chars[i];
        }
    }
    if (m & 0o4000) != 0 {
        s[2] = if s[2] == b'x' { b's' } else { b'S' };
    }
    if (m & 0o2000) != 0 {
        s[5] = if s[5] == b'x' { b's' } else { b'S' };
    }
    if (m & 0o1000) != 0 {
        s[8] = if s[8] == b'x' { b't' } else { b'T' };
    }
    String::from_utf8_lossy(&s).into_owned()
}

pub fn join_linux(base: &str, name: &str) -> String {
    let trimmed = base.trim_end_matches('/');
    if trimmed.is_empty() {
        format!("/{name}")
    } else {
        format!("{trimmed}/{name}")
    }
}

pub fn parent_linux(path: &str) -> String {
    match path.rfind('/') {
        Some(0) | None => "/".to_string(),
        Some(i) => path[..i].to_string(),
    }
}

pub fn file_name_linux(path: &str) -> String {
    if path == "/" {
        "Root".to_string()
    } else {
        path.rsplit('/').next().unwrap_or(path).to_string()
    }
}

fn call_raw(
    op: &str,
    x: &str,
    y: &str,
    n: u32,
    with_emit: bool,
) -> Result<(String, Vec<RawEmit>), String> {
    let mtx = get_bridge()?;
    let guard = mtx
        .lock()
        .map_err(|_| "Filesystem lock poisoned".to_string())?;
    let c_op = CString::new(op).map_err(|_| "Invalid op".to_string())?;
    let c_x = CString::new(x).map_err(|_| "Invalid path".to_string())?;
    let c_y = CString::new(y).map_err(|_| "Invalid target".to_string())?;
    EMIT_BUF.with(|buf| buf.borrow_mut().clear());
    let ptr = unsafe {
        (guard.run)(
            c_op.as_ptr(),
            c_x.as_ptr(),
            c_y.as_ptr(),
            n,
            if with_emit { Some(emit_cb) } else { None },
        )
    };
    let msg = if ptr.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(ptr) }
            .to_string_lossy()
            .into_owned()
    };
    let rows = EMIT_BUF.with(|buf| buf.borrow_mut().drain(..).collect());
    Ok((msg, rows))
}

pub fn call(op: &str, x: &str, y: &str, n: u32) -> Result<String, String> {
    let (msg, _) = call_raw(op, x, y, n, false)?;
    if !msg.is_empty() && !matches!(op, "describe" | "detect" | "exists") {
        return Err(msg);
    }
    Ok(msg)
}

pub fn list(path: &str) -> Result<Vec<Entry>, String> {
    let (msg, rows) = call_raw("list", path, "", 0, true)?;
    if !msg.is_empty() {
        return Err(msg);
    }
    Ok(rows
        .into_iter()
        .map(|r| Entry {
            full: join_linux(path, &r.name),
            name: r.name,
            is_dir: r.is_dir,
            bytes: r.bytes,
            bits: r.mode,
            uid: r.uid,
            gid: r.gid,
        })
        .collect())
}

#[derive(Clone, Debug)]
pub struct PartitionInfo {
    pub index: u32,
    pub size: u64,
    pub current: bool,
}

pub fn parts() -> Result<Vec<PartitionInfo>, String> {
    let (msg, rows) = call_raw("parts", "", "", 0, true)?;
    if !msg.is_empty() {
        return Err(msg);
    }
    Ok(rows
        .into_iter()
        .map(|r| PartitionInfo {
            index: r.mode,
            size: r.bytes,
            current: r.is_dir,
        })
        .collect())
}

#[cfg(test)]
mod tests {
    #[test]
    #[ignore = "requires VHD_TEST_IMAGE pointing to a disposable ext4 fixture"]
    fn open_list_close() {
        let image = std::env::var("VHD_TEST_IMAGE").unwrap();
        super::call("open", &image, "", 0).unwrap();
        crate::transfer::tests::round_trip();
        let rows = super::list("/");
        let preview = (|| -> Result<crate::preview::Preview, String> {
            let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
            std::fs::write(&dir, "ro.test=true").unwrap();
            let name = format!("{}.prop", uuid::Uuid::new_v4());
            let path = format!("/{name}");
            let result = super::call("importFile", dir.to_str().unwrap(), &path, 0);
            std::fs::remove_file(dir).unwrap();
            result?;
            let entry = super::list("/")?
                .into_iter()
                .find(|e| e.name == name)
                .unwrap();
            let preview = crate::preview::read(&entry);
            super::call("delete", &path, "", 0)?;
            preview
        })();
        super::call("close", "", "", 0).unwrap();
        assert!(
            matches!(preview.unwrap(), crate::preview::Preview::Text(s) if s == "ro.test=true")
        );
        assert!(rows.unwrap().iter().any(|entry| entry.name == "lost+found"));
    }
}
