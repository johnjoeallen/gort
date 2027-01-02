//! Runs every program under tests/: ok/ must build under ASan+UBSan and print the .out file (the runtime also fails
//! the run if any counted object is still live at exit), err/ must be rejected with the message named on its first
//! line (`// error: ...`), warn/ must be accepted and print each `// warning:` text (and none that contains a `// no-warning:` text), trap/ must exit with the code named in `// expect-exit:` and print `// stderr:` text.

use std::path::{Path, PathBuf};
use std::process::Command;

fn gortc() -> PathBuf {
    PathBuf::from(env!("CARGO_BIN_EXE_gortc"))
}

fn files(dir: &str) -> Vec<PathBuf> {
    let d = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests").join(dir);
    let mut v: Vec<PathBuf> = std::fs::read_dir(d).unwrap().map(|e| e.unwrap().path()).filter(|p| p.extension().map(|e| e == "gort").unwrap_or(false)).collect();
    v.sort();
    v
}

fn header(p: &Path, key: &str) -> Vec<String> {
    let src = std::fs::read_to_string(p).unwrap();
    src.lines().take_while(|l| l.starts_with("//")).filter_map(|l| l.strip_prefix(&format!("// {}:", key)).map(|s| s.trim().to_string())).collect()
}

fn run_program(p: &Path) -> std::process::Output {
    let out = std::env::temp_dir().join(format!("gortc-test-{}-{}", std::process::id(), p.file_stem().unwrap().to_string_lossy()));
    let mut cmd = Command::new(gortc());
    cmd.args(["build", "--sanitize"]);
    // a sibling .c file supplies the runtime side of the program's `extern` declarations
    let c = p.with_extension("c");
    if c.exists() {
        cmd.arg("--link").arg(&c);
    }
    let b = cmd.arg("-o").arg(&out).arg(p).output().unwrap();
    assert!(b.status.success(), "{}: build failed\n{}", p.display(), String::from_utf8_lossy(&b.stderr));
    let r = Command::new(&out).output().unwrap();
    let _ = std::fs::remove_file(&out);
    r
}

#[test]
fn ok_programs() {
    for p in files("ok") {
        let r = run_program(&p);
        let want = std::fs::read_to_string(p.with_extension("out")).unwrap();
        assert!(r.status.success(), "{}: exit {:?}\nstderr: {}", p.display(), r.status.code(), String::from_utf8_lossy(&r.stderr));
        assert_eq!(String::from_utf8_lossy(&r.stdout), want, "{}: output differs", p.display());
    }
}

#[test]
fn rejected_programs() {
    for p in files("err") {
        let want = header(&p, "error");
        assert!(!want.is_empty(), "{}: no `// error:` line", p.display());
        // `emit` accepts a library; a missing `main` is only an error when building, so that case is checked with `build`
        let mode = if std::fs::read_to_string(&p).unwrap().contains("no `main`") { "build" } else { "emit" };
        let r = Command::new(gortc()).arg(mode).arg(&p).output().unwrap();
        assert_eq!(r.status.code(), Some(1), "{}: should fail to compile", p.display());
        let err = String::from_utf8_lossy(&r.stderr);
        for w in want {
            assert!(err.contains(&w), "{}: expected `{}` in\n{}", p.display(), w, err);
        }
    }
}

#[test]
fn trapping_programs() {
    for p in files("trap") {
        let code: i32 = header(&p, "expect-exit")[0].parse().unwrap();
        let r = run_program(&p);
        assert_eq!(r.status.code(), Some(code), "{}", p.display());
        let want = std::fs::read_to_string(p.with_extension("out")).unwrap();
        assert_eq!(String::from_utf8_lossy(&r.stdout), want, "{}: output differs", p.display());
        for w in header(&p, "stderr") {
            assert!(String::from_utf8_lossy(&r.stderr).contains(&w), "{}: stderr lacks `{}`", p.display(), w);
        }
    }
}

#[test]
fn warned_programs() {
    for p in files("warn") {
        let r = Command::new(gortc()).arg("check").arg(&p).output().unwrap();
        let err = String::from_utf8_lossy(&r.stderr);
        assert_eq!(r.status.code(), Some(0), "{}: a warning must not fail the build\n{}", p.display(), err);
        for w in header(&p, "warning") {
            assert!(err.contains(&format!("warning: {}", w)) || err.contains(&w), "{}: expected warning `{}` in\n{}", p.display(), w, err);
        }
        for w in header(&p, "no-warning") {
            assert!(!err.contains(&w), "{}: unexpected warning `{}` in\n{}", p.display(), w, err);
        }
    }
}

