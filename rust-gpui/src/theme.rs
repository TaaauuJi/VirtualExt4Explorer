use gpui::{Hsla, rgb};

#[derive(Clone, Copy)]
pub struct Palette {
    pub shell_bg: Hsla,
    pub card_bg: Hsla,
    pub card_border: Hsla,
    pub surface_bg: Hsla,
    pub surface_hover: Hsla,
    pub pill_selected: Hsla,
    pub accent: Hsla,
    pub accent_text: Hsla,
    pub ink: Hsla,
    pub ink_muted: Hsla,
    pub ink_subtle: Hsla,
    pub divider: Hsla,
    pub menu_bg: Hsla,
    pub search_bg: Hsla,
    pub preview_bg: Hsla,
    pub folder_top: Hsla,
    pub folder_base: Hsla,
    pub danger: Hsla,
}

fn c(hex: u32) -> Hsla {
    rgb(hex).into()
}

pub fn dark() -> Palette {
    Palette {
        shell_bg: c(0x1F1B18),
        card_bg: c(0x171412),
        card_border: c(0x2E2824),
        surface_bg: c(0x27221F),
        surface_hover: c(0x302A26),
        pill_selected: c(0x4C3629),
        accent: c(0xD97742),
        accent_text: c(0xFFFFFF),
        ink: c(0xF4EFEA),
        ink_muted: c(0xADA39B),
        ink_subtle: c(0x7A716A),
        divider: c(0x2B2521),
        menu_bg: c(0x25211E),
        search_bg: c(0x2B2623),
        preview_bg: c(0x211D1A),
        folder_top: c(0xF5BE4F),
        folder_base: c(0xD9902B),
        danger: c(0xE05246),
    }
}

pub fn light() -> Palette {
    Palette {
        shell_bg: c(0xECE3DA),
        card_bg: c(0xFBF9F7),
        card_border: c(0xDFD4C9),
        surface_bg: c(0xF3ECE5),
        surface_hover: c(0xE6DDD3),
        pill_selected: c(0xEAD7C9),
        accent: c(0xC2410C),
        accent_text: c(0xFFFFFF),
        ink: c(0x231E1A),
        ink_muted: c(0x6B6159),
        ink_subtle: c(0x9A8F86),
        divider: c(0xE4DAD0),
        menu_bg: c(0xFFFFFF),
        search_bg: c(0xE3D8CD),
        preview_bg: c(0xF2EBE4),
        folder_top: c(0xF5BE4F),
        folder_base: c(0xD9902B),
        danger: c(0xC42B1C),
    }
}

pub fn tag_color(tag: &str) -> Hsla {
    let colors = [0x2EA043, 0xD97742, 0x3B82F6, 0xA855F7, 0xEC4899];
    let mut h: usize = 0;
    for b in tag.bytes() {
        h = h.wrapping_mul(31).wrapping_add(b as usize);
    }
    c(colors[h % colors.len()])
}

pub fn file_badge_color(name: &str, ftype: &str) -> Hsla {
    if matches!(ftype, "APK" | "APKS" | "XAPK" | "AAB" | "APEX") {
        c(0x32B875)
    } else if matches!(ftype, "DEX" | "ODEX" | "VDEX" | "OAT" | "ART") {
        c(0xE28A37)
    } else if matches!(ftype, "PNG" | "JPG" | "JPEG" | "WEBP" | "GIF" | "BMP") {
        c(0xA855F7)
    } else if matches!(ftype, "SH" | "SO" | "ELF" | "BIN") || name.ends_with(".rc") {
        c(0x2EA043)
    } else if matches!(ftype, "ZIP" | "TAR" | "GZ" | "XZ" | "JAR") {
        c(0xD97742)
    } else if matches!(ftype, "JSON" | "XML" | "CONF" | "PROP" | "TXT" | "MD") {
        c(0x64748B)
    } else {
        c(0x5B8DEF)
    }
}
