#![windows_subsystem = "windows"]

mod explorer;
mod fs;
mod icons;
mod preview;
mod theme;
mod transfer;

use fs::{Entry, PartitionInfo};
use gpui::{
    AnyElement, App, Bounds, Context, FocusHandle, InteractiveElement, IntoElement, KeyDownEvent,
    MouseButton, MouseDownEvent, ParentElement, Render, SharedString, StatefulInteractiveElement,
    Styled, TitlebarOptions, Window, WindowBounds, WindowControlArea, WindowOptions, div,
    prelude::*, px, size, svg,
};
use std::collections::{HashMap, HashSet};
use theme::Palette;

#[derive(Clone, Copy, PartialEq, Eq)]
enum ViewMode {
    Details,
    List,
    Icons,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum SortKey {
    Name,
    Size,
    Type,
    Mode,
}

impl SortKey {
    fn label(self) -> &'static str {
        match self {
            SortKey::Name => "Name",
            SortKey::Size => "Size",
            SortKey::Type => "Type",
            SortKey::Mode => "Mode",
        }
    }
}

#[derive(Clone)]
struct TabState {
    path: String,
    query: String,
    sort: SortKey,
    desc: bool,
    view: ViewMode,
    back: Vec<String>,
    forward: Vec<String>,
    rows: Vec<Entry>,
}

impl TabState {
    fn new(path: &str) -> Self {
        Self {
            path: path.to_string(),
            query: String::new(),
            sort: SortKey::Name,
            desc: false,
            view: ViewMode::Details,
            back: Vec::new(),
            forward: Vec::new(),
            rows: Vec::new(),
        }
    }
}

#[derive(Clone)]
enum InputKind {
    NewFolder,
    NewFile,
    Rename,
    EditPath,
    SetTag,
    Search,
}

struct InputModal {
    kind: InputKind,
    title: String,
    value: String,
}

struct PermModal {
    targets: Vec<Entry>,
    mode: u32,
    uid: String,
    gid: String,
    recursive: bool,
    has_dir: bool,
}

struct ContextMenu {
    x: f32,
    y: f32,
    has_selection: bool,
}

struct ExplorerView {
    focus_handle: FocusHandle,
    preview: Option<(String, preview::Preview)>,
    locations: Vec<(&'static str, String)>,
    dragging_out: bool,
    dark: bool,
    mounted: bool,
    source: String,
    status_msg: String,
    sidebar_open: bool,
    inspector_open: bool,
    show_partitions: bool,
    show_collapsed_crumbs: bool,
    tabs: Vec<TabState>,
    active_tab: usize,
    selected: HashSet<String>,
    pins: Vec<String>,
    shelf: Vec<String>,
    tags: HashMap<String, String>,
    clip: Vec<String>,
    clip_cut: bool,
    clip_sequence: u32,
    partitions: Vec<PartitionInfo>,
    context_menu: Option<ContextMenu>,
    input_modal: Option<InputModal>,
    perm_modal: Option<PermModal>,
    error_banner: Option<String>,
}

impl ExplorerView {
    fn new(cx: &mut Context<Self>) -> Self {
        Self {
            focus_handle: cx.focus_handle(),
            preview: None,
            locations: explorer::locations(),
            dragging_out: false,
            dark: true,
            mounted: false,
            source: String::new(),
            status_msg: String::new(),
            sidebar_open: true,
            inspector_open: false,
            show_partitions: false,
            show_collapsed_crumbs: false,
            tabs: vec![TabState::new("/")],
            active_tab: 0,
            selected: HashSet::new(),
            pins: Vec::new(),
            shelf: Vec::new(),
            tags: HashMap::new(),
            clip: Vec::new(),
            clip_cut: false,
            clip_sequence: 0,
            partitions: Vec::new(),
            context_menu: None,
            input_modal: None,
            perm_modal: None,
            error_banner: None,
        }
    }

    fn pal(&self) -> Palette {
        if self.dark {
            theme::dark()
        } else {
            theme::light()
        }
    }

    fn tab(&self) -> &TabState {
        &self.tabs[self.active_tab.min(self.tabs.len() - 1)]
    }

    fn tab_mut(&mut self) -> &mut TabState {
        let idx = self.active_tab.min(self.tabs.len() - 1);
        &mut self.tabs[idx]
    }

    fn filtered_rows(&self) -> Vec<Entry> {
        let t = self.tab();
        let q = t.query.to_lowercase();
        let mut rows: Vec<Entry> = t
            .rows
            .iter()
            .filter(|e| {
                if q.is_empty() {
                    return true;
                }
                let tag = self.tags.get(&e.full).map(String::as_str).unwrap_or("");
                format!("{} {} {}", e.full, tag, e.file_type())
                    .to_lowercase()
                    .contains(&q)
            })
            .cloned()
            .collect();

        let sort = t.sort;
        let desc = t.desc;
        if sort == SortKey::Name {
            rows.sort_by_cached_key(|e| (!e.is_dir, e.name.to_lowercase()));
            if desc {
                let split = rows.partition_point(|e| e.is_dir);
                rows[..split].reverse();
                rows[split..].reverse();
            }
            return rows;
        }
        rows.sort_by(|a, b| {
            let dir_ord = b.is_dir.cmp(&a.is_dir);
            if dir_ord != std::cmp::Ordering::Equal {
                return dir_ord;
            }
            let ord = match sort {
                SortKey::Name => a.name.to_lowercase().cmp(&b.name.to_lowercase()),
                SortKey::Size => a.bytes.cmp(&b.bytes),
                SortKey::Type => a.file_type().cmp(&b.file_type()),
                SortKey::Mode => a.bits.cmp(&b.bits),
            };
            if desc { ord.reverse() } else { ord }
        });
        rows
    }

    fn selected_entries(&self) -> Vec<Entry> {
        if self.selected.is_empty() {
            return Vec::new();
        }
        self.tab()
            .rows
            .iter()
            .filter(|e| self.selected.contains(&e.full))
            .cloned()
            .collect()
    }

    fn open_source(&mut self, path: String) {
        self.error_banner = None;
        if path.is_empty() {
            self.error_banner = Some("No installation found.".to_string());
            return;
        }
        match fs::call("open", &path, "", 0) {
            Ok(_) => {
                self.mounted = true;
                self.source = fs::call("describe", "", "", 0).unwrap_or_default();
                self.status_msg = self.source.clone();
                self.reset_tabs();
                self.selected.clear();
                self.pins.clear();
                self.shelf.clear();
                self.tags.clear();
                self.clip.clear();
                self.partitions = fs::parts().unwrap_or_default();
                self.reload_active();
            }
            Err(e) => self.error_banner = Some(e),
        }
    }

    fn allow_close(&mut self, cx: &mut Context<Self>) -> bool {
        if self.mounted {
            self.unmount();
            cx.notify();
        }
        !self.mounted
    }

    fn unmount(&mut self) {
        if !self.mounted {
            self.clear_mount();
            return;
        }
        if let Err(err) = fs::call("close", "", "", 0) {
            self.error_banner = Some(err);
            return;
        }
        self.clear_mount();
    }

    fn clear_mount(&mut self) {
        self.error_banner = None;
        self.status_msg.clear();
        self.pins.clear();
        self.shelf.clear();
        self.tags.clear();
        self.tabs = vec![TabState::new("/")];
        self.active_tab = 0;
        self.clip.clear();
        self.mounted = false;
        self.source.clear();
        self.selected.clear();
        self.context_menu = None;
        self.input_modal = None;
        self.perm_modal = None;
        self.show_partitions = false;
    }

    fn reload_active(&mut self) {
        self.context_menu = None;
        let path = self.tab().path.clone();
        match explorer::list(&path) {
            Ok(rows) => {
                self.tab_mut().rows = rows;
                self.error_banner = None;
            }
            Err(e) => {
                self.tab_mut().rows.clear();
                self.error_banner = Some(e);
            }
        }
    }

    fn go(&mut self, path: &str) {
        self.context_menu = None;
        let norm = match explorer::normalize(path) {
            Ok(path) => path,
            Err(e) => {
                self.error_banner = Some(e);
                return;
            }
        };
        if !explorer::host(&norm) && !self.mounted {
            self.error_banner = Some("Open a disk image first.".into());
            return;
        }
        match explorer::list(&norm) {
            Ok(rows) => {
                let prev = self.tab().path.clone();
                let t = self.tab_mut();
                if norm != prev {
                    t.back.push(prev);
                    t.forward.clear();
                }
                t.path = norm.clone();
                t.rows = rows;
                t.query.clear();
                self.selected.clear();
                self.status_msg = norm;
                self.show_collapsed_crumbs = false;
                self.error_banner = None;
            }
            Err(e) => self.error_banner = Some(e),
        }
    }

    fn history(&mut self, back: bool) {
        self.context_menu = None;
        let current = self.tab().path.clone();
        let target = {
            let t = self.tab_mut();
            if back { t.back.pop() } else { t.forward.pop() }
        };
        if let Some(path) = target {
            match explorer::list(&path) {
                Err(e) => {
                    let t = self.tab_mut();
                    if back {
                        t.back.push(path);
                    } else {
                        t.forward.push(path);
                    }
                    self.error_banner = Some(e);
                }
                Ok(rows) => {
                    let t = self.tab_mut();
                    if back {
                        t.forward.push(current);
                    } else {
                        t.back.push(current);
                    }
                    t.path = path.clone();
                    t.query.clear();
                    t.rows = rows;
                    self.status_msg = path;
                    self.error_banner = None;
                    self.selected.clear();
                }
            }
        }
    }

    fn new_tab(&mut self, path: &str) {
        self.context_menu = None;
        self.tabs.push(TabState::new(path));
        self.activate(self.tabs.len() - 1);
    }

    fn close_tab(&mut self, idx: usize) {
        if self.tabs.len() <= 1 || idx >= self.tabs.len() {
            return;
        }
        self.tabs.remove(idx);
        let active = if idx < self.active_tab {
            self.active_tab - 1
        } else {
            self.active_tab.min(self.tabs.len() - 1)
        };
        self.activate(active);
    }

    fn open_folder_tab(&mut self) {
        if let [entry] = self.selected_entries().as_slice() {
            if entry.is_dir {
                self.new_tab(&entry.full);
            }
        }
    }

    fn open_selected(&mut self) {
        self.context_menu = None;
        let sel = self.selected_entries();
        if sel.len() != 1 {
            return;
        }
        if sel[0].is_dir {
            self.go(&sel[0].full);
        } else if !self.mounted
            && explorer::host(&sel[0].full)
            && matches!(
                sel[0].file_type().as_str(),
                "VHD" | "VHDX" | "VDI" | "IMG" | "RAW"
            )
        {
            self.open_source(sel[0].full.clone());
        } else {
            self.error_banner = None;
            match preview::read(&sel[0]) {
                Ok(content) => self.preview = Some((sel[0].name.clone(), content)),
                Err(err) => self.error_banner = Some(err),
            }
        }
    }

