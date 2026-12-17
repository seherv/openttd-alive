//! Puts the icon and the name into the Windows program, where Explorer and the taskbar read them.

fn main() {
    println!("cargo::rerun-if-changed=assets/icon");
    #[cfg(windows)]
    windows::add_resources();
}

#[cfg(windows)]
mod windows {
    use std::path::PathBuf;
    use std::{env, fs};

    const SIZES: [u16; 7] = [16, 20, 24, 32, 48, 64, 256];
    const FOLDER_BYTES: usize = 6;
    const ENTRY_BYTES: usize = 16;

    pub fn add_resources() {
        let out: PathBuf = env::var_os("OUT_DIR").expect("cargo sets it").into();
        let file = out.join("icon.ico");
        fs::write(&file, icon()).expect("cargo's own folder takes files");
        let file = file.to_str().expect("cargo's own folder has a plain name");
        winresource::WindowsResource::new()
            .set_icon(file)
            .set("FileDescription", "OpenTTD Alive")
            .set("ProductName", "OpenTTD Alive")
            .compile()
            .expect("the icon fits into the program");
    }

    /// An .ico file, which is a list of sizes and the pictures one after the other.
    fn icon() -> Vec<u8> {
        let pictures = SIZES.map(|size| fs::read(format!("assets/icon/{size}.png")).expect("each size is a file"));
        let count = SIZES.len() as u16;
        let mut folder: Vec<u8> = [0, 1, count].into_iter().flat_map(u16::to_le_bytes).collect();
        let mut start = FOLDER_BYTES + ENTRY_BYTES * SIZES.len();
        for (size, picture) in SIZES.iter().zip(&pictures) {
            // A 0 stands for 256.
            let side = *size as u8;
            folder.extend([side, side, 0, 0]);
            folder.extend([1, 32].into_iter().flat_map(u16::to_le_bytes));
            folder.extend([picture.len(), start].into_iter().flat_map(|number| (number as u32).to_le_bytes()));
            start += picture.len();
        }
        folder.into_iter().chain(pictures.into_iter().flatten()).collect()
    }
}
