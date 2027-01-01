use gpui::{AssetSource, Result, SharedString};
use std::borrow::Cow;

pub struct EmbeddedIcons;

macro_rules! icon_svg {
    ($d:literal) => {
        concat!(
            r#"<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round"><path d=""#,
            $d,
            r#""/></svg>"#
        )
        .as_bytes()
    };
}

impl AssetSource for EmbeddedIcons {
    fn load(&self, path: &str) -> Result<Option<Cow<'static, [u8]>>> {
        let bytes: Option<&'static [u8]> = match path {
            "icons/back.svg" => Some(icon_svg!("M15 6 L9 12 L15 18")),
            "icons/forward.svg" => Some(icon_svg!("M9 6 L15 12 L9 18")),
            "icons/up.svg" => Some(icon_svg!("M12 19 V5 M6 11 L12 5 L18 11")),
            "icons/refresh.svg" => Some(icon_svg!("M20 12 A8 8 0 1 1 17.6 6.4 M20 4 V9 H15")),
            "icons/edit.svg" => Some(icon_svg!(
                "M4 20 H8 L18.5 9.5 A2.1 2.1 0 0 0 15.5 6.5 L5 17 Z M13.5 8.5 L16.5 11.5"
            )),
            "icons/sidebar.svg" => Some(icon_svg!(
                "M3 5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 V19 A2 2 0 0 1 19 21 H5 A2 2 0 0 1 3 19 Z M9 3 V21"
            )),
            "icons/search.svg" => Some(icon_svg!(
                "M11 4 A7 7 0 1 0 11 18 A7 7 0 1 0 11 4 Z M16.5 16.5 L21 21"
            )),
            "icons/home.svg" => Some(icon_svg!(
                "M3 10.5 L12 3 L21 10.5 V20 A1 1 0 0 1 20 21 H15 V14 H9 V21 H4 A1 1 0 0 1 3 20 Z"
            )),
            "icons/pin.svg" => Some(icon_svg!(
                "M15 3 L21 9 L19 11 L17 10 L13 14 L14 18 L12 20 L8 16 L4 20 L8 16 L4 12 L6 10 L10 11 L14 7 L13 5 Z"
            )),
            "icons/folder.svg" => Some(icon_svg!(
                "M3 6 A2 2 0 0 1 5 4 H9.5 L11.5 6.5 H19 A2 2 0 0 1 21 8.5 V18 A2 2 0 0 1 19 20 H5 A2 2 0 0 1 3 18 Z"
            )),
            "icons/drive.svg" => Some(icon_svg!(
                "M4 6 A2 2 0 0 1 6 4 H18 A2 2 0 0 1 20 6 V18 A2 2 0 0 1 18 20 H6 A2 2 0 0 1 4 18 Z M4 14 H20 M16 17 H17"
            )),
            "icons/plus.svg" => Some(icon_svg!("M12 5 V19 M5 12 H19")),
            "icons/close.svg" => Some(icon_svg!("M6 6 L18 18 M18 6 L6 18")),
            "icons/min.svg" => Some(icon_svg!("M5 12 H19")),
            "icons/max.svg" => Some(icon_svg!("M5 5 H19 V19 H5 Z")),
            "icons/restore.svg" => Some(icon_svg!("M5 8 H16 V19 H5 Z M8 8 V5 H19 V16 H16")),
            "icons/cut.svg" => Some(icon_svg!(
                "M6 6 A2.5 2.5 0 1 0 6 11 A2.5 2.5 0 1 0 6 6 Z M6 13 A2.5 2.5 0 1 0 6 18 A2.5 2.5 0 1 0 6 13 Z M20 5 L8.5 14.5 M20 19 L8.5 9.5"
            )),
            "icons/copy.svg" => Some(icon_svg!(
                "M9 9 H19 A2 2 0 0 1 21 11 V19 A2 2 0 0 1 19 21 H11 A2 2 0 0 1 9 19 Z M5 15 H4 A2 2 0 0 1 2 13 V5 A2 2 0 0 1 4 3 H12 A2 2 0 0 1 14 5 V6"
            )),
            "icons/paste.svg" => Some(icon_svg!(
                "M9 4 H15 V7 H9 Z M7 5 H5 A2 2 0 0 0 3 7 V19 A2 2 0 0 0 5 21 H19 A2 2 0 0 0 21 19 V7 A2 2 0 0 0 19 5 H17"
            )),
            "icons/trash.svg" => Some(icon_svg!(
                "M4 7 H20 M10 11 V17 M14 11 V17 M5 7 L6 19 A2 2 0 0 0 8 21 H16 A2 2 0 0 0 18 19 L19 7 M9 7 V4 H15 V7"
            )),
            "icons/sort.svg" => Some(icon_svg!(
                "M7 4 V20 M3 16 L7 20 L11 16 M17 20 V4 M13 8 L17 4 L21 8"
            )),
            "icons/view.svg" => Some(icon_svg!("M4 6 H20 M4 12 H20 M4 18 H20")),
            "icons/inspector.svg" => Some(icon_svg!(
                "M3 5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 V19 A2 2 0 0 1 19 21 H5 A2 2 0 0 1 3 19 Z M15 3 V21"
            )),
            "icons/sun.svg" => Some(icon_svg!(
                "M12 8 A4 4 0 1 0 12 16 A4 4 0 1 0 12 8 Z M12 2 V4 M12 20 V22 M4.93 4.93 L6.34 6.34 M17.66 17.66 L19.07 19.07 M2 12 H4 M20 12 H22 M4.93 19.07 L6.34 17.66 M17.66 6.34 L19.07 4.93"
            )),
            "icons/moon.svg" => Some(icon_svg!("M12 3 A9 9 0 1 0 21 12 A7 7 0 0 1 12 3 Z")),
            "icons/eject.svg" => Some(icon_svg!("M12 5 L5 14 H19 Z M5 18 H19")),
            "icons/shield.svg" => Some(icon_svg!(
                "M12 3 L19 6 V11 C19 16 15.5 19.5 12 21 C8.5 19.5 5 16 5 11 V6 Z"
            )),
            "icons/shelf.svg" => Some(icon_svg!(
                "M4 13 L6 5 H18 L20 13 V19 A2 2 0 0 1 18 21 H6 A2 2 0 0 1 4 19 Z M4 13 H9 L10.5 16 H13.5 L15 13 H20"
            )),
            "icons/tag.svg" => Some(icon_svg!("M6 3 H18 V21 L12 16 L6 21 Z")),
            "icons/chevron_right.svg" => Some(icon_svg!("M9 6 L15 12 L9 18")),
            "icons/chevron_down.svg" => Some(icon_svg!("M6 9 L12 15 L18 9")),
            "icons/android.svg" => Some(icon_svg!(
                "M3 16a9 9 0 0 1 18 0Z M7 8.5 4.5 4 M17 8.5 19.5 4 M8 12h.7 M15.3 12h.7 M5 19h14"
            )),
            "icons/package.svg" => Some(icon_svg!(
                "M3 7l9-5 9 5v10l-9 5-9-5Z M3 7l9 5 9-5 M12 12v10 M8 5l9 5v4"
            )),
            "icons/code.svg" => Some(icon_svg!("M7 7l-5 5 5 5 M17 7l5 5-5 5 M14 4l-4 16")),
            "icons/database.svg" => Some(icon_svg!(
                "M4 6a8 3 0 1 0 16 0 8 3 0 1 0-16 0v12a8 3 0 0 0 16 0V6 M4 12a8 3 0 0 0 16 0"
            )),
            "icons/terminal.svg" => Some(icon_svg!("M2 4h20v16H2Z M6 9l3 3-3 3 M12 15h5")),
            "icons/chip.svg" => Some(icon_svg!(
                "M5 5h14v14H5Z M9 9h6v6H9Z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3"
            )),
            "icons/picture.svg" => Some(icon_svg!("M3 4h18v16H3Z M3 17l5-5 4 4 4-6 5 6 M8 8h1")),
            "icons/document.svg" => Some(icon_svg!("M5 2h9l5 5v15H5Z M14 2v6h5 M9 12h6 M9 16h4")),
            "icons/link.svg" => Some(icon_svg!(
                "M10 7l3-3a5 5 0 0 1 7 7l-3 3 M7 10l-3 3a5 5 0 0 0 7 7l3-3 M8 16l8-8"
            )),
            _ => None,
        };
        Ok(bytes.map(Cow::Borrowed))
    }

    fn list(&self, _path: &str) -> Result<Vec<SharedString>> {
        Ok(Vec::new())
    }
}
