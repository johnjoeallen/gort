//! The static rules of `secured { }` and `heap { }` blocks (D21). Everything allocated in a block is given back (and for `secured` wiped) when
//! it is left, so no handle made inside may be kept by anything that outlives it. The rule is on the destination: inside a block, nothing outside it is given a handle (scalars and
//! `reveal(..)` copies excepted).
//!
//! Which objects are "outside" is found by unification: every variable stands for the whole object graph reachable from it, and assigning,
//! passing or storing one value into another merges the two graphs. A graph merged with anything from outside the block is outside. This is
//! coarse (a list that was given one outer object cannot be appended to afterwards) but has no aliasing holes.
//!
//! The end of the file decides which blocks can be left without dropping their objects one by one.
//!
//! Callees are covered by a summary per function: which of its parameters and result end up in one graph, which of those graphs it stores
//! handles into, and whether it does something that cannot be allowed at all.

use crate::ast::ArenaKind;
use crate::diag::Diag;
use crate::hir::*;
use crate::sema::{children, walk_stmts};
use std::collections::HashSet;

/// Does a value of type `t` hold a handle? Writing a value that does not can leak nothing but the value.
pub(crate) fn holds_handle(prog: &Program, t: &Ty) -> bool {
    fn go(prog: &Program, t: &Ty, seen: &mut Vec<usize>) -> bool {
        match t {
            Ty::Str | Ty::Ref(..) | Ty::Arr(..) | Ty::Exc => true,
            Ty::Opt(i) => go(prog, i, seen),
            Ty::Struct(s) | Ty::Obj(s) => {
                if seen.contains(s) {
                    return false;
                }
                seen.push(*s);
                prog.structs[*s].fields.iter().any(|f| go(prog, &f.ty, seen))
            }
            _ => false,
        }
    }
    go(prog, t, &mut Vec::new())
}

/// Can a field of type `t` of an exception be copied out of a secured block?
pub(crate) fn can_copy_out(prog: &Program, t: &Ty) -> bool {
    match t {
        Ty::Str => true,
        Ty::Arr(el, _) => !holds_handle(prog, el),
        Ty::Opt(i) => can_copy_out(prog, i),
        t => !holds_handle(prog, t),
    }
}

/// Does a value of type `t` refer to an object that can be changed (and so given a handle)? A String cannot.
fn is_mutable_graph(prog: &Program, t: &Ty) -> bool {
    match t {
        Ty::Str => false,
        Ty::Opt(i) => is_mutable_graph(prog, i),
        _ => holds_handle(prog, t),
    }
}

/// The graph of everything that is outside: globals, and in a block the variables declared before it.
const OUTER: usize = 0;

/// What a caller needs to know. The items are the receiver, then the parameters, then the result.
#[derive(Clone, PartialEq, Default)]
pub(crate) struct Summary {
    /// per item: the graph it belongs to (`OUTER`, or a number shared by the items in one graph)
    class: Vec<usize>,
    /// per item: a handle is stored into its graph
    written: Vec<bool>,
    /// why the function cannot be called in a secured block at all
    bad: Option<String>,
}

struct Scan<'a> {
    prog: &'a Program,
    f: &'a FnInfo,
    sums: &'a [Summary],
    parent: Vec<usize>,
    /// graph node of each variable
    vars: Vec<usize>,
    this: usize,
    result: usize,
    /// (node stored into, line, what was done)
    writes: Vec<(usize, u32, String)>,
    bad: Option<(u32, String)>,
}

/// Where a store goes: into a variable's own storage, or into an object.
enum Dest {
    Var(VarId),
    Object(usize),
}

