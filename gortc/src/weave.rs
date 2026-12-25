//! Aspect weaving (D19), done on the syntax tree before type checking.
//!
//! An `aspect` holds advice: ordinary functions annotated `@around(@pkg.mark)`, `@before(..)`, `@after(..)`,
//! `@afterReturning(..)`, `@afterThrowing(..)`. A function (or inline method) that carries the annotation, or whose
//! `pkg.name` matches a glob, is rewritten:
//!
//! * its body moves to `name__orig`, unchanged;
//! * `name` becomes a wrapper with the same signature whose body is the advice, instantiated for this target: `jp.proceed()` is a
//!   direct call of the next layer, `jp.name` a string literal, `jp.argN` the Nth parameter, and the type parameter `R` of the
//!   advice is the target's result type (so one `@around` advice serves targets with different results);
//! * `@around` advice is one layer each (lowest `@order` outermost, then declaration order); `@before`, `@afterReturning`,
//!   `@afterThrowing` and `@after` form the innermost layer, in that order.
//!
//! Weaving happens before name resolution and typing, so the effect, `throws`, `sync` and borrow checks see the woven code like
//! hand-written code. Unadvised functions are not touched. Not covered yet: `@order` between kinds, `@inside`, advice on
//! out-of-line methods or `extern` functions, and an `@after` that sees the throw of an `@afterReturning` of the same function.

use crate::ast::*;
use crate::diag::Diag;

#[derive(Clone, Copy, PartialEq, Debug)]
enum Kind {
    Around,
    Before,
    After,
    AfterReturning,
    AfterThrowing,
}

#[derive(Clone)]
enum Pointcut {
    Annot(String),
    Glob(String),
}

#[derive(Clone)]
struct Advice {
    aspect: String,
    fd: FnDecl,
    kind: Kind,
    cut: Pointcut,
    order: i64,
    seq: usize,
    file: String,
}

fn diag(file: &str, line: u32, col: u32, msg: impl Into<String>) -> Diag {
    Diag { file: file.to_string(), line, col, msg: msg.into() }
}

fn glob_match(pat: &str, s: &str) -> bool {
    match pat.find('*') {
        None => pat == s,
        Some(i) => {
            let (pre, rest) = (&pat[..i], &pat[i + 1..]);
            if !s.starts_with(pre) {
                return false;
            }
            let s = &s[pre.len()..];
            (0..=s.len()).any(|k| s.is_char_boundary(k) && glob_match(rest, &s[k..]))
        }
    }
}

pub fn show(t: &TypeExpr) -> String {
    let mut s = t.name.clone();
    if !t.args.is_empty() {
        s.push('<');
        s.push_str(&t.args.iter().map(show).collect::<Vec<_>>().join(", "));
        s.push('>');
    }
    if t.optional {
        s.push('?');
    }
    s
}

/// Weaves every file in place. Returns the `--notes` lines (one per woven function).
pub fn weave(files: &mut [File]) -> Result<Vec<String>, Vec<Diag>> {
    let mut errs = Vec::new();
    let mut advice: Vec<Advice> = Vec::new();
    let mut seq = 0;
    for f in files.iter_mut() {
        let fname = f.name.clone();
        let mut keep = Vec::new();
        for it in std::mem::take(&mut f.items) {
            let Item::Aspect(a) = it else {
                keep.push(it);
                continue;
            };
            for fd in a.advice {
                seq += 1;
                match read_advice(&fname, &a.name, fd, seq, &mut errs) {
                    Some(ad) => advice.push(ad),
                    None => {}
                }
            }
        }
        f.items = keep;
    }
    if !errs.is_empty() {
        return Err(errs);
    }
    if advice.is_empty() {
        return Ok(Vec::new());
    }
    let mut notes = Vec::new();
    for f in files.iter_mut() {
        let pkg = f.package.clone().unwrap_or_default();
        let fname = f.name.clone();
        let items = std::mem::take(&mut f.items);
        let mut out = Vec::new();
        for it in items {
            match it {
                Item::Fn(fd) if fd.owner.is_none() => {
                    for w in weave_fn(&fname, &pkg, None, fd, &advice, &mut errs, &mut notes) {
                        out.push(Item::Fn(w));
                    }
                }
                Item::Struct(mut sd) => {
                    let owner = sd.name.clone();
                    let ms = std::mem::take(&mut sd.methods);
                    for m in ms {
                        if m.owner.is_none() {
                            sd.methods.extend(weave_fn(&fname, &pkg, Some(&owner), m, &advice, &mut errs, &mut notes));
                        } else {
                            sd.methods.push(m);
                        }
                    }
                    out.push(Item::Struct(sd));
                }
                other => out.push(other),
            }
        }
        f.items = out;
    }
    if errs.is_empty() {
        Ok(notes)
    } else {
        Err(errs)
    }
}