fn check_with(p: &Path, flag: Option<&str>) -> std::process::Output {
    let mut c = Command::new(gortc());
    c.arg("check");
    if let Some(f) = flag {
        c.arg(f);
    }
    c.arg(p).output().unwrap()
}

#[test]
fn owns_inference() {
    // --owns lists the fields that could be declared `owns` (and none that a use contradicts)
    let c = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/infer/candidates.gort");
    let r = check_with(&c, Some("--owns"));
    assert!(r.status.success(), "{}", String::from_utf8_lossy(&r.stderr));
    let err = String::from_utf8_lossy(&r.stderr);
    for w in header(&c, "warning") {
        assert!(err.contains(&w), "{}: missing `{}` in\n{}", c.display(), w, err);
    }
    for w in header(&c, "no-warning") {
        assert!(!err.contains(&w), "{}: unexpected `{}` in\n{}", c.display(), w, err);
    }
    // --infer-owns treats them as owned: a program that is rejected without it is accepted with it
    let a = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/infer/applied.gort");
    let off = check_with(&a, None);
    assert_eq!(off.status.code(), Some(1), "{} should be rejected without inference", a.display());
    for w in header(&a, "default-error") {
        assert!(String::from_utf8_lossy(&off.stderr).contains(&w), "{}: missing `{}`", a.display(), w);
    }
    let on = check_with(&a, Some("--infer-owns"));
    assert!(on.status.success(), "{} should pass with inference\n{}", a.display(), String::from_utf8_lossy(&on.stderr));
    // and a field that is shared stays unowned with inference on
    let s = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/err/share_alias_inner.gort");
    assert_eq!(check_with(&s, Some("--infer-owns")).status.code(), Some(1));
}

/// The samples under gort/ that are meant to compile stay compiling: they use the runtime declarations and most of the language.
#[test]
fn samples_check() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("..").join("gort");
    let list = |d: &str| -> Vec<PathBuf> {
        let mut v: Vec<PathBuf> = std::fs::read_dir(root.join(d)).unwrap().map(|e| e.unwrap().path()).filter(|p| p.extension().map(|e| e == "gort").unwrap_or(false)).collect();
        v.sort();
        v
    };
    for sample in ["http-mini", "http-mid", "redis"] {
        let mut files = list("runtime");
        files.extend(list(sample));
        let r = Command::new(gortc()).arg("check").args(&files).output().unwrap();
        assert!(r.status.success(), "gort/{} does not type-check:\n{}", sample, String::from_utf8_lossy(&r.stderr));
    }
}

// ---- aspects (D19, src/weave.rs): tests/aspect/{ok,err}

fn aspect_files(dir: &str) -> Vec<PathBuf> {
    let d = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/aspect").join(dir);
    let mut v: Vec<PathBuf> = std::fs::read_dir(d).unwrap().map(|e| e.unwrap().path()).filter(|p| p.extension().map(|e| e == "gort").unwrap_or(false)).collect();
    v.sort();
    v
}

#[test]
fn aspect_ok_programs() {
    for p in aspect_files("ok") {
        let r = run_program(&p);
        let want = std::fs::read_to_string(p.with_extension("out")).unwrap();
        assert!(r.status.success(), "{}: exit {:?}\nstderr: {}", p.display(), r.status.code(), String::from_utf8_lossy(&r.stderr));
        assert_eq!(String::from_utf8_lossy(&r.stdout), want, "{}: output differs", p.display());
    }
}

#[test]
fn aspect_rejected_programs() {
    for p in aspect_files("err") {
        let want = header(&p, "error");
        assert!(!want.is_empty(), "{}: no `// error:` line", p.display());
        let r = Command::new(gortc()).arg("emit").arg(&p).output().unwrap();
        assert_eq!(r.status.code(), Some(1), "{}: should fail to compile", p.display());
        let err = String::from_utf8_lossy(&r.stderr);
        for w in want {
            assert!(err.contains(&w), "{}: expected `{}` in\n{}", p.display(), w, err);
        }
    }
}