impl<'a> Scan<'a> {
    /// `outer(v)` says which variables belong to the outside.
    fn new(prog: &'a Program, f: &'a FnInfo, sums: &'a [Summary], outer: impl Fn(VarId) -> bool) -> Scan<'a> {
        let n = f.vars.len();
        // node 0 is OUTER, 1 is self, 2 the result, then one per variable
        let mut s = Scan { prog, f, sums, parent: (0..n + 3).collect(), vars: (3..n + 3).collect(), this: 1, result: 2, writes: Vec::new(), bad: None };
        for v in 0..n {
            if outer(v) {
                s.unify(s.vars[v], OUTER);
            }
        }
        s
    }
    fn fresh(&mut self) -> usize {
        self.parent.push(self.parent.len());
        self.parent.len() - 1
    }
    fn find(&mut self, mut x: usize) -> usize {
        while self.parent[x] != x {
            self.parent[x] = self.parent[self.parent[x]];
            x = self.parent[x];
        }
        x
    }
    /// the smaller root wins, so OUTER stays the root of its graph
    fn unify(&mut self, a: usize, b: usize) {
        let (a, b) = (self.find(a), self.find(b));
        if a != b {
            self.parent[a.max(b)] = a.min(b);
        }
    }
    fn join(&mut self, a: Option<usize>, b: Option<usize>) -> Option<usize> {
        match (a, b) {
            (Some(a), Some(b)) => {
                self.unify(a, b);
                Some(a)
            }
            (a, b) => a.or(b),
        }
    }
    fn cannot(&mut self, line: u32, why: impl Into<String>) {
        if self.bad.is_none() {
            self.bad = Some((line, why.into()));
        }
    }

    /// Walks `e` (recording the stores and calls in it) and gives the graph its value refers to, if it can be changed.
    fn expr(&mut self, e: &'a TExpr) -> Option<usize> {
        let line = e.line;
        let node = match &e.kind {
            EK::Var(v) | EK::ObjRef(v) | EK::ObjPlace(v) => Some(self.vars[*v]),
            EK::SelfPlace => Some(self.this),
            EK::Global(_) => Some(OUTER),
            EK::Field(b, _) | EK::Len(b) => self.expr(b),
            EK::Deref(b) | EK::Unwrap(b) | EK::Borrow(b) | EK::BoxVal(b) | EK::Some(b) => self.expr(b),
            EK::Index(a, i) => {
                let n = self.expr(a);
                self.expr(i);
                n
            }
            EK::Slice(a, lo, hi) => {
                let n = self.expr(a);
                for x in [lo, hi].into_iter().flatten() {
                    self.expr(x);
                }
                n
            }
            EK::Take(p) => {
                let n = self.expr(p);
                self.store_into(p, line, "takes a handle out of it (which stores an empty one in its place)");
                n
            }
            EK::NewObj(sid, fs) | EK::StructLit(sid, fs) => {
                let n = self.fresh();
                for (_, x) in fs {
                    let v = self.expr(x);
                    self.join(Some(n), v);
                }
                self.cleanup(*sid, n, line);
                Some(n)
            }
            EK::ArrLit(_, items) => {
                let n = self.fresh();
                for x in items {
                    let v = self.expr(x);
                    self.join(Some(n), v);
                }
                Some(n)
            }
            EK::Json(sid, b, l) => {
                self.expr(b);
                if let Some(l) = l {
                    self.expr(l);
                }
                let n = self.fresh();
                self.cleanup(*sid, n, line);
                Some(n)
            }
            EK::Call(f, args) => self.call(*f, None, args, line),
            EK::Method(f, r, args) => self.call(*f, Some(r), args, line),
            EK::CallInd(..) => {
                for c in children(e) {
                    self.expr(c);
                }
                self.cannot(line, "calls a function value, whose target is unknown");
                Some(OUTER)
            }
            EK::Lambda(_, caps) => {
                for c in caps {
                    self.expr(c);
                }
                None
            }
            EK::RtCall(name, args) => self.rt_call(name, args, line),
            EK::Cond(c, a, b) => {
                self.expr(c);
                let (a, b) = (self.expr(a), self.expr(b));
                self.join(a, b)
            }
            EK::Coalesce(a, b) => {
                let (a, b) = (self.expr(a), self.expr(b));
                self.join(a, b)
            }
            _ => {
                for c in children(e) {
                    self.expr(c);
                }
                None
            }
        };
        // a value that cannot be changed through links nothing together (a place is still walked to by `dest`)
        if is_mutable_graph(self.prog, &e.ty) {
            node.or_else(|| Some(self.fresh()))
        } else if matches!(e.kind, EK::Var(_) | EK::ObjRef(_) | EK::ObjPlace(_) | EK::SelfPlace | EK::Global(_) | EK::Field(..) | EK::Index(..)) {
            node
        } else {
            None
        }
    }

    /// `expr` for a value being stored or passed on: only a changeable object links graphs.
    fn value(&mut self, e: &'a TExpr) -> Option<usize> {
        let n = self.expr(e);
        if is_mutable_graph(self.prog, &e.ty) {
            n
        } else {
            None
        }
    }

    fn cleanup(&mut self, sid: usize, obj: usize, line: u32) {
        if let Some(c) = self.prog.structs[sid].cleanup {
            self.apply(c, Some(obj), &[], line);
        }
    }

    fn rt_call(&mut self, name: &str, args: &'a [TExpr], line: u32) -> Option<usize> {
        if name == "reveal" {
            self.expr(&args[0]);
            return Some(OUTER);
        }
        let ns: Vec<Option<usize>> = args.iter().map(|a| self.value(a)).collect();
        match name {
            "appendOne" | "appendArr" | "grow" | "moveWithin" | "copyFrom" | "arrRemove" => {
                let what = match name {
                    "appendOne" | "appendArr" => "appends to it",
                    "grow" => "grows it",
                    "arrRemove" => "removes from it",
                    _ => "copies into it",
                };
                self.store_into(&args[0], line, what);
                // the element goes into the array (`appendArr` of plain elements links nothing)
                if name == "appendOne" && args.len() == 2 {
                    let a = self.expr(&args[0]);
                    self.join(a, ns[1]);
                }
                None
            }
            // a shallow copy shares its elements with the original
            "copyArrH" => ns[0],
            "min" | "max" => None,
            _ => None,
        }
    }

    fn call(&mut self, f: FnId, recv: Option<&'a TExpr>, args: &'a [TExpr], line: u32) -> Option<usize> {
        let r = recv.map(|r| self.expr(r));
        let ns: Vec<Option<usize>> = args.iter().map(|a| self.value(a)).collect();
        if self.prog.fns[f].is_extern {
            return self.extern_call(f, r.flatten(), &ns, line);
        }
        self.apply(f, r.flatten(), &ns, line)
    }

    /// C is trusted to keep nothing it is lent (D21 rule 5): a String, an array of plain values, its own receiver. A parameter through which a
    /// C function is expected to keep what it is given is refused.
    fn extern_call(&mut self, f: FnId, recv: Option<usize>, args: &[Option<usize>], line: u32) -> Option<usize> {
        let fi = &self.prog.fns[f];
        // a method of a generic `extern` type is a container's: what it is handed, it keeps
        let container = fi.owner.map_or(false, |o| self.prog.instances.iter().any(|i| i.sid == o && i.is_extern));
        for t in &fi.param_tys {
            let kept = match t {
                Ty::Str => container,
                Ty::Arr(el, _) => container || holds_handle(self.prog, el),
                t => holds_handle(self.prog, t) || matches!(t, Ty::Fn(..)),
            };
            if kept {
                let why = format!("calls the C function `{}`, which may keep its {} argument", fi.name, self.prog.type_name(t));
                self.cannot(line, why);
            }
        }
        match &fi.ret {
            // an array that C gives back is one of its arguments, or a new copy
            Ty::Arr(..) => {
                let mut n = self.fresh();
                for a in args.iter().copied().chain([recv]).flatten() {
                    self.unify(n, a);
                    n = a;
                }
                Some(n)
            }
            // any other object may be one C already had
            t if is_mutable_graph(self.prog, t) => Some(OUTER),
            _ => None,
        }
    }

    /// Applies the summary of a Gort function to the graphs of the actual arguments.
    fn apply(&mut self, f: FnId, recv: Option<usize>, args: &[Option<usize>], line: u32) -> Option<usize> {
        let sums = self.sums;
        let sum = &sums[f];
        let name = &self.prog.fns[f].name;
        if let Some(why) = &sum.bad {
            // keep the first few steps of the chain, which is enough to find it
            let why = if why.matches("calls `").count() < 4 { why.clone() } else { "calls something that cannot be called here".to_string() };
            self.cannot(line, format!("calls `{}`, which {}", name, why));
        }
        if sum.class.is_empty() {
            return None;
        }
        let ret = sum.class.len() - 1;
        let mut of_class: std::collections::HashMap<usize, usize> = std::collections::HashMap::new();
        of_class.insert(OUTER, OUTER);
        let actual: Vec<Option<usize>> = std::iter::once(recv).chain(args.iter().copied()).chain(std::iter::repeat(None)).take(ret).collect();
        let mut result = None;
        for (i, class) in sum.class.iter().enumerate() {
            let a = if i == ret { None } else { actual[i] };
            let n = match (of_class.get(class).copied(), a) {
                (Some(n), Some(a)) => {
                    self.unify(n, a);
                    n
                }
                (Some(n), None) => n,
                (None, a) => {
                    let n = a.unwrap_or_else(|| self.fresh());
                    of_class.insert(*class, n);
                    n
                }
            };
            if sum.written[i] && (a.is_some() || i == ret) {
                self.writes.push((n, line, format!("calls `{}`, which stores a handle into what it is given", name)));
            }
            if i == ret {
                result = Some(n);
            }
        }
        if is_mutable_graph(self.prog, &self.prog.fns[f].ret) {
            result
        } else {
            None
        }
    }

    fn dest(&mut self, place: &'a TExpr) -> Dest {
        match &place.kind {
            EK::Var(v) | EK::ObjRef(v) | EK::ObjPlace(v) => Dest::Var(*v),
            EK::SelfPlace => Dest::Object(self.this),
            // a field of a struct value is part of whatever holds the value; a handle is followed by `Deref`
            EK::Field(b, _) | EK::Unwrap(b) => self.dest(b),
            EK::Deref(h) | EK::Index(h, _) => Dest::Object(self.expr(h).unwrap_or(OUTER)),
            _ => Dest::Object(OUTER),
        }
    }

    /// The object at `place` (an array, or the holder of a taken field) is changed.
    fn store_into(&mut self, place: &'a TExpr, line: u32, what: &str) {
        let n = if matches!(place.ty, Ty::Arr(..)) {
            // the array itself, wherever its handle is kept
            self.expr(place).unwrap_or(OUTER)
        } else {
            match self.dest(place) {
                Dest::Var(v) => self.vars[v],
                Dest::Object(n) => n,
            }
        };
        self.writes.push((n, line, what.to_string()));
    }

    /// `place = val` for a place that holds a handle.
    fn assign(&mut self, place: &'a TExpr, val: &'a TExpr, line: u32, inner: &dyn Fn(VarId) -> bool) {
        let v = self.value(val);
        // a copy made to be taken out, or a literal (which is permanent), may be stored anywhere
        let free = matches!(&val.kind, EK::RtCall("reveal", _) | EK::StrLit(_));
        match self.dest(place) {
            Dest::Var(x) => {
                if !inner(x) && !free {
                    let what = format!("assigns a handle to `{}`, which is declared outside it", self.f.vars[x].name);
                    self.writes.push((OUTER, line, what));
                }
                let xn = self.vars[x];
                if inner(x) {
                    self.join(Some(xn), v);
                }
            }
            Dest::Object(n) => {
                if !free {
                    self.writes.push((n, line, "stores a handle into an object from outside it".to_string()));
                    self.join(Some(n), v);
                }
            }
        }
    }

    fn block(&mut self, b: &'a TBlock, inner: &dyn Fn(VarId) -> bool) {
        for s in &b.stmts {
            self.stmt(s, inner);
        }
    }

    fn stmt(&mut self, s: &'a TStmt, inner: &dyn Fn(VarId) -> bool) {
        let line = s.line;
        match &s.kind {
            TS::Let(id, init) => {
                let v = self.value(init);
                let n = self.vars[*id];
                self.join(Some(n), v);
            }
            TS::LetObj(id, sid, fs) => {
                let n = self.vars[*id];
                for (_, x) in fs {
                    let v = self.value(x);
                    self.join(Some(n), v);
                }
                self.cleanup(*sid, n, line);
            }
            TS::Assign(l, r) => {
                if holds_handle(self.prog, &l.ty) {
                    self.assign(l, r, line, inner);
                } else {
                    self.expr(l);
                    self.expr(r);
                }
            }
            TS::AssignOp(_, l, r) => {
                self.expr(l);
                self.expr(r);
            }
            TS::Expr(e) => {
                self.expr(e);
            }
            TS::SetGlobal(_, e) => {
                let v = self.value(e);
                self.join(Some(OUTER), v);
                self.writes.push((OUTER, line, "stores a handle into a global".to_string()));
            }
            TS::Throw(_, fs) => {
                for (_, x) in fs {
                    self.expr(x);
                }
            }
            TS::Return(Some(e)) => {
                let v = self.value(e);
                let r = self.result;
                self.join(Some(r), v);
            }
            TS::If(c, t, e) => {
                self.expr(c);
                self.block(t, inner);
                if let Some(e) = e {
                    self.block(e, inner);
                }
            }
            TS::While(c, b) => {
                self.expr(c);
                self.block(b, inner);
            }
            TS::Loop(b) | TS::Block(b) | TS::Scope(b) | TS::Region(b) | TS::Secured(b, _) => self.block(b, inner),
            TS::Sync(ts, b) => {
                for (_, t) in ts {
                    self.expr(t);
                }
                self.block(b, inner);
            }
            TS::Labeled(i) => self.stmt(i, inner),
            TS::Try(b, cs) => {
                self.block(b, inner);
                for c in cs {
                    // what an exception holds came from wherever it was thrown
                    let n = self.vars[c.var];
                    self.unify(n, OUTER);
                    self.block(&c.body, inner);
                }
            }
            TS::Return(None) | TS::Rethrow(_) | TS::Break | TS::Continue | TS::BreakL(..) => {}
        }
    }

    /// The first store whose destination turned out to be outside.
    fn outer_write(&mut self) -> Option<(u32, String)> {
        let writes = std::mem::take(&mut self.writes);
        writes.into_iter().find(|(n, _, _)| self.find(*n) == OUTER).map(|(_, l, w)| (l, w))
    }
}

fn summarise(prog: &Program, fid: FnId, sums: &[Summary]) -> Summary {
    let f = &prog.fns[fid];
    let Some(body) = &f.body else { return Summary::default() };
    let mut s = Scan::new(prog, f, sums, |_| false);
    // a callee's own locals and parameters are its to assign
    s.block(body, &|_| true);
    let mut items = vec![s.this];
    items.extend(f.params.iter().map(|p| s.vars[*p]));
    items.push(s.result);
    let written_roots: Vec<usize> = {
        let w: Vec<usize> = s.writes.iter().map(|w| w.0).collect();
        w.into_iter().map(|n| s.find(n)).collect()
    };
    let mut numbers: Vec<usize> = vec![OUTER];
    let (mut class, mut written) = (Vec::new(), Vec::new());
    for n in items {
        let r = s.find(n);
        let k = numbers.iter().position(|x| *x == r).unwrap_or_else(|| {
            numbers.push(r);
            numbers.len() - 1
        });
        class.push(k);
        written.push(written_roots.contains(&r));
    }
    let bad = s.outer_write().map(|(_, w)| w).or(s.bad.map(|(_, w)| w));
    Summary { class, written, bad }
}

/// Every variable a block declares, nested blocks included.
fn declared_in(b: &TBlock) -> HashSet<VarId> {
    let mut v = HashSet::new();
    walk_stmts(b, &mut |s| match &s.kind {
        TS::Let(id, _) | TS::LetObj(id, _, _) => {
            v.insert(*id);
        }
        TS::Try(_, cs) => v.extend(cs.iter().map(|c| c.var)),
        _ => {}
    });
    v
}

// ---- data that leaves on an exception ----
//
// A String or array made inside a block and passed to an exception that gets out is copied past the wipe. That is allowed, but it is an exit
// for secrets with no `reveal` to search for, so it is warned about. Only a place rooted in something from before the block is known not to be
// from the arena (nothing made inside can have been stored there); everything else counts as made inside.

/// Where a thrown value may come from.
#[derive(Clone, PartialEq, Default)]
struct Origin {
    /// made in the running function (or in something it called)
    fresh: bool,
    /// reached from these items of the caller: 0 the receiver, then the parameters
    items: std::collections::BTreeSet<usize>,
}

impl Origin {
    fn add(&mut self, o: &Origin) {
        self.fresh |= o.fresh;
        self.items.extend(o.items.iter().copied());
    }
}

/// A field of an exception that leaves the function still thrown, with data in it.
#[derive(Clone, PartialEq)]
struct Leak {
    exc: usize,
    field: usize,
    from: Origin,
    line: u32,
    /// the callee that throws it, when it is not thrown here
    via: Option<FnId>,
}

struct Leaks<'a> {
    prog: &'a Program,
    f: &'a FnInfo,
    sums: &'a [Vec<Leak>],
    /// the origin of what is reached from a variable
    origin: &'a dyn Fn(Option<VarId>) -> Origin,
    /// the catch lists around the statement being walked
    catching: Vec<Vec<usize>>,
    out: Vec<Leak>,
}