fn read_advice(file: &str, aspect: &str, fd: FnDecl, seq: usize, errs: &mut Vec<Diag>) -> Option<Advice> {
    let mut kind = None;
    let mut cut = None;
    let mut order = 0i64;
    for a in &fd.annots {
        let k = match a.name.as_str() {
            "around" => Some(Kind::Around),
            "before" => Some(Kind::Before),
            "after" => Some(Kind::After),
            "afterReturning" => Some(Kind::AfterReturning),
            "afterThrowing" => Some(Kind::AfterThrowing),
            "order" => {
                match a.arg.as_deref().and_then(|s| s.parse::<i64>().ok()) {
                    Some(n) => order = n,
                    None => errs.push(diag(file, a.line, a.col, "`@order` takes an integer: `@order(1)`")),
                }
                continue;
            }
            other => {
                errs.push(diag(file, a.line, a.col, format!("unknown annotation `@{}` on advice `{}`", other, fd.name)));
                continue;
            }
        };
        kind = k;
        let Some(arg) = a.arg.clone() else {
            errs.push(diag(file, a.line, a.col, format!("`@{}` needs a pointcut: `@{}(@pkg.name)` or `@{}(pkg.glob*)`", a.name, a.name, a.name)));
            return None;
        };
        if let Some(q) = arg.strip_prefix('@') {
            if !q.contains('.') {
                errs.push(diag(file, a.line, a.col, format!("pointcut `@{}` is not fully qualified: write `@pkg.{}`", q, q)));
                return None;
            }
            cut = Some(Pointcut::Annot(q.to_string()));
        } else {
            cut = Some(Pointcut::Glob(arg));
        }
    }
    let (Some(kind), Some(cut)) = (kind, cut) else {
        errs.push(diag(file, fd.line, fd.col, format!("`{}` in aspect `{}` has no @around, @before, @after, @afterReturning or @afterThrowing annotation", fd.name, aspect)));
        return None;
    };
    if kind != Kind::Around && fd.ret.is_some() {
        let why = if kind == Kind::AfterThrowing { "@afterThrowing observes; only @around may swallow a throw".to_string() } else { format!("@{:?} advice returns nothing; only @around may change the result", kind).to_lowercase().replace("@", "@") };
        errs.push(diag(file, fd.line, fd.col, why));
        return None;
    }
    if fd.params.is_empty() {
        errs.push(diag(file, fd.line, fd.col, format!("advice `{}` takes the join point as its first parameter: `jp: JoinPoint<R>`", fd.name)));
        return None;
    }
    // the advice may only throw what it declares (a throw inside its own try is its business)
    let mut body = fd.body.clone().unwrap_or(Block { stmts: vec![], line: fd.line });
    let mut thrown = Vec::new();
    collect_throws(&mut body, &mut thrown);
    for (n, line, col) in thrown {
        if !fd.throws.iter().any(|t| t.name == n || t.name == "Exception") {
            errs.push(diag(file, line, col, format!("advice `{}` throws {}, which it does not declare", fd.name, n)));
            return None;
        }
    }
    Some(Advice { aspect: aspect.to_string(), fd, kind, cut, order, seq, file: file.to_string() })
}