    fn collect_clip(&mut self, cut: bool) {
        let sel = self.selected_entries();
        if sel.is_empty() {
            return;
        }
        self.clip = sel.into_iter().map(|e| e.full).collect();
        self.clip_cut = cut;
        self.clip_sequence =
            unsafe { windows::Win32::System::DataExchange::GetClipboardSequenceNumber() };
        self.status_msg = format!(
            "{} items ready to {}",
            self.clip.len(),
            if cut { "move" } else { "copy" }
        );
    }

    fn paste_current(&mut self, cx: &mut Context<Self>) {
        let sequence =
            unsafe { windows::Win32::System::DataExchange::GetClipboardSequenceNumber() };
        if self.clip.is_empty() || sequence != self.clip_sequence {
            if let Some(item) = cx.read_from_clipboard() {
                for entry in item.entries() {
                    if let gpui::ClipboardEntry::ExternalPaths(paths) = entry {
                        self.import_paths(paths.paths(), None);
                        return;
                    }
                }
            }
            self.error_banner =
                Some("Copy files in Windows Explorer or select disk items to copy first.".into());
            return;
        }
        self.paste_into(&self.tab().path.clone());
    }

    fn paste_into(&mut self, dest: &str) {
        if self.clip.is_empty() {
            return;
        }
        let paths = self.clip.clone();
        self.transfer_paths(&paths, dest, self.clip_cut);
        if self.clip_cut && self.error_banner.is_none() {
            self.clip.clear();
        }
    }

    fn delete_selected(&mut self) {
        if explorer::host(&self.tab().path) {
            let entries = self.selected_entries();
            if entries.is_empty() || self.tab().path == explorer::PC {
                return;
            }
            let result = explorer::recycle(&entries);
            self.selected.clear();
            self.reload_active();
            if let Err(err) = result {
                self.error_banner = Some(err);
            }
            return;
        }
        let sel = self.selected_entries();
        if sel.is_empty() {
            return;
        }
        for e in sel {
            if let Err(err) = fs::call("delete", &e.full, "", 0) {
                self.error_banner = Some(err);
                break;
            }
        }
        let _ = fs::call("flush", "", "", 0);
        self.selected.clear();
        self.reload_active();
    }

    fn open_perm_modal(&mut self) {
        if explorer::host(&self.tab().path) {
            return;
        }
        let sel = self.selected_entries();
        if sel.is_empty() {
            return;
        }
        let first = &sel[0];
        let has_dir = sel.iter().any(|e| e.is_dir);
        self.perm_modal = Some(PermModal {
            mode: first.bits & 0o7777,
            uid: first.uid.to_string(),
            gid: first.gid.to_string(),
            recursive: false,
            has_dir,
            targets: sel,
        });
        self.context_menu = None;
    }

    fn apply_perm_modal(&mut self) {
        let Some(pm) = self.perm_modal.take() else {
            return;
        };
        let uid: u32 = match pm.uid.trim().parse() {
            Ok(v) => v,
            Err(_) => {
                self.error_banner = Some("UID must be a non-negative integer.".to_string());
                return;
            }
        };
        let gid: u32 = match pm.gid.trim().parse() {
            Ok(v) => v,
            Err(_) => {
                self.error_banner = Some("GID must be a non-negative integer.".to_string());
                return;
            }
        };
        let rec_flag = if pm.recursive { "recursive" } else { "" };
        for e in &pm.targets {
            let _ = fs::call("chmod", &e.full, rec_flag, pm.mode);
            let _ = fs::call("chown", &e.full, &gid.to_string(), uid);
        }
        let _ = fs::call("flush", "", "", 0);
        self.reload_active();
    }

    fn open_input(&mut self, kind: InputKind, title: &str, value: &str) {
        self.input_modal = Some(InputModal {
            kind,
            title: title.to_string(),
            value: value.to_string(),
        });
        self.context_menu = None;
    }

    fn submit_input(&mut self) {
        let Some(modal) = self.input_modal.take() else {
            return;
        };
        let val = modal.value.trim().to_string();
        if explorer::host(&self.tab().path)
            && matches!(
                modal.kind,
                InputKind::NewFolder | InputKind::NewFile | InputKind::Rename
            )
        {
            let result = self.windows_edit(&modal.kind, &val);
            self.reload_active();
            if let Err(err) = result {
                self.error_banner = Some(err);
            }
            return;
        }
        match modal.kind {
            InputKind::EditPath => {
                if !val.is_empty() {
                    self.go(&val);
                }
            }
            InputKind::Search => {
                self.selected.clear();
                self.tab_mut().query = val;
            }
            InputKind::NewFolder => {
                if !val.is_empty() && !val.contains('/') {
                    let dest = fs::join_linux(&self.tab().path, &val);
                    if let Err(e) = fs::call("mkdir", "", &dest, 0) {
                        self.error_banner = Some(e);
                    }
                    let _ = fs::call("flush", "", "", 0);
                    self.reload_active();
                }
            }
            InputKind::NewFile => {
                if !val.is_empty() && !val.contains('/') {
                    let dest = fs::join_linux(&self.tab().path, &val);
                    if let Err(e) = fs::call("touch", "", &dest, 0) {
                        self.error_banner = Some(e);
                    }
                    let _ = fs::call("flush", "", "", 0);
                    self.reload_active();
                }
            }
            InputKind::Rename => {
                let sel = self.selected_entries();
                if sel.len() == 1 && !val.is_empty() && !val.contains('/') {
                    let dest = fs::join_linux(&explorer::parent(&sel[0].full), &val);
                    if let Err(e) = fs::call("move", &sel[0].full, &dest, 0) {
                        self.error_banner = Some(e);
                    }
                    let _ = fs::call("flush", "", "", 0);
                    self.selected.clear();
                    self.reload_active();
                }
            }
            InputKind::SetTag => {
                let sel = self.selected_entries();
                for e in sel {
                    if val.is_empty() {
                        self.tags.remove(&e.full);
                    } else {
                        self.tags.insert(e.full, val.clone());
                    }
                }
            }
        }
    }

    fn handle_key(&mut self, ev: &KeyDownEvent, _window: &mut Window, cx: &mut Context<Self>) {
        let key = ev.keystroke.key.as_str();
        let ctrl = ev.keystroke.modifiers.control;

        if self.preview.is_some() {
            if matches!(key, "escape" | "space" | " ") {
                self.preview = None;
                cx.notify();
            }
            return;
        }
        // Handle modals first
        if let Some(ref mut modal) = self.input_modal {
            match key {
                "v" if ctrl => {
                    if let Some(text) = cx.read_from_clipboard().and_then(|item| item.text()) {
                        if matches!(modal.kind, InputKind::EditPath) {
                            modal.value.clear();
                        }
                        modal.value.push_str(text.trim());
                        cx.notify();
                    }
                }
                "escape" => {
                    self.input_modal = None;
                    cx.notify();
                }
                "enter" => {
                    self.submit_input();
                    cx.notify();
                }
                "backspace" => {
                    modal.value.pop();
                    cx.notify();
                }
                _ => {
                    if let Some(ch) = ev.keystroke.key_char.as_deref() {
                        modal.value.push_str(ch);
                        cx.notify();
                    } else if key.len() == 1 && !ctrl {
                        modal.value.push_str(key);
                        cx.notify();
                    }
                }
            }
            return;
        }

        if key == "escape" {
            self.context_menu = None;
            self.perm_modal = None;
            self.show_partitions = false;
            self.show_collapsed_crumbs = false;
            self.error_banner = None;
            cx.notify();
            return;
        }

        if self.perm_modal.is_some() || !self.browsing() {
            return;
        }

        if ctrl {
            match key {
                "a" => self.selected = self.filtered_rows().into_iter().map(|e| e.full).collect(),
                "enter" => self.open_folder_tab(),
                "tab" => {
                    let n = self.tabs.len();
                    self.activate(
                        (self.active_tab
                            + if ev.keystroke.modifiers.shift {
                                n - 1
                            } else {
                                1
                            })
                            % n,
                    );
                }
                "t" => self.new_tab(&self.tab().path.clone()),
                "w" => self.close_tab(self.active_tab),
                "l" => self.open_input(
                    InputKind::EditPath,
                    "Go to folder",
                    &self.tab().path.clone(),
                ),
                "f" => self.open_input(
                    InputKind::Search,
                    "Filter current folder",
                    &self.tab().query.clone(),
                ),
                "c" => self.collect_clip(false),
                "x" => self.collect_clip(true),
                "v" => self.paste_current(cx),
                "i" if !explorer::host(&self.tab().path) => self.pick_import(false),
                "e" => self.pick_export(),
                "n" => self.open_input(InputKind::NewFolder, "New folder", ""),
                _ => return,
            }
        } else {
            match key {
                "f2" => {
                    if let Some(first) = self.selected_entries().first().cloned() {
                        self.open_input(InputKind::Rename, "Rename", &first.name);
                    }
                }
                "f5" => self.reload_active(),
                "delete" => self.delete_selected(),
                "backspace" => {
                    let parent = explorer::parent(&self.tab().path);
                    self.go(&parent);
                }
                "enter" | "space" | " " => self.open_selected(),
                _ => return,
            }
        }
        cx.notify();
    }

    fn folder_icon(p: Palette, size_px: f32) -> AnyElement {
        div()
            .w(px(size_px))
            .h(px(size_px * 0.82))
            .relative()
            .flex_shrink_0()
            .child(
                div()
                    .w(px(size_px * 0.45))
                    .h(px(size_px * 0.25))
                    .rounded_tl(px(2.0))
                    .rounded_tr(px(2.0))
                    .bg(p.folder_base),
            )
            .child(
                div()
                    .w(px(size_px))
                    .h(px(size_px * 0.65))
                    .rounded(px(2.5))
                    .bg(p.folder_top)
                    .mt(px(-1.0)),
            )
            .into_any_element()
    }