impl<'a> Leaks<'a> {
    /// `None` stands for `self`.
    fn value(&self, e: &TExpr) -> Origin {
        match &e.kind {
            EK::Var(v) | EK::ObjRef(v) | EK::ObjPlace(v) => (self.origin)(Some(*v)),
            EK::SelfPlace => (self.origin)(None),
            EK::Field(b, _) | EK::Deref(b) | EK::Unwrap(b) | EK::Borrow(b) | EK::Some(b) | EK::Index(b, _) | EK::Slice(b, _, _) | EK::Take(b) => self.value(b),
            EK::Cond(_, a, b) | EK::Coalesce(a, b) => {
                let mut o = self.value(a);
                o.add(&self.value(b));
                o
            }
            // permanent, a global, or a copy the program asked for
            EK::StrLit(_) | EK::Global(_) | EK::Null | EK::RtCall("reveal", _) => Origin::default(),
            _ => Origin { fresh: true, ..Origin::default() },
        }
    }

    /// The exception a catch variable holds, `None` for `Exception`.
    fn f_exc(&self, var: VarId) -> Option<usize> {
        match self.f.vars[var].ty {
            Ty::Ref(s, _) => Some(s),
            _ => None,
        }
    }

    fn throw(&mut self, exc: usize, field: usize, from: Origin, line: u32, via: Option<FnId>) {
        let caught = self.catching.iter().any(|l| l.contains(&ANY_EXC) || l.contains(&exc));
        if !caught && from != Origin::default() {
            self.out.push(Leak { exc, field, from, line, via });
        }
    }

