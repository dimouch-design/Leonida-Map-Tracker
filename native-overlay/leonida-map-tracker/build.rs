//! Cargo's build of the mod (Cargo.toml), as build.sh does it: native-overlay/src unchanged and the PengVIn layer
//! of src/, against the Windows stand-ins of include/, into one static library that src/lib.rs is linked with.
//! Then the folder is laid out as PengVIn's launcher installs it: LeonidaMap/ (the shipped data and icons) and
//! the licences, copied here (none of them is versioned in this folder; .gitignore).

use std::env;
use std::fs;
use std::path::{Path, PathBuf};

fn main() {
    let here = PathBuf::from(env::var("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR"));
    let root = here.join("..").join("..");
    let shared = root.join("native-overlay").join("src");
    let layer = here.join("src");

    check_versions(&here, &shared);

    let mut guarded = Vec::new(); // the files that read the game's memory under __try
    let mut plain = Vec::new();
    for (dir, may_guard) in [(&shared, true), (&layer, false)] {
        let mut files: Vec<PathBuf> = fs::read_dir(dir)
            .unwrap_or_else(|e| panic!("{}: {e}", dir.display()))
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.extension().is_some_and(|x| x == "cpp"))
            .collect();
        files.sort();
        for file in files {
            let text = fs::read_to_string(&file).unwrap_or_default();
            if may_guard && text.contains("__try") {
                guarded.push(file);
            } else {
                plain.push(file);
            }
        }
        println!("cargo:rerun-if-changed={}", dir.display());
    }
    println!("cargo:rerun-if-changed={}", here.join("include").display());

    // The guard comes in first in those files only: it takes the name __try from libstdc++ (build.sh: -include)
    let mut first = base(&here);
    first.flag("-include").flag("lmap_seh.h").files(&guarded);
    let objects = first.compile_intermediates();

    let mut all = base(&here);
    all.files(&plain);
    for object in objects {
        all.object(object);
    }
    // Every object goes in, as build.sh links them all: not only those the entry point reaches by name
    all.link_lib_modifier("+whole-archive");
    all.compile("leonida_map_tracker_cpp");
    println!("cargo:rustc-link-lib=dylib=dl");
    println!("cargo:rustc-link-lib=dylib=pthread");

    lay_out(&root, &here);
}

fn base(here: &Path) -> cc::Build {
    let mut b = cc::Build::new();
    b.cpp(true)
        .std("c++20")
        .pic(true)
        .opt_level(2)
        .warnings(false)
        .flag("-fvisibility=hidden")
        .flag("-fvisibility-inlines-hidden")
        // No GNU unique symbol, which every mod would share (PengVIn refuses a library with one)
        .flag_if_supported("-fno-gnu-unique")
        .define("UNICODE", None)
        .define("_UNICODE", None)
        .define("WIN32_LEAN_AND_MEAN", None)
        .define("NOMINMAX", None)
        .define("NDEBUG", None)
        // src/lib.rs is PengVIn's entry point and calls this one
        .define("LMAP_ENTRY_NAME", "leonida_mod_entry")
        .include(here.join("include"))
        .include(here.join("sdk"))
        .include(here.join("third_party"))
        .include(here.join("src"));
    b
}

// One version for both builds: mod.toml's must be the one the mod announces (update_check.h), as build.sh checks
fn check_versions(here: &Path, shared: &Path) {
    let toml = fs::read_to_string(here.join("mod.toml")).expect("mod.toml");
    let code = fs::read_to_string(shared.join("update_check.h")).expect("update_check.h");
    let quoted = |text: &str, after: &str| {
        text.lines()
            .find_map(|l| l.trim_start().strip_prefix(after))
            .and_then(|rest| rest.split('"').nth(1))
            .map(str::to_owned)
    };
    let in_toml = quoted(&toml, "version");
    let in_code = code.lines().find(|l| l.contains("kVersion[]")).and_then(|l| l.split('"').nth(1)).map(str::to_owned);
    assert!(
        in_toml.is_some() && in_toml == in_code,
        "mod.toml has version {in_toml:?}, update_check.h has {in_code:?}"
    );
    println!("cargo:rerun-if-changed={}", here.join("mod.toml").display());
}

// LeonidaMap/{data,icons} and the licences beside the library, made again at each build from assets/ and licenses/
fn lay_out(root: &Path, here: &Path) {
    let assets = root.join("assets");
    let target = here.join("LeonidaMap");
    let _ = fs::remove_dir_all(&target);
    for dir in ["data", "icons"] {
        copy_dir(&assets.join(dir), &target.join(dir));
        println!("cargo:rerun-if-changed={}", assets.join(dir).display());
    }
    let licences = here.join("licenses");
    let _ = fs::remove_dir_all(&licences);
    copy_dir(&root.join("licenses"), &licences);
    fs::copy(root.join("LICENSE"), here.join("LICENSE")).expect("LICENSE");
}

fn copy_dir(from: &Path, to: &Path) {
    fs::create_dir_all(to).unwrap_or_else(|e| panic!("{}: {e}", to.display()));
    for entry in fs::read_dir(from).unwrap_or_else(|e| panic!("{}: {e}", from.display())) {
        let entry = entry.expect("entry");
        let path = entry.path();
        let dest = to.join(entry.file_name());
        if path.is_dir() {
            copy_dir(&path, &dest);
        } else {
            fs::copy(&path, &dest).unwrap_or_else(|e| panic!("{}: {e}", path.display()));
        }
    }
}