    fn file_icon(name: &str, ftype: &str, size_px: f32) -> AnyElement {
        let icon = match ftype {
            "APK" | "APKS" | "XAPK" | "AAB" | "APEX" => "icons/android.svg",
            "DEX" | "ODEX" | "VDEX" | "OAT" | "ART" | "SO" | "ELF" | "BIN" => "icons/chip.svg",
            "DB" | "SQLITE" | "SQLITE3" => "icons/database.svg",
            "SH" | "RC" | "BAT" => "icons/terminal.svg",
            "PROP" | "CONF" | "XML" | "JSON" | "SMALI" | "KT" | "JAVA" => "icons/code.svg",
            "ZIP" | "JAR" | "GZ" | "TAR" | "XZ" | "RAR" | "7Z" => "icons/package.svg",
            "PNG" | "JPG" | "JPEG" | "GIF" | "WEBP" | "BMP" => "icons/picture.svg",
            "IMG" | "VDI" | "VHD" | "VHDX" => "icons/drive.svg",
            "Link" => "icons/link.svg",
            _ => "icons/document.svg",
        };
        svg()
            .path(icon)
            .size(px(size_px))
            .flex_shrink_0()
            .text_color(theme::file_badge_color(name, ftype))
            .into_any_element()
    }
    fn render_titlebar(&mut self, window: &mut Window, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let is_max = window.is_maximized();
        let folder_name = explorer::title(&self.tab().path);
        let search_label = if self.browsing() {
            if self.tab().query.is_empty() {
                format!("Search {folder_name} (Ctrl+F)")
            } else {
                self.tab().query.clone()
            }
        } else {
            "Open an image or AOW rootfs to begin".to_string()
        };

        div()
            .h(px(44.0))
            .px(px(10.0))
            .flex()
            .items_center()
            .justify_between()
            .bg(p.shell_bg)
            .flex_shrink_0()
            // Left cluster
            .child(
                div()
                    .w(px(226.0))
                    .flex()
                    .items_center()
                    .gap(px(4.0))
                    .child(
                        gpui::img(std::sync::Arc::new(gpui::Image::from_bytes(
                            gpui::ImageFormat::Png,
                            include_bytes!("../assets/logo.png").to_vec(),
                        )))
                        .w(px(26.0))
                        .h(px(26.0))
                        .mr(px(6.0)),
                    )
                    .child(
                        self.icon_btn("tb-back", "icons/back.svg", p, cx, |this, _, cx| {
                            if this.browsing() {
                                this.history(true);
                                cx.notify();
                            }
                        }),
                    )
                    .child(
                        self.icon_btn("tb-fwd", "icons/forward.svg", p, cx, |this, _, cx| {
                            if this.browsing() {
                                this.history(false);
                                cx.notify();
                            }
                        }),
                    )
                    .child(
                        self.icon_btn("tb-ref", "icons/refresh.svg", p, cx, |this, _, cx| {
                            if this.browsing() {
                                this.reload_active();
                                cx.notify();
                            }
                        }),
                    )
                    .child(
                        self.icon_btn("tb-edit", "icons/edit.svg", p, cx, |this, _, cx| {
                            if this.browsing() {
                                let path = this.tab().path.clone();
                                this.open_input(InputKind::EditPath, "Go to folder", &path);
                                cx.notify();
                            }
                        }),
                    )
                    .child(div().ml(px(12.0)).child(self.icon_btn(
                        "tb-side",
                        "icons/sidebar.svg",
                        p,
                        cx,
                        |this, _, cx| {
                            this.sidebar_open = !this.sidebar_open;
                            cx.notify();
                        },
                    ))),
            )
            .child(
                div()
                    .flex_1()
                    .h_full()
                    .window_control_area(WindowControlArea::Drag),
            )
            // Centered Search Pill
            .child(
                div()
                    .id("search-pill")
                    .w(px(380.0))
                    .h(px(30.0))
                    .px(px(12.0))
                    .rounded(px(8.0))
                    .bg(p.search_bg)
                    .border_1()
                    .border_color(p.card_border)
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .cursor_pointer()
                    .on_click(cx.listener(|this, _, _, cx| {
                        if this.browsing() {
                            let q = this.tab().query.clone();
                            this.open_input(InputKind::Search, "Filter current folder", &q);
                            cx.notify();
                        }
                    }))
                    .child(
                        svg()
                            .path("icons/search.svg")
                            .size(px(13.0))
                            .text_color(p.ink_muted),
                    )
                    .child(
                        div()
                            .text_size(px(12.5))
                            .text_color(if self.browsing() && !self.tab().query.is_empty() {
                                p.ink
                            } else {
                                p.ink_subtle
                            })
                            .child(search_label),
                    ),
            )
            .child(
                div()
                    .flex_1()
                    .h_full()
                    .window_control_area(WindowControlArea::Drag),
            )
            .child(
                div()
                    .id("theme-switch")
                    .flex()
                    .items_center()
                    .gap(px(6.0))
                    .mr(px(10.0))
                    .px(px(10.0))
                    .h(px(30.0))
                    .rounded(px(7.0))
                    .bg(p.surface_bg)
                    .hover(move |s| s.bg(p.surface_hover))
                    .cursor_pointer()
                    .text_size(px(12.0))
                    .text_color(p.ink)
                    .child(
                        svg()
                            .path(if self.dark {
                                "icons/sun.svg"
                            } else {
                                "icons/moon.svg"
                            })
                            .size(px(16.0))
                            .text_color(p.ink),
                    )
                    .child(if self.dark { "Light" } else { "Dark" })
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.dark = !this.dark;
                        cx.notify();
                    })),
            )
            // Right window caption buttons
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(2.0))
                    .child(
                        div()
                            .id("win-min")
                            .w(px(36.0))
                            .h(px(28.0))
                            .rounded(px(6.0))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_color(p.ink_muted)
                            .hover(move |s| s.bg(p.surface_hover).text_color(p.ink))
                            .cursor_pointer()
                            .flex_shrink_0()
                            .on_click(|_, window, _| window.minimize_window())
                            .child(svg().path("icons/min.svg").size(px(17.0)).text_color(p.ink)),
                    )
                    .child(
                        div()
                            .id("win-max")
                            .w(px(36.0))
                            .h(px(28.0))
                            .rounded(px(6.0))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_color(p.ink_muted)
                            .hover(move |s| s.bg(p.surface_hover).text_color(p.ink))
                            .cursor_pointer()
                            .flex_shrink_0()
                            .on_click(|_, window, _| toggle_maximize(window))
                            .child(
                                svg()
                                    .path(if is_max {
                                        "icons/restore.svg"
                                    } else {
                                        "icons/max.svg"
                                    })
                                    .size(px(17.0))
                                    .text_color(p.ink),
                            ),
                    )
                    .child(
                        div()
                            .id("win-close")
                            .w(px(36.0))
                            .h(px(28.0))
                            .rounded(px(6.0))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_color(p.ink_muted)
                            .hover(move |s| s.bg(p.danger).text_color(p.accent_text))
                            .cursor_pointer()
                            .flex_shrink_0()
                            .on_click(cx.listener(|this, _, window, cx| {
                                if this.allow_close(cx) {
                                    window.remove_window();
                                }
                            }))
                            .child(
                                svg()
                                    .path("icons/close.svg")
                                    .size(px(17.0))
                                    .text_color(p.ink),
                            ),
                    ),
            )
            .into_any_element()
    }

    fn icon_btn(
        &self,
        id: &'static str,
        icon_path: &'static str,
        p: Palette,
        cx: &mut Context<Self>,
        on_click: impl Fn(&mut Self, &mut Window, &mut Context<Self>) + 'static,
    ) -> AnyElement {
        div()
            .id(id)
            .w(px(28.0))
            .h(px(28.0))
            .rounded(px(7.0))
            .flex()
            .items_center()
            .justify_center()
            .text_color(p.ink_muted)
            .cursor_pointer()
            .hover(move |s| s.bg(p.surface_hover).text_color(p.ink))
            .on_click(cx.listener(move |this, _, window, cx| {
                on_click(this, window, cx);
            }))
            .child(svg().path(icon_path).size(px(14.5)).text_color(p.ink_muted))
            .into_any_element()
    }

    fn render_home(&mut self, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        div()
            .flex_1()
            .flex()
            .items_center()
            .justify_center()
            .child(
                div()
                    .w(px(520.0))
                    .p(px(32.0))
                    .rounded(px(14.0))
                    .bg(p.card_bg)
                    .border_1()
                    .border_color(p.card_border)
                    .flex()
                    .flex_col()
                    .gap(px(10.0))
                    // Header row: VHD EXPLORER + compact theme toggle
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .mb(px(4.0))
                            .child(
                                div()
                                    .text_size(px(11.0))
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(p.accent)
                                    .child("VHD EXPLORER"),
                            )
                            .child(self.icon_btn(
                                "home-theme",
                                if self.dark {
                                    "icons/sun.svg"
                                } else {
                                    "icons/moon.svg"
                                },
                                p,
                                cx,
                                |this, _, cx| {
                                    this.dark = !this.dark;
                                    cx.notify();
                                },
                            )),
                    )
                    .child(
                        div()
                            .text_size(px(26.0))
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(p.ink)
                            .child("Browse files"),
                    )
                    .child(
                        div()
                            .text_size(px(13.5))
                            .text_color(p.ink_muted)
                            .mb(px(12.0))
                            .child("Open a VHD/VHDX/VDI/raw disk image or a GameLoop AOW rootfs folder. Changes are written directly to the mounted filesystem."),
                    )
                    // Open disk image
                    .child(
                        div()
                            .id("btn-open-img")
                            .px(px(14.0))
                            .py(px(11.0))
                            .rounded(px(8.0))
                            .bg(p.accent)
                            .text_color(p.accent_text)
                            .text_size(px(13.5))
                            .font_weight(gpui::FontWeight::MEDIUM)
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(path) = rfd::FileDialog::new()
                                    .add_filter("Disk images", &["vhd", "vhdx", "vdi", "img", "bin", "raw"])
                                    .pick_file()
                                {
                                    this.open_source(path.to_string_lossy().into_owned());
                                    cx.notify();
                                }
                            }))
                            .child("Open disk image…"),
                    )
                    .child(div().id("home-windows").px(px(14.0)).py(px(10.0)).rounded(px(8.0))
                        .cursor_pointer().text_size(px(13.5)).hover(move |s|s.bg(p.surface_hover))
                        .on_click(cx.listener(|this,_,_,cx|{
                            this.tabs=vec![TabState::new(explorer::PC)];
                            this.activate(0);
                            cx.notify();
                        })).child("Browse Windows"))
                    // Choose AOW folder
                    .child(
                        div()
                            .id("btn-open-aow")
                            .px(px(14.0))
                            .py(px(10.0))
                            .rounded(px(8.0))
                            .text_color(p.ink)
                            .text_size(px(13.5))
                            .cursor_pointer()
                            .hover(move |s| s.bg(p.surface_hover))
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(path) = rfd::FileDialog::new().pick_folder() {
                                    this.open_source(path.to_string_lossy().into_owned());
                                    cx.notify();
                                }
                            }))
                            .child("Choose AOW root folder…"),
                    )
                    // Detect GameLoop
                    .child(
                        div()
                            .id("btn-detect")
                            .px(px(14.0))
                            .py(px(10.0))
                            .rounded(px(8.0))
                            .text_color(p.ink)
                            .text_size(px(13.5))
                            .cursor_pointer()
                            .hover(move |s| s.bg(p.surface_hover))
                            .on_click(cx.listener(|this, _, _, cx| {
                                let found = fs::call("detect", "", "", 0).unwrap_or_default();
                                this.open_source(found);
                                cx.notify();
                            }))
                            .child("Detect GameLoop installation"),
                    ),
            )
            .into_any_element()
    }

    fn render_sidebar(&mut self, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let mut side = div()
            .w(px(236.0))
            .ml(px(8.0))
            .mr(px(8.0))
            .mb(px(8.0))
            .flex()
            .flex_col()
            .justify_between();

        let mut top = div()
            .id("places")
            .flex_1()
            .flex()
            .flex_col()
            .gap(px(2.0))
            .overflow_y_scroll();

        // Root /
        top = top.child(
            div()
                .id("side-root")
                .px(px(10.0))
                .py(px(6.0))
                .rounded(px(7.0))
                .flex()
                .items_center()
                .gap(px(8.0))
                .text_size(px(13.0))
                .text_color(p.ink)
                .cursor_pointer()
                .hover(move |s| s.bg(p.surface_hover))
                .on_click(cx.listener(|this, _, _, cx| {
                    if this.mounted {
                        this.switch_side(false);
                        this.go("/");
                    } else {
                        this.switch_side(false);
                    }
                    cx.notify();
                }))
                .child(
                    svg()
                        .path("icons/home.svg")
                        .size(px(14.0))
                        .text_color(p.ink_muted),
                )
                .child(if self.mounted {
                    "Mounted disk"
                } else {
                    "Open disk image…"
                }),
        );

        top = top.child(
            div()
                .px(px(10.0))
                .pt(px(10.0))
                .pb(px(4.0))
                .text_size(px(11.5))
                .text_color(p.ink_subtle)
                .child("Windows"),
        );
        for (i, (name, path)) in self.locations.clone().into_iter().enumerate() {
            let active = self.tab().path == path;
            top = top.child(
                div()
                    .id(("location", i))
                    .px(px(10.0))
                    .py(px(6.0))
                    .rounded(px(7.0))
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .text_size(px(13.0))
                    .cursor_pointer()
                    .when(active, |s| s.bg(p.pill_selected))
                    .hover(move |s| s.bg(p.surface_hover))
                    .child(
                        svg()
                            .path(if i == 0 {
                                "icons/drive.svg"
                            } else {
                                "icons/folder.svg"
                            })
                            .size(px(15.0))
                            .text_color(p.ink_muted),
                    )
                    .child(name)
                    .on_click(cx.listener(move |this, _, _, cx| {
                        if !explorer::host(&this.tab().path) {
                            this.switch_side(true);
                        }
                        if this.tab().path != path {
                            this.go(&path);
                        }
                        cx.notify();
                    })),
            );
        }
        // Favorites
        top = top.child(
            div()
                .px(px(10.0))
                .pt(px(12.0))
                .pb(px(4.0))
                .text_size(px(11.5))
                .font_weight(gpui::FontWeight::SEMIBOLD)
                .text_color(p.ink_subtle)
                .child("Favorites"),
        );
        top = top.child(
            div()
                .id("side-pin")
                .px(px(10.0))
                .py(px(6.0))
                .rounded(px(7.0))
                .text_size(px(13.0))
                .text_color(p.ink)
                .cursor_pointer()
                .hover(move |s| s.bg(p.surface_hover))
                .on_click(cx.listener(|this, _, _, cx| {
                    let cur = this.tab().path.clone();
                    if !this.pins.contains(&cur) {
                        this.pins.push(cur);
                    }
                    cx.notify();
                }))
                .child("Pin this folder"),
        );
        for (i, pin) in self.pins.clone().into_iter().enumerate() {
            let label = explorer::title(&pin);
            top = top.child(
                div()
                    .id(SharedString::from(format!("pin-{i}")))
                    .px(px(10.0))
                    .py(px(6.0))
                    .rounded(px(7.0))
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .text_size(px(13.0))
                    .text_color(p.ink)
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(move |this, _, _, cx| {
                        this.go(&pin);
                        cx.notify();
                    }))
                    .child(Self::folder_icon(p, 14.0))
                    .child(label),
            );
        }

        // Partitions Card
        let mut part_card = div()
            .mt(px(10.0))
            .p(px(6.0))
            .rounded(px(10.0))
            .bg(p.surface_bg)
            .flex()
            .flex_col()
            .gap(px(2.0))
            .child(
                div()
                    .id("side-parts")
                    .px(px(8.0))
                    .py(px(6.0))
                    .rounded(px(7.0))
                    .text_size(px(13.0))
                    .text_color(p.ink)
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.show_partitions = !this.show_partitions;
                        this.partitions = fs::parts().unwrap_or_default();
                        cx.notify();
                    }))
                    .child("Partitions"),
            );
        if self.show_partitions {
            for pt in self.partitions.clone() {
                let txt = format!(
                    "{}Partition {}  ·  {}",
                    if pt.current { "✓ " } else { "" },
                    pt.index,
                    fs::format_size(pt.size)
                );
                part_card = part_card.child(
                    div()
                        .id(SharedString::from(format!("part-{}", pt.index)))
                        .px(px(10.0))
                        .py(px(5.0))
                        .rounded(px(6.0))
                        .text_size(px(12.0))
                        .text_color(if pt.current { p.accent } else { p.ink_muted })
                        .cursor_pointer()
                        .hover(move |s| s.bg(p.surface_hover))
                        .on_click(cx.listener(move |this, _, _, cx| {
                            if !pt.current {
                                match fs::call("mount", "", "", pt.index) {
                                    Ok(_) => {
                                        this.source =
                                            fs::call("describe", "", "", 0).unwrap_or_default();
                                        this.status_msg = this.source.clone();
                                        this.partitions = fs::parts().unwrap_or_default();
                                        this.reset_tabs();
                                        this.selected.clear();
                                        this.clip.clear();
                                        this.shelf.clear();
                                        this.tags.clear();
                                        this.pins.clear();
                                        this.reload_active();
                                    }
                                    Err(err) => this.error_banner = Some(err),
                                }
                                this.show_partitions = false;
                                cx.notify();
                            }
                        }))
                        .child(txt),
                );
            }
        }
        if self.mounted {
            top = top.child(part_card);
        }

        // Tags
        let mut distinct_tags: Vec<String> = self.tags.values().cloned().collect();
        distinct_tags.sort();
        distinct_tags.dedup();
        if !distinct_tags.is_empty() {
            top = top.child(
                div()
                    .px(px(10.0))
                    .pt(px(10.0))
                    .pb(px(4.0))
                    .text_size(px(11.5))
                    .font_weight(gpui::FontWeight::SEMIBOLD)
                    .text_color(p.ink_subtle)
                    .child("Tags"),
            );
            for (i, t) in distinct_tags.into_iter().enumerate() {
                let col = theme::tag_color(&t);
                let t_query = t.clone();
                top = top.child(
                    div()
                        .id(SharedString::from(format!("tag-{i}")))
                        .px(px(10.0))
                        .py(px(5.0))
                        .rounded(px(7.0))
                        .flex()
                        .items_center()
                        .gap(px(8.0))
                        .text_size(px(12.5))
                        .text_color(p.ink)
                        .cursor_pointer()
                        .hover(move |s| s.bg(p.surface_hover))
                        .on_click(cx.listener(move |this, _, _, cx| {
                            this.selected.clear();
                            this.tab_mut().query = t_query.clone();
                            cx.notify();
                        }))
                        .child(div().w(px(7.0)).h(px(11.0)).rounded(px(2.0)).bg(col))
                        .child(t),
                );
            }
        }

        // Shelf
        top = top.child(
            div()
                .px(px(10.0))
                .pt(px(10.0))
                .pb(px(4.0))
                .text_size(px(11.5))
                .font_weight(gpui::FontWeight::SEMIBOLD)
                .text_color(p.ink_subtle)
                .child(format!("Shelf  ({})", self.shelf.len())),
        );
        if !self.shelf.is_empty() {
            top = top.child(
                div()
                    .id("shelf-paste")
                    .px(px(10.0))
                    .py(px(5.0))
                    .rounded(px(7.0))
                    .text_size(px(12.5))
                    .text_color(p.ink)
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.clip = this.shelf.clone();
                        this.clip_cut = false;
                        let dest = this.tab().path.clone();
                        this.paste_into(&dest);
                        cx.notify();
                    }))
                    .child("Copy shelf here"),
            );
            top = top.child(
                div()
                    .id("shelf-clear")
                    .px(px(10.0))
                    .py(px(5.0))
                    .rounded(px(7.0))
                    .text_size(px(12.5))
                    .text_color(p.ink_muted)
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.shelf.clear();
                        cx.notify();
                    }))
                    .child("Clear shelf"),
            );
        }

        // Bottom dock
        let bottom = div()
            .pt(px(6.0))
            .flex()
            .items_center()
            .justify_between()
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(2.0))
                    .child(self.icon_btn(
                        "dock-theme",
                        if self.dark {
                            "icons/sun.svg"
                        } else {
                            "icons/moon.svg"
                        },
                        p,
                        cx,
                        |this, _, cx| {
                            this.dark = !this.dark;
                            cx.notify();
                        },
                    )),
            )
            .child(
                self.icon_btn("dock-eject", "icons/eject.svg", p, cx, |this, _, cx| {
                    this.unmount();
                    cx.notify();
                }),
            );

        side = side.child(top).child(bottom);
        side.into_any_element()
    }

    fn render_tabs(&mut self, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let mut row = div()
            .id("tab-strip")
            .flex_1()
            .overflow_x_scroll()
            .flex()
            .items_center()
            .gap(px(4.0));
        let tab_count = self.tabs.len();
        for (i, t) in self.tabs.iter().enumerate() {
            let active = i == self.active_tab;
            let title = explorer::title(&t.path);
            let host = explorer::host(&t.path);
            let drop_path = t.path.clone();
            let mut pill = div()
                .id(SharedString::from(format!("tab-{i}")))
                .flex_shrink_0()
                .max_w(px(200.0))
                .overflow_hidden()
                .px(px(10.0))
                .py(px(5.0))
                .rounded(px(7.0))
                .border_1()
                .border_color(if active { p.card_border } else { p.shell_bg })
                .bg(if active { p.card_bg } else { p.shell_bg })
                .flex()
                .items_center()
                .gap(px(6.0))
                .cursor_pointer()
                .on_click(cx.listener(move |this, _, _, cx| {
                    this.activate(i);
                    cx.notify();
                }))
                .drag_over::<gpui::ExternalPaths>(move |style, _, _, _| style.bg(p.pill_selected))
                .on_drop(
                    cx.listener(move |this, paths: &gpui::ExternalPaths, _, cx| {
                        if this.dragging_out && this.active_tab != i {
                            this.copy_to_tab(i);
                        } else {
                            this.import_paths(paths.paths(), Some(&drop_path));
                        }
                        cx.notify();
                    }),
                )
                .child(
                    svg()
                        .path(if host {
                            "icons/drive.svg"
                        } else {
                            "icons/folder.svg"
                        })
                        .size(px(15.0))
                        .text_color(if host { p.ink_muted } else { p.accent }),
                )
                .child(
                    div()
                        .text_size(px(12.5))
                        .text_color(if active { p.ink } else { p.ink_muted })
                        .child(title),
                );
            if tab_count > 1 {
                pill = pill.child(
                    div()
                        .id(SharedString::from(format!("tab-close-{i}")))
                        .px(px(3.0))
                        .text_size(px(11.0))
                        .text_color(p.ink_subtle)
                        .hover(move |s| s.text_color(p.ink))
                        .on_click(cx.listener(move |this, _, _, cx| {
                            cx.stop_propagation();
                            this.close_tab(i);
                            cx.notify();
                        }))
                        .child("×"),
                );
            }
            row = row.child(pill);
        }
        row = row.child(
            self.icon_btn("tab-add", "icons/plus.svg", p, cx, |this, _, cx| {
                let cur = this.tab().path.clone();
                this.new_tab(&cur);
                cx.notify();
            }),
        );

        div()
            .mb(px(6.0))
            .flex()
            .items_center()
            .justify_between()
            .child(row)
            .child(
                div()
                    .id("switch-location")
                    .cursor_pointer()
                    .text_size(px(12.5))
                    .px(px(10.0))
                    .py(px(6.0))
                    .rounded(px(6.0))
                    .bg(p.surface_bg)
                    .hover(move |s| s.bg(p.surface_hover))
                    .child(if !self.mounted {
                        "Open disk…"
                    } else if explorer::host(&self.tab().path) {
                        "Mounted disk"
                    } else {
                        "Windows"
                    })
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.switch_side(!explorer::host(&this.tab().path));
                        cx.notify();
                    })),
            )
            .child(
                self.icon_btn("tab-insp", "icons/inspector.svg", p, cx, |this, _, cx| {
                    this.inspector_open = !this.inspector_open;

                    cx.notify();
                }),
            )
            .into_any_element()
    }

    fn render_breadcrumbs(&mut self, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let path = self.tab().path.clone();
        let segs = explorer::crumbs(&path);
        // Collapse middle segments into "..." when path is deep
        let max_visible = 5usize;
        let mut bar = div().flex().items_center().gap(px(2.0)).overflow_x_hidden();

        let render_seg =
            |bar: gpui::Div, idx: usize, label: String, dest: String, cx: &mut Context<Self>| {
                bar.child(
                    div()
                        .id(SharedString::from(format!("crumb-{idx}")))
                        .px(px(6.0))
                        .py(px(3.0))
                        .rounded(px(5.0))
                        .text_size(px(12.5))
                        .text_color(p.ink)
                        .cursor_pointer()
                        .hover(move |s| s.bg(p.surface_hover))
                        .on_click(cx.listener(move |this, _, _, cx| {
                            this.go(&dest);
                            cx.notify();
                        }))
                        .child(label),
                )
            };

        if segs.len() <= max_visible {
            for (i, (lbl, dest)) in segs.into_iter().enumerate() {
                if i > 0 {
                    bar = bar.child(
                        div()
                            .text_size(px(11.0))
                            .text_color(p.ink_subtle)
                            .child("›"),
                    );
                }
                bar = render_seg(bar, i, lbl, dest, cx);
            }
        } else {
            let (root_lbl, root_dest) = segs[0].clone();
            bar = render_seg(bar, 0, root_lbl, root_dest, cx);
            bar = bar.child(
                div()
                    .text_size(px(11.0))
                    .text_color(p.ink_subtle)
                    .child("›"),
            );
            bar = bar.child(
                div()
                    .id("crumb-ell")
                    .px(px(6.0))
                    .py(px(3.0))
                    .rounded(px(5.0))
                    .text_size(px(12.5))
                    .text_color(p.ink_muted)
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.show_collapsed_crumbs = !this.show_collapsed_crumbs;
                        cx.notify();
                    }))
                    .child("..."),
            );
            let start = segs.len() - 3;
            for (offset, (lbl, dest)) in segs[start..].iter().cloned().enumerate() {
                bar = bar.child(
                    div()
                        .text_size(px(11.0))
                        .text_color(p.ink_subtle)
                        .child("›"),
                );
                bar = render_seg(bar, start + offset, lbl, dest, cx);
            }
        }

        div()
            .flex_1()
            .h(px(32.0))
            .px(px(8.0))
            .rounded(px(7.0))
            .bg(p.surface_bg)
            .border_1()
            .border_color(p.divider)
            .flex()
            .items_center()
            .justify_between()
            .child(bar)
            .child(self.icon_btn(
                "crumb-drop",
                "icons/chevron_down.svg",
                p,
                cx,
                |this, _, cx| {
                    let cur = this.tab().path.clone();
                    this.open_input(InputKind::EditPath, "Go to folder", &cur);
                    cx.notify();
                },
            ))
            .into_any_element()
    }

    fn file_area(id: &'static str, cx: &mut Context<Self>) -> gpui::Stateful<gpui::Div> {
        div()
            .id(id)
            .overflow_y_scroll()
            .flex_1()
            .on_drop(cx.listener(|this, paths: &gpui::ExternalPaths, _, cx| {
                this.import_paths(paths.paths(), None);
                cx.notify();
            }))
            .on_click(cx.listener(|this, _, _, cx| {
                this.context_menu = None;
                this.selected.clear();
                cx.notify();
            }))
            .on_mouse_down(
                MouseButton::Right,
                cx.listener(|this, ev: &MouseDownEvent, _, cx| {
                    this.selected.clear();
                    this.context_menu = Some(ContextMenu {
                        x: ev.position.x.into(),
                        y: ev.position.y.into(),
                        has_selection: false,
                    });
                    cx.notify();
                }),
            )
    }

    fn file_item(id: String, entry: &Entry, cx: &mut Context<Self>) -> gpui::Stateful<gpui::Div> {
        let full = entry.full.clone();
        let target = full.clone();
        let mut item = div().id(SharedString::from(id)).flex_shrink_0();
        if entry.is_dir {
            let dest = entry.full.clone();
            item = item
                .drag_over::<gpui::ExternalPaths>(|style, _, _, _| style.bg(gpui::rgb(0x357D64)))
                .on_drop(
                    cx.listener(move |this, paths: &gpui::ExternalPaths, _, cx| {
                        cx.stop_propagation();
                        if this.dragging_out {
                            let sources = this.selected.iter().cloned().collect::<Vec<_>>();
                            this.transfer_paths(&sources, &dest, false);
                        } else {
                            this.import_paths(paths.paths(), Some(&dest));
                        }
                        cx.notify();
                    }),
                );
        }
        #[cfg(windows)]
        {
            let view = cx.weak_entity();
            item = item.on_drag(entry.clone(), move |entry, _, window, cx| {
                Self::start_drag(entry, window, cx, view.clone())
            });
        }
        item.on_click(cx.listener(move |this, ev: &gpui::ClickEvent, _, cx| {
            cx.stop_propagation();
            this.context_menu = None;
            if ev.modifiers().control && ev.click_count() == 1 {
                if !this.selected.remove(&full) {
                    this.selected.insert(full.clone());
                }
            } else {
                this.selected.clear();
                this.selected.insert(full.clone());
            }
            if ev.click_count() >= 2 {
                this.open_selected();
            }
            cx.notify();
        }))
        .on_mouse_down(
            MouseButton::Right,
            cx.listener(move |this, ev: &MouseDownEvent, _, cx| {
                cx.stop_propagation();
                if !this.selected.contains(&target) {
                    this.selected.clear();
                    this.selected.insert(target.clone());
                }
                this.context_menu = Some(ContextMenu {
                    x: ev.position.x.into(),
                    y: ev.position.y.into(),
                    has_selection: true,
                });
                cx.notify();
            }),
        )
    }

    fn render_file_list(&mut self, rows: Vec<Entry>, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let view = self.tab().view;
        let host = explorer::host(&self.tab().path);
        let sort = self.tab().sort;
        let desc = self.tab().desc;

        let mut container = div().flex_1().flex().flex_col().overflow_y_hidden();

        match view {
            ViewMode::Details => {
                // Header
                let arrow = |k: SortKey| {
                    if sort == k {
                        if desc { " ↓" } else { " ↑" }
                    } else {
                        ""
                    }
                };
                let hdr = div()
                    .px(px(14.0))
                    .py(px(8.0))
                    .flex()
                    .items_center()
                    .text_size(px(12.0))
                    .text_color(p.ink_muted)
                    .child(
                        div()
                            .id("col-name")
                            .w(px(290.0))
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                let t = this.tab_mut();
                                t.desc = t.sort == SortKey::Name && !t.desc;
                                t.sort = SortKey::Name;
                                cx.notify();
                            }))
                            .child(format!("Name{}", arrow(SortKey::Name))),
                    )
                    .child(
                        div()
                            .id("col-size")
                            .w(px(90.0))
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                let t = this.tab_mut();
                                t.desc = t.sort == SortKey::Size && !t.desc;
                                t.sort = SortKey::Size;
                                cx.notify();
                            }))
                            .child(format!("Size{}", arrow(SortKey::Size))),
                    )
                    .child(
                        div()
                            .id("col-type")
                            .w(px(96.0))
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                let t = this.tab_mut();
                                t.desc = t.sort == SortKey::Type && !t.desc;
                                t.sort = SortKey::Type;
                                cx.notify();
                            }))
                            .child(format!("Type{}", arrow(SortKey::Type))),
                    )
                    .when(!host, |d| {
                        d.child(
                            div()
                                .id("col-mode")
                                .w(px(74.0))
                                .cursor_pointer()
                                .on_click(cx.listener(|this, _, _, cx| {
                                    let t = this.tab_mut();
                                    t.desc = t.sort == SortKey::Mode && !t.desc;
                                    t.sort = SortKey::Mode;
                                    cx.notify();
                                }))
                                .child(format!("Mode{}", arrow(SortKey::Mode))),
                        )
                        .child(div().w(px(96.0)).child("UID : GID"))
                    });
                container = container.child(hdr);

                // Keep the cells in view when Explorer is open.
                let mut list = Self::file_area("files-scroll", cx)
                    .px(px(6.0))
                    .flex()
                    .flex_col()
                    .gap(px(1.0));
                for (i, e) in rows.into_iter().enumerate() {
                    let is_sel = self.selected.contains(&e.full);

                    let tag = self.tags.get(&e.full).cloned();

                    let mut name_cell = div()
                        .w(px(290.0))
                        .flex()
                        .items_center()
                        .gap(px(10.0))
                        .overflow_x_hidden()
                        .child(if e.is_dir {
                            Self::folder_icon(p, 16.0)
                        } else {
                            Self::file_icon(&e.name, &e.file_type(), 16.0)
                        })
                        .child(
                            div()
                                .text_size(px(13.0))
                                .text_color(p.ink)
                                .overflow_x_hidden()
                                .child(e.name.clone()),
                        );
                    if let Some(t) = tag {
                        name_cell = name_cell.child(
                            div()
                                .w(px(7.0))
                                .h(px(11.0))
                                .rounded(px(2.0))
                                .bg(theme::tag_color(&t)),
                        );
                    }

                    let row = Self::file_item(format!("row-{i}"), &e, cx)
                        .w_full()
                        .max_w(px(662.0))
                        .px(px(8.0))
                        .py(px(6.0))
                        .rounded(px(7.0))
                        .bg(if is_sel { p.pill_selected } else { p.card_bg })
                        .hover(move |s| if !is_sel { s.bg(p.surface_hover) } else { s })
                        .flex()
                        .items_center()
                        .text_size(px(12.5))
                        .text_color(p.ink_muted)
                        .cursor_pointer()
                        .child(name_cell)
                        .child(div().w(px(90.0)).child(e.size_str()))
                        .child(div().w(px(96.0)).child(e.file_type()))
                        .when(!host, |d| {
                            d.child(div().w(px(74.0)).child(e.mode_octal()))
                                .child(div().w(px(96.0)).child(e.owner_str()))
                        });
                    list = list.child(row);
                }
                container = container.child(list);
            }
            ViewMode::List => {
                let mut list = Self::file_area("files-scroll", cx)
                    .p(px(8.0))
                    .flex()
                    .flex_col()
                    .gap(px(2.0));
                for (i, e) in rows.into_iter().enumerate() {
                    let is_sel = self.selected.contains(&e.full);

                    list = list.child(
                        Self::file_item(format!("lrow-{i}"), &e, cx)
                            .w(px(320.0))
                            .px(px(10.0))
                            .py(px(6.0))
                            .rounded(px(7.0))
                            .bg(if is_sel { p.pill_selected } else { p.card_bg })
                            .hover(move |s| if !is_sel { s.bg(p.surface_hover) } else { s })
                            .flex()
                            .items_center()
                            .gap(px(10.0))
                            .cursor_pointer()
                            .child(if e.is_dir {
                                Self::folder_icon(p, 16.0)
                            } else {
                                Self::file_icon(&e.name, &e.file_type(), 16.0)
                            })
                            .child(div().text_size(px(13.0)).text_color(p.ink).child(e.name)),
                    );
                }
                container = container.child(list);
            }
            ViewMode::Icons => {
                let mut grid = Self::file_area("grid-scroll", cx)
                    .p(px(12.0))
                    .flex()
                    .flex_wrap()
                    .gap(px(10.0));
                for (i, e) in rows.into_iter().enumerate() {
                    let is_sel = self.selected.contains(&e.full);

                    grid = grid.child(
                        Self::file_item(format!("irow-{i}"), &e, cx)
                            .w(px(104.0))
                            .h(px(86.0))
                            .p(px(8.0))
                            .rounded(px(8.0))
                            .bg(if is_sel { p.pill_selected } else { p.card_bg })
                            .hover(move |s| if !is_sel { s.bg(p.surface_hover) } else { s })
                            .flex()
                            .flex_col()
                            .items_center()
                            .justify_center()
                            .gap(px(8.0))
                            .cursor_pointer()
                            .child(if e.is_dir {
                                Self::folder_icon(p, 38.0)
                            } else {
                                Self::file_icon(&e.name, &e.file_type(), 38.0)
                            })
                            .child(
                                div()
                                    .w_full()
                                    .text_size(px(12.0))
                                    .text_color(p.ink)
                                    .overflow_x_hidden()
                                    .child(e.name),
                            ),
                    );
                }
                container = container.child(grid);
            }
        }

        container.into_any_element()
    }

    fn render_inspector(&mut self, cx: &mut Context<Self>) -> AnyElement {
        let p = self.pal();
        let sel = self.selected_entries();
        let mut panel = div()
            .w(px(268.0))
            .p(px(16.0))
            .border_l_1()
            .border_color(p.divider)
            .flex()
            .flex_col()
            .gap(px(10.0));

        if sel.len() != 1 {
            let folder = explorer::title(&self.tab().path);
            let count = self.filtered_rows().len();
            panel = panel
                .child(
                    div()
                        .h(px(140.0))
                        .rounded(px(10.0))
                        .bg(p.preview_bg)
                        .flex()
                        .items_center()
                        .justify_center()
                        .child(Self::folder_icon(p, 52.0)),
                )
                .child(
                    div()
                        .text_size(px(15.0))
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(p.ink)
                        .child(folder),
                )
                .child(
                    div()
                        .text_size(px(12.5))
                        .text_color(p.ink_muted)
                        .child(format!("{count} items  ·  {} selected", sel.len())),
                );
            return panel.into_any_element();
        }

        let e = sel[0].clone();
        let meta_row = |k: &'static str, v: String| {
            div()
                .flex()
                .items_center()
                .text_size(px(12.5))
                .child(div().w(px(82.0)).text_color(p.ink_muted).child(k))
                .child(div().flex_1().text_color(p.ink).child(v))
        };

        panel = panel
            .child(
                div()
                    .h(px(150.0))
                    .rounded(px(10.0))
                    .bg(p.preview_bg)
                    .flex()
                    .items_center()
                    .justify_center()
                    .child(if e.is_dir {
                        Self::folder_icon(p, 60.0)
                    } else {
                        Self::file_icon(&e.name, &e.file_type(), 60.0)
                    }),
            )
            .child(
                div()
                    .text_size(px(14.5))
                    .font_weight(gpui::FontWeight::SEMIBOLD)
                    .text_color(p.ink)
                    .child(e.name.clone()),
            )
            .child(
                div()
                    .text_size(px(12.0))
                    .font_weight(gpui::FontWeight::SEMIBOLD)
                    .text_color(p.ink_muted)
                    .child("Info"),
            )
            .child(meta_row("Type", e.file_type()))
            .child(meta_row(
                "Size",
                if e.is_dir {
                    "—".to_string()
                } else {
                    e.size_str()
                },
            ))
            .when(!explorer::host(&e.full), |d| {
                d.child(meta_row("Mode", e.mode_octal()))
                    .child(meta_row("Owner", e.owner_str()))
            })
            .child(meta_row("Location", explorer::parent(&e.full)))
            .child(
                div()
                    .id("insp-open")
                    .mt(px(8.0))
                    .px(px(12.0))
                    .py(px(8.0))
                    .rounded(px(7.0))
                    .bg(p.accent)
                    .text_color(p.accent_text)
                    .text_size(px(13.0))
                    .cursor_pointer()
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.open_selected();
                        cx.notify();
                    }))
                    .child(if e.is_dir {
                        "Open folder"
                    } else {
                        "Quick View  ·  Space"
                    }),
            )
            .when(!explorer::host(&e.full), |d| {
                d.child(
                    div()
                        .id("insp-perm")
                        .px(px(12.0))
                        .py(px(7.0))
                        .rounded(px(7.0))
                        .text_color(p.ink)
                        .text_size(px(13.0))
                        .cursor_pointer()
                        .hover(move |s| s.bg(p.surface_hover))
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.open_perm_modal();
                            cx.notify();
                        }))
                        .child("Permissions…"),
                )
            })
            .child(
                div()
                    .id("insp-shelf")
                    .px(px(12.0))
                    .py(px(7.0))
                    .rounded(px(7.0))
                    .text_color(p.ink)
                    .text_size(px(13.0))
                    .cursor_pointer()
                    .hover(move |s| s.bg(p.surface_hover))
                    .on_click(cx.listener(|this, _, _, cx| {
                        for item in this.selected_entries() {
                            if !this.shelf.contains(&item.full) {
                                this.shelf.push(item.full);
                            }
                        }
                        cx.notify();
                    }))
                    .child("Add to shelf"),
            );

        panel.into_any_element()
    }

    fn render_context_menu(
        &mut self,
        window: &Window,
        cx: &mut Context<Self>,
    ) -> Option<AnyElement> {
        let cm = self.context_menu.as_ref()?;
        let p = self.pal();
        let x = cm.x;
        let y = cm.y;
        let has_sel = cm.has_selection;
        let host = explorer::host(&self.tab().path);
        let selected = self.selected_entries();
        let preview_file = matches!(selected.as_slice(), [e] if !e.is_dir);
        let folder = matches!(selected.as_slice(), [e] if e.is_dir);

        let menu_item = |id: &'static str,
                         label: &'static str,
                         sc: &'static str,
                         cx: &mut Context<Self>,
                         cb: Box<dyn Fn(&mut Self, &mut Context<Self>)>| {
            div()
                .id(id)
                .px(px(10.0))
                .py(px(6.0))
                .rounded(px(6.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(px(13.0))
                .text_color(p.ink)
                .cursor_pointer()
                .hover(move |s| s.bg(p.surface_hover))
                .on_click(cx.listener(move |this, _, _, cx| {
                    this.context_menu = None;
                    cb(this, cx);
                    cx.notify();
                }))
                .child(label)
                .child(div().text_size(px(11.5)).text_color(p.ink_subtle).child(sc))
        };

        let mut card = div()
            .absolute()
            .occlude()
            .on_mouse_down_out(cx.listener(|this, _, _, cx| {
                this.context_menu = None;
                cx.notify();
            }))
            .left(px(x.min(
                (f32::from(window.viewport_size().width) - 254.0).max(0.0),
            )))
            .top(px(y.min(
                (f32::from(window.viewport_size().height) - if has_sel { 260.0 } else { 216.0 })
                    .max(0.0),
            )))
            .w(px(246.0))
            .p(px(6.0))
            .rounded(px(10.0))
            .bg(p.menu_bg)
            .border_1()
            .border_color(p.card_border)
            .flex()
            .flex_col()
            .gap(px(2.0));

        if has_sel {
            card = card
                .child(
                    div()
                        .flex()
                        .items_center()
                        .justify_between()
                        .pb(px(4.0))
                        .mb(px(2.0))
                        .border_b_1()
                        .border_color(p.divider)
                        .child(
                            self.icon_btn("cm-cut", "icons/cut.svg", p, cx, |this, _, cx| {
                                this.collect_clip(true);
                                this.context_menu = None;
                                cx.notify();
                            }),
                        )
                        .child(
                            self.icon_btn("cm-copy", "icons/copy.svg", p, cx, |this, _, cx| {
                                this.collect_clip(false);
                                this.context_menu = None;
                                cx.notify();
                            }),
                        )
                        .child(
                            self.icon_btn("cm-ren", "icons/edit.svg", p, cx, |this, _, cx| {
                                if let Some(first) = this.selected_entries().first().cloned() {
                                    this.open_input(InputKind::Rename, "Rename", &first.name);
                                }
                                cx.notify();
                            }),
                        )
                        .child(
                            self.icon_btn("cm-del", "icons/trash.svg", p, cx, |this, _, cx| {
                                this.delete_selected();
                                this.context_menu = None;
                                cx.notify();
                            }),
                        ),
                )
                .child(menu_item(
                    "cm-open",
                    if preview_file { "Quick View" } else { "Open" },
                    if preview_file { "Space" } else { "Enter" },
                    cx,
                    Box::new(|this, _| this.open_selected()),
                ))
                .when(folder, |c| {
                    c.child(menu_item(
                        "cm-new-tab",
                        "Open in new tab",
                        "Ctrl+Enter",
                        cx,
                        Box::new(|this, _| this.open_folder_tab()),
                    ))
                })
                .child(menu_item(
                    "cm-export",
                    if host {
                        "Copy to folder…"
                    } else {
                        "Export to Windows…"
                    },
                    "Ctrl+E",
                    cx,
                    Box::new(|this, _| this.pick_export()),
                ))
                .child(menu_item(
                    "cm-tag",
                    "Set tag…",
                    "",
                    cx,
                    Box::new(|this, _| {
                        this.open_input(InputKind::SetTag, "Tag (blank removes)", "");
                    }),
                ))
                .when(!host, |c| {
                    c.child(menu_item(
                        "cm-perm",
                        "Permissions & Owner…",
                        "",
                        cx,
                        Box::new(|this, _| this.open_perm_modal()),
                    ))
                });
        } else {
            card = card
                .when(!host, |c| {
                    c.child(menu_item(
                        "cm-import",
                        "Import files…",
                        "Ctrl+I",
                        cx,
                        Box::new(|this, _| this.pick_import(false)),
                    ))
                    .child(menu_item(
                        "cm-import-folder",
                        "Import folder…",
                        "",
                        cx,
                        Box::new(|this, _| this.pick_import(true)),
                    ))
                })
                .child(menu_item(
                    "cm-mkdir",
                    "New folder",
                    "Ctrl+N",
                    cx,
                    Box::new(|this, _| this.open_input(InputKind::NewFolder, "New folder", "")),
                ))
                .child(menu_item(
                    "cm-touch",
                    "New file",
                    "",
                    cx,
                    Box::new(|this, _| this.open_input(InputKind::NewFile, "New file", "")),
                ))
                .child(menu_item(
                    "cm-paste",
                    "Paste here",
                    "Ctrl+V",
                    cx,
                    Box::new(|this, cx| this.paste_current(cx)),
                ));
        }

        Some(card.into_any_element())
    }

    fn render_perm_modal(&mut self, cx: &mut Context<Self>) -> Option<AnyElement> {
        let pm = self.perm_modal.as_ref()?;
        let p = self.pal();
        let mode = pm.mode;
        let uid = pm.uid.clone();
        let gid = pm.gid.clone();
        let rec = pm.recursive;
        let has_dir = pm.has_dir;
        let title = if pm.targets.len() == 1 {
            format!("Permissions & Owner  ·  {}", pm.targets[0].name)
        } else {
            format!("Permissions & Owner  ·  {} items", pm.targets.len())
        };

        let bit_btn = |bit: u32, label: &'static str, cx: &mut Context<Self>| {
            let on = (mode & (1 << bit)) != 0;
            div()
                .id(SharedString::from(format!("pm-bit-{bit}")))
                .px(px(10.0))
                .py(px(5.0))
                .rounded(px(6.0))
                .border_1()
                .border_color(if on { p.accent } else { p.card_border })
                .bg(if on { p.accent } else { p.search_bg })
                .text_color(if on { p.accent_text } else { p.ink })
                .text_size(px(12.0))
                .cursor_pointer()
                .on_click(cx.listener(move |this, _, _, cx| {
                    if let Some(m) = this.perm_modal.as_mut() {
                        m.mode ^= 1 << bit;
                    }
                    cx.notify();
                }))
                .child(label)
        };

        let modal = div()
            .w(px(420.0))
            .p(px(22.0))
            .rounded(px(12.0))
            .bg(p.menu_bg)
            .border_1()
            .border_color(p.card_border)
            .flex()
            .flex_col()
            .gap(px(12.0))
            .child(
                div()
                    .text_size(px(15.0))
                    .font_weight(gpui::FontWeight::SEMIBOLD)
                    .text_color(p.ink)
                    .child(title),
            )
            // Owner / Group / Other rows
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .child(
                        div()
                            .w(px(64.0))
                            .text_size(px(12.5))
                            .text_color(p.ink_muted)
                            .child("Owner"),
                    )
                    .child(bit_btn(8, "R", cx))
                    .child(bit_btn(7, "W", cx))
                    .child(bit_btn(6, "X", cx)),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .child(
                        div()
                            .w(px(64.0))
                            .text_size(px(12.5))
                            .text_color(p.ink_muted)
                            .child("Group"),
                    )
                    .child(bit_btn(5, "R", cx))
                    .child(bit_btn(4, "W", cx))
                    .child(bit_btn(3, "X", cx)),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .child(
                        div()
                            .w(px(64.0))
                            .text_size(px(12.5))
                            .text_color(p.ink_muted)
                            .child("Other"),
                    )
                    .child(bit_btn(2, "R", cx))
                    .child(bit_btn(1, "W", cx))
                    .child(bit_btn(0, "X", cx)),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .child(
                        div()
                            .w(px(64.0))
                            .text_size(px(12.5))
                            .text_color(p.ink_muted)
                            .child("Special"),
                    )
                    .child(bit_btn(11, "SUID", cx))
                    .child(bit_btn(10, "SGID", cx))
                    .child(bit_btn(9, "Sticky", cx)),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .p(px(8.0))
                    .rounded(px(7.0))
                    .bg(p.search_bg)
                    .text_size(px(13.0))
                    .text_color(p.ink)
                    .child(format!("Mode: {:04o}", mode))
                    .child(div().text_color(p.ink_muted).child(fs::symbolic_mode(mode))),
            )
            // Owner presets
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .text_size(px(12.5))
                    .text_color(p.ink_muted)
                    .child(format!("UID: {uid}   GID: {gid}")),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(6.0))
                    .child(
                        div()
                            .id("own-root")
                            .px(px(10.0))
                            .py(px(5.0))
                            .rounded(px(6.0))
                            .bg(p.surface_bg)
                            .text_size(px(12.0))
                            .text_color(p.ink)
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(m) = this.perm_modal.as_mut() {
                                    m.uid = "0".into();
                                    m.gid = "0".into();
                                }
                                cx.notify();
                            }))
                            .child("root (0:0)"),
                    )
                    .child(
                        div()
                            .id("own-sys")
                            .px(px(10.0))
                            .py(px(5.0))
                            .rounded(px(6.0))
                            .bg(p.surface_bg)
                            .text_size(px(12.0))
                            .text_color(p.ink)
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(m) = this.perm_modal.as_mut() {
                                    m.uid = "1000".into();
                                    m.gid = "1000".into();
                                }
                                cx.notify();
                            }))
                            .child("system (1000:1000)"),
                    )
                    .child(
                        div()
                            .id("own-shell")
                            .px(px(10.0))
                            .py(px(5.0))
                            .rounded(px(6.0))
                            .bg(p.surface_bg)
                            .text_size(px(12.0))
                            .text_color(p.ink)
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(m) = this.perm_modal.as_mut() {
                                    m.uid = "2000".into();
                                    m.gid = "2000".into();
                                }
                                cx.notify();
                            }))
                            .child("shell (2000:2000)"),
                    ),
            );

        let mut modal = modal;
        if has_dir {
            modal = modal.child(
                div()
                    .id("pm-rec")
                    .px(px(8.0))
                    .py(px(6.0))
                    .rounded(px(6.0))
                    .bg(if rec { p.surface_hover } else { p.menu_bg })
                    .text_size(px(12.5))
                    .text_color(p.ink)
                    .cursor_pointer()
                    .on_click(cx.listener(|this, _, _, cx| {
                        if let Some(m) = this.perm_modal.as_mut() {
                            m.recursive = !m.recursive;
                        }
                        cx.notify();
                    }))
                    .child(format!(
                        "{} Apply recursively to subdirectories and files",
                        if rec { "☑" } else { "☐" }
                    )),
            );
        }

        modal = modal.child(
            div()
                .flex()
                .justify_end()
                .gap(px(8.0))
                .child(
                    div()
                        .id("pm-cancel")
                        .px(px(14.0))
                        .py(px(7.0))
                        .rounded(px(7.0))
                        .text_size(px(13.0))
                        .text_color(p.ink)
                        .cursor_pointer()
                        .hover(move |s| s.bg(p.surface_hover))
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.perm_modal = None;
                            cx.notify();
                        }))
                        .child("Cancel"),
                )
                .child(
                    div()
                        .id("pm-apply")
                        .px(px(14.0))
                        .py(px(7.0))
                        .rounded(px(7.0))
                        .bg(p.accent)
                        .text_size(px(13.0))
                        .text_color(p.accent_text)
                        .cursor_pointer()
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.apply_perm_modal();
                            cx.notify();
                        }))
                        .child("Apply"),
                ),
        );

        Some(
            div()
                .absolute()
                .inset_0()
                .occlude()
                .bg(gpui::rgba(0x00000088))
                .flex()
                .items_center()
                .justify_center()
                .child(modal)
                .into_any_element(),
        )
    }

    fn render_input_modal(&mut self, cx: &mut Context<Self>) -> Option<AnyElement> {
        let im = self.input_modal.as_ref()?;
        let p = self.pal();
        let title = im.title.clone();
        let val = im.value.clone();
        Some(
            div()
                .absolute()
                .inset_0()
                .occlude()
                .bg(gpui::rgba(0x00000088))
                .flex()
                .items_center()
                .justify_center()
                .child(
                    div()
                        .w(px(380.0))
                        .p(px(20.0))
                        .rounded(px(12.0))
                        .bg(p.menu_bg)
                        .border_1()
                        .border_color(p.card_border)
                        .flex()
                        .flex_col()
                        .gap(px(12.0))
                        .child(
                            div()
                                .text_size(px(14.5))
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(p.ink)
                                .child(title),
                        )
                        .child(
                            div()
                                .px(px(10.0))
                                .py(px(8.0))
                                .rounded(px(6.0))
                                .bg(p.search_bg)
                                .border_1()
                                .border_color(p.accent)
                                .text_size(px(13.0))
                                .text_color(p.ink)
                                .child(format!("{val}|")),
                        )
                        .child(
                            div()
                                .flex()
                                .justify_end()
                                .gap(px(8.0))
                                .child(
                                    div()
                                        .id("im-cancel")
                                        .px(px(12.0))
                                        .py(px(6.0))
                                        .rounded(px(7.0))
                                        .text_size(px(13.0))
                                        .text_color(p.ink)
                                        .cursor_pointer()
                                        .on_click(cx.listener(|this, _, _, cx| {
                                            this.input_modal = None;
                                            cx.notify();
                                        }))
                                        .child("Cancel"),
                                )
                                .child(
                                    div()
                                        .id("im-ok")
                                        .px(px(12.0))
                                        .py(px(6.0))
                                        .rounded(px(7.0))
                                        .bg(p.accent)
                                        .text_size(px(13.0))
                                        .text_color(p.accent_text)
                                        .cursor_pointer()
                                        .on_click(cx.listener(|this, _, _, cx| {
                                            this.submit_input();
                                            cx.notify();
                                        }))
                                        .child("Confirm"),
                                ),
                        ),
                )
                .into_any_element(),
        )
    }
}