    fn expr(&mut self, e: &TExpr) {
        for c in children(e) {
            self.expr(c);
        }
        let (f, recv, args) = match &e.kind {
            EK::Call(f, args) => (*f, None, args),
            EK::Method(f, r, args) => (*f, Some(&**r), args),
            _ => return,
        };
        let sums = self.sums;
        for l in &sums[f] {
            let mut from = Origin { fresh: l.from.fresh, ..Origin::default() };
            for i in &l.from.items {
                let actual = if *i == 0 { recv } else { args.get(*i - 1) };
                if let Some(a) = actual {
                    from.add(&self.value(a));
                }
            }
            self.throw(l.exc, l.field, from, e.line, Some(f));
        }
    }

    fn block(&mut self, b: &TBlock) {
        for s in &b.stmts {
            self.stmt(s);
        }
    }

    fn stmt(&mut self, s: &TStmt) {
        match &s.kind {
            TS::Let(_, e) | TS::SetGlobal(_, e) | TS::Expr(e) | TS::Return(Some(e)) => self.expr(e),
            TS::LetObj(_, _, fs) => fs.iter().for_each(|(_, x)| self.expr(x)),
            TS::Assign(l, r) | TS::AssignOp(_, l, r) => {
                self.expr(l);
                self.expr(r);
            }
            TS::Throw(sid, fs) => {
                for (i, x) in fs {
                    self.expr(x);
                    if holds_handle(self.prog, &x.ty) {
                        let from = self.value(x);
                        self.throw(*sid, *i, from, s.line, None);
                    }
                }
            }
            TS::Rethrow(var) => {
                // what a caught exception holds is not followed: all of it counts as made here
                let from = (self.origin)(Some(*var));
                for (sid, st) in self.prog.structs.iter().enumerate() {
                    let this = match &self.f_exc(*var) {
                        Some(c) => *c == sid,
                        None => st.is_exception,
                    };
                    if !this {
                        continue;
                    }
                    for (i, fd) in st.fields.iter().enumerate() {
                        if holds_handle(self.prog, &fd.ty) {
                            self.throw(sid, i, from.clone(), s.line, None);
                        }
                    }
                }
            }
            TS::If(c, t, e) => {
                self.expr(c);
                self.block(t);
                if let Some(e) = e {
                    self.block(e);
                }
            }
            TS::While(c, b) => {
                self.expr(c);
                self.block(b);
            }
            TS::Loop(b) | TS::Block(b) | TS::Scope(b) | TS::Region(b) | TS::Secured(b, _) => self.block(b),
            TS::Sync(ts, b) => {
                for (_, t) in ts {
                    self.expr(t);
                }
                self.block(b);
            }
            TS::Labeled(i) => self.stmt(i),
            TS::Try(b, cs) => {
                self.catching.push(cs.iter().map(|c| c.exc).collect());
                self.block(b);
                self.catching.pop();
                for c in cs {
                    self.block(&c.body);
                }
            }
            TS::Return(None) | TS::Break | TS::Continue | TS::BreakL(..) => {}
        }
    }
}