fn matches(ad: &Advice, pkg: &str, owner: Option<&str>, fd: &FnDecl) -> bool {
    match &ad.cut {
        Pointcut::Annot(q) => fd.annots.iter().any(|a| &a.name == q),
        Pointcut::Glob(g) => {
            let full = match owner {
                Some(o) => format!("{}.{}.{}", pkg, o, fd.name),
                None => format!("{}.{}", pkg, fd.name),
            };
            glob_match(g, &full)
        }
    }
}

fn ident(name: &str, line: u32, col: u32) -> Expr {
    Expr { kind: ExprKind::Ident(name.to_string()), line, col }
}

fn weave_fn(file: &str, pkg: &str, owner: Option<&str>, fd: FnDecl, all: &[Advice], errs: &mut Vec<Diag>, notes: &mut Vec<String>) -> Vec<FnDecl> {
    if fd.body.is_none() || fd.is_extern {
        return vec![fd];
    }
    let mut hits: Vec<&Advice> = all.iter().filter(|a| matches(a, pkg, owner, &fd)).collect();
    if hits.is_empty() {
        return vec![fd];
    }
    hits.sort_by_key(|a| (a.order, a.seq));
    let jp_name = match owner {
        Some(o) => format!("{}.{}", o, fd.name),
        None => fd.name.clone(),
    };
    let (line, col) = (fd.line, fd.col);
    let orig_name = format!("{}__orig", fd.name);
    let arounds: Vec<&Advice> = hits.iter().cloned().filter(|a| a.kind == Kind::Around).collect();
    let plain: Vec<&Advice> = {
        let order = |k: Kind| match k {
            Kind::Before => 0,
            Kind::AfterReturning => 1,
            Kind::AfterThrowing => 2,
            _ => 3,
        };
        let mut v: Vec<&Advice> = hits.iter().cloned().filter(|a| a.kind != Kind::Around).collect();
        v.sort_by_key(|a| order(a.kind));
        v
    };
    let nlayers = arounds.len() + if plain.is_empty() { 0 } else { 1 };
    let layer_name = |k: usize| if k == 0 { fd.name.clone() } else { format!("{}__w{}", fd.name, k) };
    let next_name = |k: usize| if k + 1 >= nlayers { orig_name.clone() } else { layer_name(k + 1) };

    let args: Vec<Expr> = fd.params.iter().map(|p| ident(&p.name, line, col)).collect();
    let call_of = |name: &str| -> Expr {
        let callee = match owner {
            None => ident(name, line, col),
            Some(o) => {
                let recv = if fd.is_static { ident(o, line, col) } else { ident("self", line, col) };
                Expr { kind: ExprKind::Field(Box::new(recv), name.to_string()), line, col }
            }
        };
        Expr { kind: ExprKind::Call(Box::new(callee), args.clone()), line, col }
    };
    let make = |name: String, body: Block, extra_throws: &[TypeExpr]| -> FnDecl {
        let mut f = fd.clone();
        f.name = name;
        f.annots = Vec::new();
        f.body = Some(body);
        for t in extra_throws {
            if !f.throws.iter().any(|x| x.name == t.name) {
                f.throws.push(t.clone());
            }
        }
        f
    };
    let mut orig = fd.clone();
    orig.name = orig_name.clone();
    orig.annots = Vec::new();
    let mut out_fns = Vec::new();
    let before_errs = errs.len();

    for (k, ad) in arounds.iter().enumerate() {
        let next = call_of(&next_name(k));
        match instantiate_around(ad, &fd, &jp_name, &next) {
            Ok(body) => out_fns.push(make(layer_name(k), body, &ad.fd.throws)),
            Err(m) => errs.push(diag(&ad.file, ad.fd.line, ad.fd.col, m)),
        }
    }
    if !plain.is_empty() {
        let k = arounds.len();
        let next = call_of(&next_name(k));
        match plain_layer(&plain, &fd, &jp_name, &next) {
            Ok(body) => {
                let th: Vec<TypeExpr> = plain.iter().flat_map(|a| a.fd.throws.clone()).collect();
                out_fns.push(make(layer_name(k), body, &th))
            }
            Err(m) => errs.push(diag(file, line, col, m)),
        }
    }
    if errs.len() > before_errs {
        return vec![fd];
    }
    let desc: Vec<String> = hits.iter().map(|a| format!("@{:?} {}.{}", a.kind, a.aspect, a.fd.name).replace("Around", "around").replace("AfterReturning", "afterReturning").replace("AfterThrowing", "afterThrowing").replace("Before", "before").replace("After", "after")).collect();
    notes.push(format!("woven: {} <- {}", jp_name, desc.join(", ")));
    let mut v = out_fns;
    v.push(orig);
    v
}