impl Render for ExplorerView {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let p = self.pal();
        let mut root = div()
            .id("root")
            .track_focus(&self.focus_handle)
            .on_key_down(cx.listener(Self::handle_key))
            .size_full()
            .relative()
            .bg(p.shell_bg)
            .text_color(p.ink)
            .flex()
            .flex_col()
            .child(self.render_titlebar(window, cx));

        if !self.browsing() {
            root = root.child(self.render_home(cx));
        } else {
            let mut body = div().flex_1().flex().overflow_hidden();
            if self.sidebar_open {
                body = body.child(self.render_sidebar(cx));
            }

            let tabs = self.render_tabs(cx);
            let crumbs = self.render_breadcrumbs(cx);
            let rows = self.filtered_rows();
            let count = rows.len();
            let list = self.render_file_list(rows, cx);
            let insp = if self.inspector_open {
                Some(self.render_inspector(cx))
            } else {
                None
            };

            let sel = self.selected_entries();
            let sel_info = if sel.len() == 1 && !sel[0].is_dir {
                format!("1 selected  ·  {}", sel[0].size_str())
            } else {
                format!("{} selected", sel.len())
            };
            let status_left = format!(
                "{count} items  ·  {sel_info}  ·  {} {}",
                self.tab().sort.label(),
                if self.tab().desc { "↓" } else { "↑" }
            );

            let transfer_button = |id: &'static str,
                                   label: &'static str,
                                   cx: &mut Context<Self>,
                                   action: fn(&mut Self)| {
                div()
                    .id(id)
                    .px(px(8.0))
                    .py(px(5.0))
                    .rounded(px(6.0))
                    .flex_shrink_0()
                    .cursor_pointer()
                    .text_size(px(12.0))
                    .text_color(p.ink)
                    .bg(p.surface_bg)
                    .hover(move |s| s.bg(p.surface_hover))
                    .child(label)
                    .on_click(cx.listener(move |this, _, _, cx| {
                        action(this);
                        cx.notify();
                    }))
            };
            let top_bar = div()
                .px(px(10.0))
                .py(px(6.0))
                .border_b_1()
                .border_color(p.divider)
                .flex()
                .items_center()
                .gap(px(8.0))
                .child(
                    self.icon_btn("tb-up", "icons/up.svg", p, cx, |this, _, cx| {
                        let parent = explorer::parent(&this.tab().path);
                        this.go(&parent);
                        cx.notify();
                    }),
                )
                .child(crumbs)
                .when_some(
                    self.tabs
                        .iter()
                        .enumerate()
                        .find(|(_, t)| {
                            explorer::host(&t.path) != explorer::host(&self.tab().path)
                                && t.path != explorer::PC
                        })
                        .map(|(i, t)| (i, explorer::title(&t.path))),
                    |bar, (i, title)| {
                        bar.child(
                            div()
                                .id("copy-across")
                                .cursor_pointer()
                                .text_size(px(12.0))
                                .max_w(px(165.0))
                                .overflow_hidden()
                                .whitespace_nowrap()
                                .rounded(px(6.0))
                                .px(px(9.0))
                                .py(px(6.0))
                                .bg(p.accent)
                                .text_color(p.accent_text)
                                .child(format!("Copy to {title}"))
                                .on_click(cx.listener(move |this, _, _, cx| {
                                    this.copy_to_tab(i);
                                    cx.notify();
                                })),
                        )
                    },
                )
                .when(!explorer::host(&self.tab().path), |bar| {
                    bar.child(transfer_button("import-files", "Import files", cx, |v| {
                        v.pick_import(false)
                    }))
                    .child(transfer_button("import-folder", "Import folder", cx, |v| {
                        v.pick_import(true)
                    }))
                    .child(transfer_button(
                        "export",
                        "Export",
                        cx,
                        Self::pick_export,
                    ))
                })
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap(px(2.0))
                        .child(
                            self.icon_btn("act-new", "icons/plus.svg", p, cx, |this, _, cx| {
                                this.open_input(InputKind::NewFolder, "New folder", "");
                                cx.notify();
                            }),
                        )
                        .child(
                            self.icon_btn("act-cut", "icons/cut.svg", p, cx, |this, _, cx| {
                                this.collect_clip(true);
                                cx.notify();
                            }),
                        )
                        .child(
                            self.icon_btn("act-copy", "icons/copy.svg", p, cx, |this, _, cx| {
                                this.collect_clip(false);
                                cx.notify();
                            }),
                        )
                        .child(self.icon_btn(
                            "act-paste",
                            "icons/paste.svg",
                            p,
                            cx,
                            |this, _, cx| {
                                this.paste_current(cx);
                                cx.notify();
                            },
                        ))
                        .child(div().w(px(1.0)).h(px(16.0)).mx(px(4.0)).bg(p.divider))
                        .child(self.icon_btn(
                            "act-view",
                            "icons/view.svg",
                            p,
                            cx,
                            |this, _, cx| {
                                let t = this.tab_mut();
                                t.view = match t.view {
                                    ViewMode::Details => ViewMode::List,
                                    ViewMode::List => ViewMode::Icons,
                                    ViewMode::Icons => ViewMode::Details,
                                };
                                cx.notify();
                            },
                        )),
                );

