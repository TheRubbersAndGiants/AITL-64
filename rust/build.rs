
use std::env;
use std::path::PathBuf;

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let root_dir = manifest_dir.parent().unwrap().to_path_buf();
    let build_dir = root_dir.join("build");

    println!("cargo:rustc-link-search=native={}", root_dir.display());
    println!("cargo:rustc-link-search=native={}", build_dir.display());
    println!("cargo:rustc-link-lib=dylib=aitl64");

    #[cfg(any(target_os = "macos", target_os = "linux"))]
    {
        println!("cargo:rustc-link-arg=-Wl,-rpath,{}", root_dir.display());
        println!("cargo:rustc-link-arg=-Wl,-rpath,{}", build_dir.display());
    }
}