/// What leaves function `fid` on an exception, in terms of its caller's values.
fn leaks_of(prog: &Program, fid: FnId, sums: &[Vec<Leak>]) -> Vec<Leak> {
    let f = &prog.fns[fid];
    let Some(body) = &f.body else { return Vec::new() };
    // a parameter that is assigned no longer stands for what the caller passed
    let mut assigned = HashSet::new();
    walk_stmts(body, &mut |s| {
        if let TS::Assign(l, _) = &s.kind {
            if let EK::Var(v) = l.kind {
                assigned.insert(v);
            }
        }
    });
    let origin = |v: Option<VarId>| {
        let item = match v {
            None => Some(0),
            Some(v) => f.params.iter().position(|p| *p == v).filter(|_| !assigned.contains(&v)).map(|i| i + 1),
        };
        match item {
            Some(i) => Origin { fresh: false, items: [i].into() },
            None => Origin { fresh: true, ..Origin::default() },
        }
    };
    let mut l = Leaks { prog, f, sums, origin: &origin, catching: Vec::new(), out: Vec::new() };
    l.block(body);
    merge(l.out)
}

/// One entry per exception field, so that the fixpoint over a recursion ends.
fn merge(all: Vec<Leak>) -> Vec<Leak> {
    let mut out: Vec<Leak> = Vec::new();
    for l in all {
        match out.iter_mut().find(|o| o.exc == l.exc && o.field == l.field) {
            Some(o) => o.from.add(&l.from),
            None => out.push(l),
        }
    }
    out
}