// ---------------------------------------------------------------- instantiation

struct Subst<'a> {
    jp: &'a str,
    jp_name: &'a str,
    params: &'a [Param],
    next: &'a Expr,
    tparam: Option<(&'a str, &'a TypeExpr)>,
    errs: Vec<String>,
}

impl<'a> Vis for Subst<'a> {
    fn ty(&mut self, t: &mut TypeExpr) {
        if let Some((r, target)) = self.tparam {
            if t.name == r && t.args.is_empty() {
                let mut n = target.clone();
                n.optional = n.optional || t.optional;
                *t = n;
                return;
            }
        }
        for a in &mut t.args {
            self.ty(a);
        }
    }

    fn expr(&mut self, e: &mut Expr) {
        let (line, col) = (e.line, e.col);
        match &mut e.kind {
            ExprKind::Call(callee, args) if args.is_empty() && matches!(&callee.kind, ExprKind::Field(b, n) if n == "proceed" && matches!(&b.kind, ExprKind::Ident(x) if x == self.jp)) => {
                *e = self.next.clone();
                e.line = line;
                e.col = col;
                return;
            }
            ExprKind::Field(b, n) if matches!(&b.kind, ExprKind::Ident(x) if x == self.jp) => {
                if n == "name" {
                    e.kind = ExprKind::Str(self.jp_name.as_bytes().to_vec());
                } else if let Some(i) = n.strip_prefix("arg").and_then(|d| d.parse::<usize>().ok()) {
                    match self.params.get(i) {
                        Some(p) => e.kind = ExprKind::Ident(p.name.clone()),
                        None => self.errs.push(format!("`{}.{}`: the function has {} parameter(s)", self.jp, n, self.params.len())),
                    }
                } else {
                    self.errs.push(format!("the join point has `name`, `argN` and `proceed()`, not `{}`", n));
                }
                return;
            }
            ExprKind::Ident(x) if x == self.jp => {
                self.errs.push(format!("`{}` can only be used as `{}.proceed()`, `{}.name` or `{}.argN`", self.jp, self.jp, self.jp, self.jp));
                return;
            }
            _ => {}
        }
        walk_expr(self, e);
    }
}

fn is_proceed(e: &Expr, jp: &str) -> bool {
    matches!(&e.kind, ExprKind::Call(c, a) if a.is_empty() && matches!(&c.kind, ExprKind::Field(b, n) if n == "proceed" && matches!(&b.kind, ExprKind::Ident(x) if x == jp)))
}

/// A target with no result: `let r = jp.proceed()` becomes a plain call and `return r` a bare `return`.
struct UnitFix<'a> {
    jp: &'a str,
    bound: Vec<String>,
}