            let mut main_content = div().flex_1().flex().overflow_hidden().child(list);
            if let Some(i) = insp {
                main_content = main_content.child(i);
            }

            let status_bar = div()
                .px(px(14.0))
                .py(px(6.0))
                .border_t_1()
                .border_color(p.divider)
                .flex()
                .items_center()
                .justify_between()
                .text_size(px(11.5))
                .when(
                    !explorer::host(&self.tab().path) && self.source.starts_with("Read-only | "),
                    |bar| {
                        bar.child(
                            div()
                                .flex_shrink_0()
                                .text_color(p.accent)
                                .mr(px(12.0))
                                .child("Read-only"),
                        )
                    },
                )
                .child(
                    div()
                        .flex_shrink_0()
                        .text_color(p.ink_muted)
                        .child(status_left),
                )
                .child(
                    div()
                        .ml(px(12.0))
                        .overflow_hidden()
                        .whitespace_nowrap()
                        .text_color(p.ink_subtle)
                        .child(
                            self.status_msg
                                .trim_start_matches("Read-only | ")
                                .to_string(),
                        ),
                );

            let card = div()
                .flex_1()
                .rounded(px(10.0))
                .bg(p.card_bg)
                .border_1()
                .border_color(p.card_border)
                .flex()
                .flex_col()
                .overflow_hidden()
                .child(top_bar)
                .child(main_content)
                .child(status_bar);