#[test]
fn aspect_notes_list_woven_join_points() {
    let p = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/aspect/ok/unmatched.gort");
    let r = Command::new(gortc()).args(["run", "--notes"]).arg(&p).output().unwrap();
    let err = String::from_utf8_lossy(&r.stderr);
    assert!(err.contains("marked"), "--notes should list the woven `marked`:\n{}", err);
    assert!(err.contains("woven: marked"), "expected `woven: marked <- ...`:\n{}", err);
    assert!(!err.contains("woven: plain"), "`plain` must not be woven:\n{}", err);
}

/// D21: which arena blocks are left without dropping their objects (tests/ok/heap.gort). A block that may hold something from outside, or
/// something whose drop matters, must keep its drops.
#[test]
fn arena_blocks_without_teardown() {
    let p = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/ok/heap.gort");
    let r = Command::new(gortc()).arg("emit").arg(&p).output().unwrap();
    assert!(r.status.success(), "{}", String::from_utf8_lossy(&r.stderr));
    let c = String::from_utf8_lossy(&r.stdout);
    // the body of the C function emitted for `name`
    let body = |name: &str| -> String {
        // its definition is the line that opens a brace; the prototype and the calls do not
        let at = c.match_indices(&format!(" g_{}(", name)).map(|(i, _)| i).find(|&i| c[i..].lines().next().unwrap().ends_with('{')).unwrap_or_else(|| panic!("no g_{}", name));
        c[at..].split("\n}\n").next().unwrap().to_string()
    };
    for f in ["whole", "ways", "thrown"] {
        assert!(body(f).contains("gort_sec_leave_bulk(") && !body(f).contains("gort_sec_leave(&"), "`{}` should skip its drops", f);
    }
    for f in ["holdsOuter", "callsOuter", "cleanups", "regions"] {
        assert!(!body(f).contains("gort_sec_leave_bulk("), "`{}` must keep its drops", f);
    }
    // a cleanup() behind another object, made by a callee (tests/ok/stack.gort)
    let p = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/ok/stack.gort");
    let r = Command::new(gortc()).arg("emit").arg(&p).output().unwrap();
    assert!(r.status.success(), "{}", String::from_utf8_lossy(&r.stderr));
    let c = String::from_utf8_lossy(&r.stdout);
    let at = c.match_indices(" g_inWrapper(").map(|(i, _)| i).find(|&i| c[i..].lines().next().unwrap().ends_with('{')).expect("no g_inWrapper");
    assert!(!c[at..].split("\n}\n").next().unwrap().contains("gort_sec_leave_bulk("), "`inWrapper` must keep its drops");
}

/// A `ref` object's 4-byte count sticks at its maximum instead of wrapping: the object is never freed, and the program says so once.
#[test]
fn plain_count_sticks() {
    let dir = std::env::temp_dir().join(format!("gortc-test-{}-stick", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    let (src, c, exe) = (dir.join("s.gort"), dir.join("s.c"), dir.join("s"));
    std::fs::write(&src, "package main\nstruct L { v: i32 }\nstruct H { a: ref L, b: ref L, c: ref L, d: ref L }\nfn f() {\n    ref L l = new L { v: 7 }\n    ref H h = new H { a: l, b: l, c: l, d: l }\n    println(h.d.v)\n}\nfn main() {\n    f()\n    f()\n}\n").unwrap();
    let r = Command::new(gortc()).arg("emit").arg(&src).output().unwrap();
    assert!(r.status.success(), "{}", String::from_utf8_lossy(&r.stderr));
    std::fs::write(&c, &r.stdout).unwrap();
    let b = Command::new("cc").args(["-std=gnu11", "-fwrapv", "-w", "-DGORT_PCOUNT_MAX=4u"]).arg(&c).arg("-o").arg(&exe).arg("-lpthread").output().unwrap();
    assert!(b.status.success(), "{}", String::from_utf8_lossy(&b.stderr));
    let r = Command::new(&exe).output().unwrap();
    let _ = std::fs::remove_dir_all(&dir);
    assert!(r.status.success());
    assert_eq!(String::from_utf8_lossy(&r.stdout), "7\n7\n");
    assert_eq!(String::from_utf8_lossy(&r.stderr).matches("it will never be freed").count(), 1);
}