fn warn_leaks(prog: &Program, blocks: &[(FnId, TBlock, u32, ArenaKind)]) -> Vec<Diag> {
    let mut sums: Vec<Vec<Leak>> = vec![Vec::new(); prog.fns.len()];
    for _ in 0..4 * prog.fns.len() + 4 {
        let mut changed = false;
        for fid in 0..prog.fns.len() {
            let n = leaks_of(prog, fid, &sums);
            if n != sums[fid] {
                sums[fid] = n;
                changed = true;
            }
        }
        if !changed {
            break;
        }
    }
    let mut out: Vec<Diag> = Vec::new();
    // only a `secured` block wipes: what a `heap` block lets out is no secret
    for (fid, body, _, _) in blocks.iter().filter(|b| b.3 == ArenaKind::Secured) {
        let f = &prog.fns[*fid];
        let inside = declared_in(body);
        let origin = |v: Option<VarId>| Origin { fresh: v.is_some_and(|v| inside.contains(&v)), ..Origin::default() };
        let mut l = Leaks { prog, f, sums: &sums, origin: &origin, catching: Vec::new(), out: Vec::new() };
        l.block(body);
        for k in l.out {
            // items are the caller's values, already resolved: only what was made inside is left to report
            if !k.from.fresh {
                continue;
            }
            let s = &prog.structs[k.exc];
            let via = k.via.map_or(String::new(), |c| format!(" through `{}`", prog.fns[c].name));
            let msg = format!(
                "`{}.{}` carries data out of a secured block{}: it is copied before the wipe and survives it (write `reveal(..)` if that is intended)",
                s.name, s.fields[k.field].name, via
            );
            // a nested block is seen from each block around it
            if !out.iter().any(|d| d.line == k.line && d.file == f.file && d.msg == msg) {
                out.push(Diag { file: f.file.clone(), line: k.line, col: 1, msg });
            }
        }
    }
    out
}