            let right_area = div()
                .flex_1()
                .mr(px(8.0))
                .mb(px(8.0))
                .flex()
                .flex_col()
                .overflow_hidden()
                .child(tabs)
                .child(card);

            body = body.child(right_area);
            root = root.child(body);
        }

        if let Some(err) = self.error_banner.clone() {
            root = root.child(
                div()
                    .absolute()
                    .bottom(px(40.0))
                    .left(px(260.0))
                    .px(px(14.0))
                    .py(px(8.0))
                    .rounded(px(8.0))
                    .bg(p.danger)
                    .text_size(px(12.5))
                    .text_color(p.accent_text)
                    .child(err),
            );
        }

        if let Some(cm) = self.render_context_menu(window, cx) {
            root = root.child(cm);
        }
        if let Some(pm) = self.render_perm_modal(cx) {
            root = root.child(pm);
        }
        if let Some(im) = self.render_input_modal(cx) {
            root = root.child(im);
        }

        if let Some((name, content)) = &self.preview {
            let body = match content {
                preview::Preview::Picture(image) => gpui::img(image.clone())
                    .absolute()
                    .inset_0()
                    .size_full()
                    .object_fit(preview::IMAGE_FIT)
                    .into_any_element(),
                preview::Preview::Text(text) => div()
                    .id("quick-text")
                    .size_full()
                    .overflow_y_scroll()
                    .p(px(18.0))
                    .font_family("Consolas")
                    .text_size(px(14.0))
                    .child(text.clone())
                    .into_any_element(),
            };
            root = root.child(
                div()
                    .absolute()
                    .inset_0()
                    .occlude()
                    .bg(gpui::rgba(0x00000080))
                    .flex()
                    .items_center()
                    .justify_center()
                    .child(
                        div()
                            .w(gpui::relative(0.78))
                            .h(gpui::relative(0.8))
                            .flex()
                            .flex_col()
                            .rounded(px(12.0))
                            .overflow_hidden()
                            .bg(p.card_bg)
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .p(px(12.0))
                                    .bg(p.surface_bg)
                                    .child(
                                        div()
                                            .flex_1()
                                            .overflow_hidden()
                                            .child(format!("Quick View   /   {name}")),
                                    )
                                    .child(self.icon_btn(
                                        "quick-close",
                                        "icons/close.svg",
                                        p,
                                        cx,
                                        |this, _, cx| {
                                            this.preview = None;
                                            cx.notify();
                                        },
                                    )),
                            )
                            .child(
                                div()
                                    .relative()
                                    .flex_1()
                                    .min_h_0()
                                    .w_full()
                                    .overflow_hidden()
                                    .child(body),
                            ),
                    ),
            );
        }
        root
    }
}

