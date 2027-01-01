use crate::fs::{self, Entry};
use gpui::{Image, ImageFormat};
use std::sync::Arc;

pub enum Preview {
    Picture(Arc<Image>),
    Text(String),
}

pub fn read(entry: &Entry) -> Result<Preview, String> {
    if entry.bytes > 8 * 1024 * 1024 || entry.bits & 0xf000 != 0x8000 {
        return Err("Quick View supports regular files up to 8 MiB.".into());
    }
    let bytes = if crate::explorer::host(&entry.full) {
        std::fs::read(&entry.full).map_err(|e| e.to_string())?
    } else {
        let dir = std::env::temp_dir().join(format!("VhdView-{}", uuid::Uuid::new_v4()));
        std::fs::create_dir(&dir).map_err(|e| e.to_string())?;
        let path = dir.join("preview");
        let result = fs::call("preview", &entry.full, &path.to_string_lossy(), 0)
            .and_then(|_| std::fs::read(&path).map_err(|e| e.to_string()));
        let _ = std::fs::remove_file(path);
        let _ = std::fs::remove_dir(dir);
        result?
    };
    let format = match entry.file_type().as_str() {
        "PNG" => Some(ImageFormat::Png),
        "JPG" | "JPEG" => Some(ImageFormat::Jpeg),
        "WEBP" => Some(ImageFormat::Webp),
        "BMP" => Some(ImageFormat::Bmp),
        "GIF" => Some(ImageFormat::Gif),
        _ => None,
    };
    if let Some(format) = format {
        return Ok(Preview::Picture(Arc::new(Image::from_bytes(format, bytes))));
    }
    let sample = &bytes[..bytes.len().min(250_000)];
    let text = if sample.is_empty() {
        "Empty file".to_string()
    } else if sample.contains(&0) || std::str::from_utf8(sample).is_err() {
        let mut out = format!("Hex preview · first {} bytes\n\n", sample.len().min(4096));
        for (i, row) in sample.chunks(16).take(256).enumerate() {
            out.push_str(&format!("{:08X}    {:02X?}\n", i * 16, row));
        }
        out
    } else {
        let mut out = String::from_utf8_lossy(sample).into_owned();
        if bytes.len() > sample.len() {
            out.push_str("\n… Preview truncated");
        }
        out
    };
    Ok(Preview::Text(text))
}

pub const IMAGE_FIT: gpui::ObjectFit = gpui::ObjectFit::ScaleDown;

#[test]
fn quick_view_preserves_small_images_and_fits_large_ones() {
    use gpui::{Bounds, DevicePixels, point, px, size};
    let viewport = Bounds::new(point(px(0.), px(0.)), size(px(800.), px(600.)));
    for (width, height, expected_w, expected_h) in [
        (32, 16, 32., 16.),
        (1600, 800, 800., 400.),
        (800, 1600, 300., 600.),
    ] {
        let image = size(
            DevicePixels::from(width as u32),
            DevicePixels::from(height as u32),
        );
        let fitted = IMAGE_FIT.get_bounds(viewport, image);
        assert_eq!(fitted.size, size(px(expected_w), px(expected_h)));
        assert_eq!(fitted.center(), viewport.center());
    }
}