// ---- blocks that need no teardown ----
//
// When every handle a block can come by was made in its own arena (or is a literal, which is permanent), and dropping one does nothing but
// drop, the drops at the end of the block are wasted work: the arena goes as a whole. This is decided per block, not per object, because the
// graphs above do not follow Strings.

/// Does running these statements possibly bring in a handle from outside the arena, or make something whose drop matters? `own` says which
/// variables are the block's own; `block` is set for the statements of the block itself, not for those of a callee or a nested block.
fn imports(prog: &Program, f: &FnInfo, stmts: &[TStmt], own: &dyn Fn(VarId) -> bool, block: bool, fns: &[bool]) -> bool {
    stmts.iter().any(|s| stmt_imports(prog, f, s, own, block, fns))
}

/// Does dropping an object of this struct do more than drop: a `cleanup()` (its own, or of a value inside it), or a region's count?
fn matters(prog: &Program, sid: usize) -> bool {
    let s = &prog.structs[sid];
    let inline = |t: &Ty| match t {
        Ty::Struct(n) => *n != sid && matters(prog, *n),
        Ty::Opt(i) => matches!(&**i, Ty::Struct(n) if *n != sid && matters(prog, *n)),
        _ => false,
    };
    s.cleanup.is_some() || s.region || s.fields.iter().any(|f| inline(&f.ty))
}

fn stmt_imports(prog: &Program, f: &FnInfo, s: &TStmt, own: &dyn Fn(VarId) -> bool, block: bool, fns: &[bool]) -> bool {
    let e = |x: &TExpr| expr_imports(prog, f, x, own, block, fns);
    let b = |x: &TBlock| imports(prog, f, &x.stmts, own, block, fns);
    match &s.kind {
        TS::Let(_, x) | TS::Expr(x) | TS::Return(Some(x)) => e(x),
        TS::LetObj(_, sid, fs) => matters(prog, *sid) || fs.iter().any(|(_, x)| e(x)),
        TS::Assign(l, r) | TS::AssignOp(_, l, r) => e(l) || e(r),
        TS::SetGlobal(..) | TS::Region(_) => true,
        TS::Throw(sid, fs) => matters(prog, *sid) || fs.iter().any(|(_, x)| e(x)),
        TS::Rethrow(v) => !own(*v),
        TS::If(c, t, el) => e(c) || b(t) || el.as_ref().is_some_and(|x| b(x)),
        TS::While(c, body) => e(c) || b(body),
        TS::Loop(x) | TS::Block(x) | TS::Scope(x) => b(x),
        // a nested arena's `reveal` copies into this one, not outside it
        TS::Secured(x, _) => imports(prog, f, &x.stmts, own, false, fns),
        TS::Sync(ts, body) => ts.iter().any(|(_, t)| e(t)) || b(body),
        TS::Labeled(i) => stmt_imports(prog, f, i, own, block, fns),
        TS::Try(body, cs) => b(body) || cs.iter().any(|c| b(&c.body)),
        TS::Return(None) | TS::Break | TS::Continue | TS::BreakL(..) => false,
    }
}

fn expr_imports(prog: &Program, f: &FnInfo, x: &TExpr, own: &dyn Fn(VarId) -> bool, block: bool, fns: &[bool]) -> bool {
    let here = match &x.kind {
        EK::Var(v) | EK::ObjRef(v) | EK::ObjPlace(v) => !own(*v) && holds_handle(prog, &f.vars[*v].ty),
        EK::SelfPlace => block,
        EK::Global(_) => holds_handle(prog, &x.ty),
        EK::RtCall(name, _) => block && *name == "reveal",
        EK::NewObj(sid, _) | EK::StructLit(sid, _) | EK::Json(sid, _, _) => matters(prog, *sid),
        EK::Call(c, _) | EK::Method(c, _, _) => {
            let callee = &prog.fns[*c];
            // an array that C gives back is an argument or a new copy; any other handle may be one C already had
            if callee.is_extern { !matches!(callee.ret, Ty::Arr(..)) && holds_handle(prog, &callee.ret) } else { fns[*c] }
        }
        EK::CallInd(..) | EK::Lambda(..) => true,
        _ => false,
    };
    here || children(x).into_iter().any(|c| expr_imports(prog, f, c, own, block, fns))
}

