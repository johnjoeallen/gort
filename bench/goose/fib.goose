import os;
recursive fn fib(n: i32) -> i32 {
    if n < 2 { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() {
    let a = args();
    let n, ok = parse_int(a[1]);
    guard ok else { abort("n"); }
    let t = clock_ns();
    print(fib(n as i32));
    print("ms ", (clock_ns() - t) / 1000000);
}