impl<'a> Vis for UnitFix<'a> {
    fn stmt(&mut self, s: &mut Stmt) {
        match &mut s.kind {
            StmtKind::Let { name, init, .. } if is_proceed(init, self.jp) => {
                self.bound.push(name.clone());
                let e = init.clone();
                s.kind = StmtKind::Expr(e);
            }
            StmtKind::Return(Some(e)) if matches!(&e.kind, ExprKind::Ident(n) if self.bound.contains(n)) => s.kind = StmtKind::Return(None),
            StmtKind::Return(Some(e)) if is_proceed(e, self.jp) => {
                let (l, c) = (s.line, s.col);
                let call = Stmt { kind: StmtKind::Expr(e.clone()), line: l, col: c };
                let ret = Stmt { kind: StmtKind::Return(None), line: l, col: c };
                s.kind = StmtKind::Block(Block { stmts: vec![call, ret], line: l });
            }
            _ => {}
        }
        walk_stmt(self, s);
    }
}

struct Probe<'a> {
    jp: &'a str,
    found: bool,
}

impl<'a> Vis for Probe<'a> {
    fn expr(&mut self, e: &mut Expr) {
        if is_proceed(e, self.jp) {
            self.found = true;
        }
        walk_expr(self, e);
    }
}

struct Throws {
    out: Vec<(String, u32, u32)>,
}

impl Vis for Throws {
    fn stmt(&mut self, s: &mut Stmt) {
        match &s.kind {
            StmtKind::Throw(e) => {
                if let ExprKind::Call(c, _) = &e.kind {
                    if let ExprKind::Ident(n) = &c.kind {
                        self.out.push((n.clone(), s.line, s.col));
                    }
                }
            }
            StmtKind::Try { .. } => return,
            _ => {}
        }
        walk_stmt(self, s);
    }
}

fn collect_throws(b: &mut Block, out: &mut Vec<(String, u32, u32)>) {
    let mut t = Throws { out: Vec::new() };
    t.block(b);
    out.extend(t.out);
}

fn instantiate_around(ad: &Advice, target: &FnDecl, jp_name: &str, next: &Expr) -> Result<Block, String> {
    let fd = &ad.fd;
    let tparam = fd.tparams.first();
    // result type: the advice names R, or a concrete type that must be the target's
    match (&fd.ret, &target.ret) {
        (None, Some(t)) => return Err(format!("@around advice `{}` must return the join point's result type ({}): it has no result", fd.name, show(t))),
        (Some(r), t) => {
            let is_r = tparam.map(|(n, _)| *n == r.name).unwrap_or(false);
            if !is_r {
                let want = t.as_ref().map(show).unwrap_or_else(|| "no result".into());
                if show(r) != want {
                    return Err(format!("advice `{}` returns {} but `{}` returns {}", fd.name, show(r), target.name, want));
                }
            }
        }
        (None, None) => {}
    }
    if let Some((r, Some(b))) = tparam {
        let got = target.ret.as_ref().map(show).unwrap_or_else(|| "no result".into());
        if show(b) != got {
            return Err(format!("`{}` is bound to {} results ({}: {}) but `{}` returns {}", fd.name, show(b), r, show(b), target.name, got));
        }
    }
    let jp = fd.params[0].name.clone();
    let mut body = fd.body.clone().ok_or_else(|| format!("advice `{}` has no body", fd.name))?;
    if target.ret.is_none() {
        UnitFix { jp: &jp, bound: Vec::new() }.block(&mut body);
    }
    let mut sub = Subst { jp: &jp, jp_name, params: &target.params, next, tparam: tparam.and_then(|(n, _)| target.ret.as_ref().map(|t| (n.as_str(), t))), errs: Vec::new() };
    sub.block(&mut body);
    if let Some(m) = sub.errs.into_iter().next() {
        return Err(m);
    }
    // the advice body is its own scope, so its locals cannot clash with the target's parameters
    let line = body.line;
    Ok(Block { stmts: vec![Stmt { kind: StmtKind::Block(body), line, col: 1 }], line })
}