/// Per function: does calling it from a block possibly spoil the block's claim to be self-contained?
pub(crate) fn importing_fns(prog: &Program) -> Vec<bool> {
    let mut fns = vec![false; prog.fns.len()];
    loop {
        let mut changed = false;
        for (i, f) in prog.fns.iter().enumerate() {
            if fns[i] {
                continue;
            }
            if f.body.as_ref().is_some_and(|b| imports(prog, f, &b.stmts, &|_| true, false, &fns)) {
                fns[i] = true;
                changed = true;
            }
        }
        if !changed {
            return fns;
        }
    }
}

/// Can the drops at the end of this block (in function `f`) be left out?
pub(crate) fn is_self_contained(prog: &Program, f: &FnInfo, body: &TBlock, fns: &[bool]) -> bool {
    let inside = declared_in(body);
    !imports(prog, f, &body.stmts, &|v| inside.contains(&v), true, fns)
}

/// What each function does with the graphs it is given.
pub(crate) fn summaries(prog: &Program) -> Vec<Summary> {
    // the summaries only grow (graphs merge, stores are added), so this settles
    let mut sums = vec![Summary::default(); prog.fns.len()];
    for _ in 0..4 * prog.fns.len() + 4 {
        let mut changed = false;
        for fid in 0..prog.fns.len() {
            let mut n = summarise(prog, fid, &sums);
            // the chain in the message would grow for ever round a recursion: keep the first reason found
            if sums[fid].bad.is_some() {
                n.bad = sums[fid].bad.clone();
            }
            if n != sums[fid] {
                sums[fid] = n;
                changed = true;
            }
        }
        if !changed {
            break;
        }
    }
    sums
}

/// Is everything one iteration of this loop allocates dead when the next begins? Then a `stack` arena can be rewound there, which frees it
/// without having to know the order of the drops. True when the condition and body keep no handle outside the body: the rule of an arena block,
/// applied to one iteration. An exception or `return` that leaves the loop just leaves it, without rewinding.
pub(crate) fn iteration_keeps_nothing(prog: &Program, f: &FnInfo, sums: &[Summary], cond: Option<&TExpr>, body: &TBlock) -> bool {
    let inside = declared_in(body);
    let is_inner = |v: VarId| inside.contains(&v);
    let mut s = Scan::new(prog, f, sums, |v| !is_inner(v));
    s.unify(s.this, OUTER);
    if let Some(c) = cond {
        s.expr(c);
    }
    s.block(body, &is_inner);
    s.outer_write().is_none() && s.bad.is_none()
}

/// The errors of the program's secured blocks, and the warnings.
pub(crate) fn check(prog: &Program) -> (Vec<Diag>, Vec<Diag>) {
    let mut blocks: Vec<(FnId, TBlock, u32, ArenaKind)> = Vec::new();
    for (fid, f) in prog.fns.iter().enumerate() {
        if let Some(b) = &f.body {
            walk_stmts(b, &mut |s| {
                if let TS::Secured(inner, kind) = &s.kind {
                    blocks.push((fid, inner.clone(), s.line, *kind));
                }
            });
        }
    }
    if blocks.is_empty() {
        return (Vec::new(), Vec::new());
    }
    let sums = summaries(prog);
    let mut out = Vec::new();
    for (fid, body, line, kind) in blocks.iter().map(|(f, b, l, k)| (*f, b, *l, *k)) {
        let kw = kind.kw();
        let f = &prog.fns[fid];
        let inside = declared_in(body);
        let is_inner = |v: VarId| inside.contains(&v);
        let mut s = Scan::new(prog, f, &sums, |v| !is_inner(v));
        s.unify(s.this, OUTER);
        s.block(body, &is_inner);
        // returning out of the block
        let mut ret: Option<u32> = None;
        walk_stmts(body, &mut |st| {
            if let TS::Return(Some(e)) = &st.kind {
                if holds_handle(prog, &e.ty) && !matches!(&e.kind, EK::RtCall("reveal", _) | EK::StrLit(_)) {
                    ret.get_or_insert(st.line);
                }
            }
        });
        let mut report = |line: u32, msg: String| out.push(Diag { file: f.file.clone(), line, col: 1, msg });
        if let Some(l) = ret {
            report(l, format!("a {} block cannot return a handle: it would be freed on the way out; return `reveal(..)` of it", kw));
        }
        if let Some((l, w)) = s.outer_write() {
            report(l, format!("a {} block cannot keep anything outside it: this {} (take data out with `reveal(..)`)", kw, w));
        }
        if let Some((l, w)) = s.bad.take() {
            report(l, format!("not allowed in the {} block at line {}: this {}", kw, line, w));
        }
    }
    (out, warn_leaks(prog, &blocks))
}
