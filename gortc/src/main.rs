use std::path::PathBuf;
use std::process::{Command, ExitCode};

fn usage() -> ExitCode {
    eprintln!(
        "usage: gortc <check|emit|build|run> [options] FILE.gort...\n\n  check           type-check only; no `main` needed\n  emit            print the generated C\n  build -o OUT    compile to an executable (needs cc)\n  run             build and run\n\noptions:\n  --instances     list the generic instances of the program\n  --effects       list the functions that may park\n  --owns          list the fields that could be declared `owns`\n  --infer-owns    treat every field that could be `owns` as owned\n  --notes         say which `new` objects are counted and why\n  --sanitize      build with ASan and UBSan (implies --leak-check)\n  --leak-check    count live objects and fail with exit 70 if any is left at exit (off by default)\n  --atomic-refs   give every `ref` object the shared layout (atomic counts and a lock), to measure a program both ways\n  --keep-c        keep the generated C next to the output\n  --link FILE.c   also compile and link a C file (the runtime's side of `extern` declarations)"
    );
    ExitCode::from(2)
}

fn main() -> ExitCode {
    let mut args = std::env::args().skip(1);
    let Some(cmd) = args.next() else { return usage() };
    let mut files: Vec<String> = Vec::new();
    let mut out: Option<PathBuf> = None;
    let (mut notes, mut sanitize, mut keep_c, mut instances, mut effects) = (false, false, false, false, false);
    let mut leak_check = false;
    let mut rest_args: Vec<String> = Vec::new();
    let mut links: Vec<String> = Vec::new();
    let mut after_dd = false;
    while let Some(a) = args.next() {
        if after_dd {
            rest_args.push(a);
            continue;
        }
        match a.as_str() {
            "--" => after_dd = true,
            "-o" => out = args.next().map(PathBuf::from),
            "--notes" => notes = true,
            "--instances" => instances = true,
            "--effects" => effects = true,
            "--owns" => gortc::share::INFER_OWNS.store(1, std::sync::atomic::Ordering::Relaxed),
            "--infer-owns" => gortc::share::INFER_OWNS.store(2, std::sync::atomic::Ordering::Relaxed),
            "--sanitize" => sanitize = true,
            "--leak-check" => leak_check = true,
            "--keep-c" => keep_c = true,
            "--atomic-refs" => gortc::codegen::ATOMIC_REFS.store(true, std::sync::atomic::Ordering::Relaxed),
            "--link" => links.extend(args.next()),
            _ if a.starts_with('-') => return usage(),
            _ => files.push(a),
        }
    }
    if !matches!(cmd.as_str(), "check" | "emit" | "build" | "run") || files.is_empty() {
        return usage();
    }
    let mut srcs = Vec::new();
    for f in &files {
        match std::fs::read_to_string(f) {
            Ok(s) => srcs.push((f.clone(), s)),
            Err(e) => {
                eprintln!("gortc: {}: {}", f, e);
                return ExitCode::from(2);
            }
        }
    }
    let o = match gortc::compile_with(&srcs, cmd == "build" || cmd == "run") {
        Ok(o) => o,
        Err(ds) => {
            for d in &ds {
                eprintln!("{}", d);
            }
            eprintln!("gortc: {} error(s)", ds.len());
            return ExitCode::from(1);
        }
    };
    if instances {
        for i in &o.instances {
            eprintln!("{}", i);
        }
    }
    for w in &o.warnings {
        eprintln!("{}:{}:{}: warning: {}", w.file, w.line, w.col, w.msg);
    }
    if effects {
        for n in &o.effects {
            eprintln!("{}", n);
        }
    }
    if notes {
        for n in &o.notes {
            eprintln!("{}", n);
        }
    }
    if cmd == "check" {
        return ExitCode::SUCCESS;
    }
    if cmd == "emit" {
        print!("{}", o.c);
        return ExitCode::SUCCESS;
    }
    let exe = out.unwrap_or_else(|| std::env::temp_dir().join(format!("gortc-{}", std::process::id())));
    let cfile = exe.with_extension("c");
    if let Err(e) = std::fs::write(&cfile, &o.c) {
        eprintln!("gortc: {}: {}", cfile.display(), e);
        return ExitCode::from(2);
    }
    let mut cc = Command::new(std::env::var("CC").unwrap_or_else(|_| "cc".into()));
    let opt = std::env::var("GORTC_OPT").unwrap_or_else(|_| "-O1".into());   // e.g. GORTC_OPT=-O2 for a benchmark
    cc.arg(&opt);
    cc.args(["-std=gnu11", "-g", "-fwrapv", "-Wall", "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-but-set-variable"]);
    if sanitize || leak_check {
        cc.arg("-DGORT_LEAKCHECK");   // count live objects and fail (exit 70) if any is left at exit
    }
    if sanitize {
        cc.arg("-fsanitize=address,undefined");
    }
    cc.arg(&cfile).args(&links).arg("-o").arg(&exe);
    match cc.status() {
        Ok(s) if s.success() => {}
        Ok(_) => {
            eprintln!("gortc: the C compiler rejected the generated code ({} kept)", cfile.display());
            return ExitCode::from(3);
        }
        Err(e) => {
            eprintln!("gortc: cannot run the C compiler: {}", e);
            return ExitCode::from(2);
        }
    }
    if cmd == "build" {
        if !keep_c {
            let _ = std::fs::remove_file(&cfile);
        }
        return ExitCode::SUCCESS;
    }
    let status = Command::new(&exe).args(&rest_args).status();
    let _ = std::fs::remove_file(&exe);
    if !keep_c {
        let _ = std::fs::remove_file(&cfile);
    }
    match status {
        Ok(s) => ExitCode::from(s.code().unwrap_or(1) as u8),
        Err(e) => {
            eprintln!("gortc: {}", e);
            ExitCode::from(2)
        }
    }
}