fn plain_layer(plain: &[&Advice], target: &FnDecl, jp_name: &str, next: &Expr) -> Result<Block, String> {
    let (line, col) = (target.line, target.col);
    let mk = |kind: StmtKind| Stmt { kind, line, col };
    let inst = |ad: &Advice, result: Option<&str>| -> Result<Stmt, String> {
        let fd = &ad.fd;
        let jp = fd.params[0].name.clone();
        let mut body = fd.body.clone().ok_or_else(|| format!("advice `{}` has no body", fd.name))?;
        let mut probe = Probe { jp: &jp, found: false };
        probe.block(&mut body.clone());
        if probe.found {
            return Err(format!("`{}` is {} advice: only @around may call proceed()", fd.name, format!("{:?}", ad.kind).to_lowercase()));
        }
        let dummy = ident("_", line, col);
        let mut sub = Subst { jp: &jp, jp_name, params: &target.params, next: &dummy, tparam: None, errs: Vec::new() };
        sub.block(&mut body);
        if let Some(m) = sub.errs.into_iter().next() {
            return Err(m);
        }
        let mut stmts = Vec::new();
        if let (Some(p), Some(r)) = (fd.params.get(1), result) {
            stmts.push(mk(StmtKind::Let { name: p.name.clone(), mutable: false, ty: None, init: ident(r, line, col) }));
        } else if fd.params.len() > 1 && ad.kind == Kind::AfterReturning {
            return Err(format!("`{}` takes the result, but `{}` has none", fd.name, target.name));
        }
        stmts.extend(body.stmts);
        Ok(mk(StmtKind::Block(Block { stmts, line })))
    };
    let of = |k: Kind| plain.iter().filter(|a| a.kind == k).cloned().collect::<Vec<_>>();
    let mut out = Vec::new();
    for a in of(Kind::Before) {
        out.push(inst(a, None)?);
    }
    let has_result = target.ret.is_some();
    let rname = "__r";
    let mut ok_path = Vec::new();
    if has_result {
        ok_path.push(mk(StmtKind::Let { name: rname.into(), mutable: false, ty: None, init: next.clone() }));
    } else {
        ok_path.push(mk(StmtKind::Expr(next.clone())));
    }
    for a in of(Kind::AfterReturning) {
        ok_path.push(inst(a, if has_result { Some(rname) } else { None })?);
    }
    for a in of(Kind::After) {
        ok_path.push(inst(a, None)?);
    }
    ok_path.push(mk(StmtKind::Return(if has_result { Some(ident(rname, line, col)) } else { None })));
    let watch = !of(Kind::AfterThrowing).is_empty() || !of(Kind::After).is_empty();
    if watch && !target.throws.is_empty() {
        let mut catches = Vec::new();
        for t in &target.throws {
            let mut cb = Vec::new();
            for a in of(Kind::AfterThrowing) {
                cb.push(inst(a, None)?);
            }
            for a in of(Kind::After) {
                cb.push(inst(a, None)?);
            }
            cb.push(mk(StmtKind::Throw(ident("__e", line, col))));
            catches.push(Catch { name: "__e".into(), ty: t.clone(), body: Block { stmts: cb, line }, line, col });
        }
        out.push(mk(StmtKind::Try { body: Block { stmts: ok_path, line }, catches }));
    } else {
        out.extend(ok_path);
    }
    Ok(Block { stmts: out, line })
}

// ---------------------------------------------------------------- tree walking

trait Vis {
    fn expr(&mut self, e: &mut Expr) {
        walk_expr(self, e)
    }
    fn ty(&mut self, _t: &mut TypeExpr) {}
    fn stmt(&mut self, s: &mut Stmt) {
        walk_stmt(self, s)
    }
    fn block(&mut self, b: &mut Block) {
        for s in &mut b.stmts {
            self.stmt(s);
        }
    }
}

