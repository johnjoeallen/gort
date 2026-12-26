//! Syntax tree for the slice-0 subset.

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Qual {
    Ref,
    Shared,
    /// `any T`, in a function's signature: either layout; the function is compiled once for each
    Any,
}

#[derive(Debug, Clone)]
pub struct TypeExpr {
    pub name: String,
    pub args: Vec<TypeExpr>,
    /// `T?`
    pub optional: bool,
    /// `T[N]`: a fixed-capacity run of N elements (the size is recorded, not yet used)
    pub fixed: Option<u64>,
    /// `ref T` or `shared T`: which kind of handle (docs/sharing.md, Syntax)
    pub qual: Option<Qual>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum BinOp {
    Add,
    Sub,
    Mul,
    Div,
    Rem,
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    And,
    Or,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum UnOp {
    Neg,
    Not,
}

#[derive(Debug, Clone)]
pub struct Expr {
    pub kind: ExprKind,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub enum ExprKind {
    Int(u64),
    Float(f64),
    Str(Vec<u8>),
    Char(u8),
    Bool(bool),
    Ident(String),
    Field(Box<Expr>, String),
    Call(Box<Expr>, Vec<Expr>),
    Index(Box<Expr>, Box<Expr>),
    /// `a[lo..hi]`, either bound optional: a view of the array
    Slice(Box<Expr>, Option<Box<Expr>>, Option<Box<Expr>>),
    Unary(UnOp, Box<Expr>),
    /// `take x.f`: move the handle out of a field, leaving an empty array or null behind
    Take(Box<Expr>),
    Binary(BinOp, Box<Expr>, Box<Expr>),
    /// `Name { f: e, ... }`, a struct value
    StructLit(TypeExpr, Vec<(String, Expr)>),
    /// `new Name { ... }` or `new Name()`
    New(TypeExpr, Vec<(String, Expr)>),
    /// `new T[n]`
    NewArray(TypeExpr, Box<Expr>),
    Cast(Box<Expr>, TypeExpr),
    /// `fn(params) { body }`: an anonymous function
    Lambda(Box<LambdaDecl>),
    /// `f<T>` : a function named with explicit type arguments, as the callee of a call
    TypeArgs(Box<Expr>, Vec<TypeExpr>),
    /// `[a, b, c]`: an array of the items
    ArrayLit(Vec<Expr>),
    /// `c ? a : b`
    Cond(Box<Expr>, Box<Expr>, Box<Expr>),
    /// `a ?? b`: `a` unless it is null, else `b`
    Coalesce(Box<Expr>, Box<Expr>),
    /// a type with arguments used as a qualifier: `Mailbox<Reap>.make(..)`
    TypeName(TypeExpr),
}

#[derive(Debug, Clone)]
pub struct Block {
    pub stmts: Vec<Stmt>,
    pub line: u32,
}

#[derive(Debug, Clone)]
pub struct Stmt {
    pub kind: StmtKind,
    pub line: u32,
    pub col: u32,
}

/// Which block a private arena belongs to (D21).
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum ArenaKind {
    /// wiped when the block is left
    Secured,
    Heap,
    /// bump allocation: only the newest allocation can be taken back before the block ends
    Stack,
}

impl ArenaKind {
    pub fn kw(self) -> &'static str {
        match self {
            ArenaKind::Secured => "secured",
            ArenaKind::Heap => "heap",
            ArenaKind::Stack => "stack",
        }
    }
}

#[derive(Debug, Clone)]
pub enum StmtKind {
    Let { name: String, mutable: bool, ty: Option<TypeExpr>, init: Expr },
    Assign { target: Expr, op: Option<BinOp>, value: Expr },
    Expr(Expr),
    If { cond: Expr, then: Block, els: Option<Block> },
    While { cond: Expr, body: Block },
    Loop(Block),
    /// `for (x in iterable) body`
    For { var: String, iter: Expr, body: Block },
    Break,
    Continue,
    /// `label: loop`
    Labeled(String, Box<Stmt>),
    /// `break label` and `continue label`
    BreakTo(String),
    ContinueTo(String),
    Return(Option<Expr>),
    Block(Block),
    /// `scope { }`: the vthreads started inside are children of the scope; leaving it, normally or by return, break, continue or throw, waits for all of them
    Scope(Block),
    /// `region { }`: `new` of a region struct inside allocates in a fresh region that lives until the block is left and every hold on it is released (D20)
    Region(Block),
    /// `secured { }`, `heap { }` and `stack { }`: everything allocated inside comes from a private arena given back when the block is
    /// left (D21)
    Secured(Block, ArenaKind),
    Switch { subject: Expr, arms: Vec<Arm> },
    Throw(Expr),
    Try { body: Block, catches: Vec<Catch> },
    /// `sync (reads a, b; writes c) { }`: each target is a `Ref<T>` with its mode (true: written); clauses end with `;`; all are locked together in one canonical order
    Sync { targets: Vec<(bool, Expr)>, body: Block },
}

#[derive(Debug, Clone)]
pub struct Catch {
    pub name: String,
    pub ty: TypeExpr,
    pub body: Block,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub enum PatKind {
    Default,
    /// a variant name (optionally `Enum.Variant`) with binders; `_` is a binder that binds nothing
    Variant { qual: Option<String>, name: String, binds: Option<Vec<String>> },
    Lit(Expr),
}

#[derive(Debug, Clone)]
pub struct Pat {
    pub kind: PatKind,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct Arm {
    pub pats: Vec<Pat>,
    pub body: Block,
}

#[derive(Debug, Clone)]
pub struct VariantDecl {
    pub name: String,
    pub fields: Vec<(String, TypeExpr)>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct Param {
    pub name: String,
    pub ty: TypeExpr,
    /// `name: T...`: the call may pass any number of `T`, collected into an array
    pub variadic: bool,
}

#[derive(Debug, Clone)]
pub struct FnDecl {
    pub name: String,
    /// `fn T::name` out of line
    pub owner: Option<String>,
    pub is_static: bool,
    pub params: Vec<Param>,
    pub ret: Option<TypeExpr>,
    pub throws: Vec<TypeExpr>,
    pub body: Option<Block>,
    /// declared `extern`: implemented by the C runtime
    pub is_extern: bool,
    /// `parks`: may wait (the runtime's effect, stated because there is no body to analyse)
    pub parks: bool,
    /// `reads fn` or `writes fn` on a method of an `extern` type: how it uses its receiver (0 unmarked, which counts as writes, 1 reads, 2 writes)
    pub mode: u8,
    /// `fn[nopark]` / `fn[yield]`: the effect attribute, if written
    pub attr: Option<String>,
    /// `@pkg.name` / `@around(@pkg.name)` before the `fn` (aspects, D19)
    pub annots: Vec<Annot>,
    /// `fn wrap<R>` / `<R: Ref<T>>`: only advice in an `aspect` has these (R is bound to each target's result type)
    pub tparams: Vec<(String, Option<TypeExpr>)>,
    pub line: u32,
    pub col: u32,
}

/// `@name` or `@name(arg)`; `name` is dotted, `arg` is the text between the parentheses (`@pkg.x`, `pkg.get*`, `2`).
#[derive(Debug, Clone)]
pub struct Annot {
    pub name: String,
    pub arg: Option<String>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct AspectDecl {
    pub name: String,
    pub advice: Vec<FnDecl>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct FieldDecl {
    pub name: String,
    /// `owns x: Ref<T>`: the object is reachable only through this struct, so this struct's lock covers it
    pub owns: bool,
    pub ty: TypeExpr,
    pub default: Option<Expr>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct StructDecl {
    pub name: String,
    pub fields: Vec<FieldDecl>,
    pub methods: Vec<FnDecl>,
    /// non-empty for `enum`
    pub variants: Vec<VariantDecl>,
    pub is_enum: bool,
    pub is_exception: bool,
    pub is_extern: bool,
    /// `extern sync struct`: the C code synchronises itself, so the type takes no lock, no `ref` and needs no `sync` block
    pub self_sync: bool,
    /// `region struct`: its objects live in a region, freed whole (D20)
    pub is_region: bool,
    /// `struct Ring<T>`: a template, instantiated per use
    pub type_params: Vec<String>,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub struct ConstDecl {
    pub name: String,
    pub ty: TypeExpr,
    pub value: Expr,
    pub line: u32,
    pub col: u32,
}

#[derive(Debug, Clone)]
pub enum Item {
    Import(String),
    Const(ConstDecl),
    Fn(FnDecl),
    Struct(StructDecl),
    /// `extern let name: T`, a value the runtime provides
    ExternLet(ConstDecl),
    /// a top-level `let`: one binding for the whole run, initialised before `main`
    Global { name: String, ty: Option<TypeExpr>, init: Expr, line: u32, col: u32 },
    /// `extern impl Type { fn ... }`: more functions for a type declared elsewhere
    Impl(TypeExpr, Vec<FnDecl>),
    /// `aspect Name { advice fns }`: woven into matching functions before type checking (weave.rs)
    Aspect(AspectDecl),
}

#[derive(Debug, Clone)]
pub struct File {
    pub name: String,
    pub package: Option<String>,
    pub items: Vec<Item>,
}

#[derive(Debug, Clone)]
pub struct LambdaDecl {
    pub params: Vec<Param>,
    pub ret: Option<TypeExpr>,
    pub body: Block,
    /// every name written inside it (the captures are the ones that name a local of the enclosing function)
    pub idents: Vec<String>,
}