fn toggle_maximize(window: &Window) {
    // GPUI 0.3.14 always uses SW_MAXIMIZE on Windows, even when maximized.
    #[cfg(windows)]
    if window.is_maximized() {
        use raw_window_handle::{HasWindowHandle, RawWindowHandle};
        use windows_sys::Win32::UI::WindowsAndMessaging::{SW_RESTORE, ShowWindowAsync};
        if let Ok(handle) = HasWindowHandle::window_handle(window)
            && let RawWindowHandle::Win32(win) = handle.as_raw()
        {
            // The borrowed handle belongs to this live GPUI window.
            unsafe {
                ShowWindowAsync(win.hwnd.get() as _, SW_RESTORE);
            }
            return;
        }
    }
    window.zoom_window();
}

fn main() {
    gpui_platform::application()
        .with_assets(icons::EmbeddedIcons)
        .run(|cx: &mut App| {
            let bounds = Bounds::centered(None, size(px(1360.0), px(820.0)), cx);
            let opts = WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(bounds)),
                titlebar: Some(TitlebarOptions {
                    title: Some("VHD Explorer".into()),
                    appears_transparent: true,
                    traffic_light_position: None,
                }),
                ..Default::default()
            };
            cx.open_window(opts, |window, cx| {
                let view = cx.new(ExplorerView::new);
                let fh = view.read(cx).focus_handle.clone();
                window.focus(&fh, cx);
                let closing = view.downgrade();
                window.on_window_should_close(cx, move |_, cx| {
                    closing
                        .update(cx, |this, cx| this.allow_close(cx))
                        .unwrap_or(true)
                });
                view
            })
            .expect("Failed to open window");
            cx.activate(true);
        });
}