fn walk_expr<V: Vis + ?Sized>(v: &mut V, e: &mut Expr) {
    match &mut e.kind {
        ExprKind::Int(_) | ExprKind::Float(_) | ExprKind::Str(_) | ExprKind::Char(_) | ExprKind::Bool(_) | ExprKind::Ident(_) => {}
        ExprKind::Field(a, _) | ExprKind::Unary(_, a) | ExprKind::Take(a) => v.expr(a),
        ExprKind::Call(c, args) => {
            v.expr(c);
            for a in args {
                v.expr(a);
            }
        }
        ExprKind::Index(a, b) | ExprKind::Binary(_, a, b) | ExprKind::Coalesce(a, b) => {
            v.expr(a);
            v.expr(b);
        }
        ExprKind::Slice(a, lo, hi) => {
            v.expr(a);
            if let Some(x) = lo {
                v.expr(x);
            }
            if let Some(x) = hi {
                v.expr(x);
            }
        }
        ExprKind::StructLit(t, fs) | ExprKind::New(t, fs) => {
            v.ty(t);
            for (_, x) in fs {
                v.expr(x);
            }
        }
        ExprKind::NewArray(t, n) => {
            v.ty(t);
            v.expr(n);
        }
        ExprKind::Cast(a, t) => {
            v.expr(a);
            v.ty(t);
        }
        ExprKind::Lambda(l) => {
            for p in &mut l.params {
                v.ty(&mut p.ty);
            }
            if let Some(r) = &mut l.ret {
                v.ty(r);
            }
            v.block(&mut l.body);
        }
        ExprKind::TypeArgs(a, ts) => {
            v.expr(a);
            for t in ts {
                v.ty(t);
            }
        }
        ExprKind::ArrayLit(xs) => {
            for x in xs {
                v.expr(x);
            }
        }
        ExprKind::Cond(a, b, c) => {
            v.expr(a);
            v.expr(b);
            v.expr(c);
        }
        ExprKind::TypeName(t) => v.ty(t),
    }
}

fn walk_stmt<V: Vis + ?Sized>(v: &mut V, s: &mut Stmt) {
    match &mut s.kind {
        StmtKind::Let { ty, init, .. } => {
            if let Some(t) = ty {
                v.ty(t);
            }
            v.expr(init);
        }
        StmtKind::Assign { target, value, .. } => {
            v.expr(target);
            v.expr(value);
        }
        StmtKind::Expr(e) | StmtKind::Throw(e) => v.expr(e),
        StmtKind::Return(e) => {
            if let Some(e) = e {
                v.expr(e);
            }
        }
        StmtKind::If { cond, then, els } => {
            v.expr(cond);
            v.block(then);
            if let Some(b) = els {
                v.block(b);
            }
        }
        StmtKind::While { cond, body } => {
            v.expr(cond);
            v.block(body);
        }
        StmtKind::For { iter, body, .. } => {
            v.expr(iter);
            v.block(body);
        }
        StmtKind::Loop(b) | StmtKind::Block(b) | StmtKind::Scope(b) | StmtKind::Region(b) | StmtKind::Secured(b, _) => v.block(b),
        StmtKind::Labeled(_, inner) => v.stmt(inner),
        StmtKind::Break | StmtKind::Continue | StmtKind::BreakTo(_) | StmtKind::ContinueTo(_) => {}
        StmtKind::Switch { subject, arms } => {
            v.expr(subject);
            for a in arms {
                for p in &mut a.pats {
                    if let PatKind::Lit(e) = &mut p.kind {
                        v.expr(e);
                    }
                }
                v.block(&mut a.body);
            }
        }
        StmtKind::Try { body, catches } => {
            v.block(body);
            for c in catches {
                v.ty(&mut c.ty);
                v.block(&mut c.body);
            }
        }
        StmtKind::Sync { targets, body } => {
            for (_, e) in targets {
                v.expr(e);
            }
            v.block(body);
        }
    }
}
