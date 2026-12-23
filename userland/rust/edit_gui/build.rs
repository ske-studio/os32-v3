use std::{env, path::PathBuf};
fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let repo = root.join("../../..");
    for input in ["tools/gen_messages.py", "assets/i18n/en.po", "assets/i18n/ja.po"] {
        println!("cargo:rerun-if-changed={}", repo.join(input).display());
    }
    assert!(std::process::Command::new("python3")
        .arg(repo.join("tools/gen_messages.py"))
        .args(["--rust", "--out"]).arg(env::var_os("OUT_DIR").unwrap())
        .status().unwrap().success());
}
