// Binary-trees, Java: one object per node (variant "obj") or int-index arrays reused between trees (variant "arena"). Depth 17 like the others.
public class BinTrees {
    static final int MAX = 17, MIN = 4;
    static final class Node { Node l, r; }
    static Node make(int d) {
        if (d == 0) return new Node();
        Node l = make(d - 1), r = make(d - 1);
        Node n = new Node(); n.l = l; n.r = r; return n;
    }
    static long check(Node n) { return (n.l == null || n.r == null) ? 1 : 1 + check(n.l) + check(n.r); }

    static int[] L = new int[1 << 12], R = new int[1 << 12]; static int len;
    static int makeA(int d) {
        if (d == 0) return push(0, 0);
        int l = makeA(d - 1), r = makeA(d - 1);
        return push(l, r);
    }
    static int push(int l, int r) {
        if (len == L.length) { L = java.util.Arrays.copyOf(L, len * 2); R = java.util.Arrays.copyOf(R, len * 2); }
        L[len] = l; R[len] = r; return len++;
    }
    static long checkA(int[] l, int[] r, int i) { return (l[i] == 0 || r[i] == 0) ? 1 : 1 + checkA(l, r, l[i]) + checkA(l, r, r[i]); }

    public static void main(String[] a) {
        boolean arena = a.length > 0 && a[0].equals("arena");
        StringBuilder out = new StringBuilder();
        if (!arena) {
            out.append(check(make(MAX + 1))).append('\n');
            Node lg = make(MAX);
            for (int d = MIN; d <= MAX; d += 2) {
                long iters = 1L << (MAX - d + MIN), sum = 0;
                for (long i = 0; i < iters; i++) sum += check(make(d));
                out.append(iters).append('\n').append(d).append('\n').append(sum).append('\n');
            }
            out.append(check(lg)).append('\n');
        } else {
            len = 0; push(0, 0); int r0 = makeA(MAX + 1); out.append(checkA(L, R, r0)).append('\n');
            int[] ll, lr; len = 0; push(0, 0); int lroot = makeA(MAX); ll = L.clone(); lr = R.clone();
            for (int d = MIN; d <= MAX; d += 2) {
                long iters = 1L << (MAX - d + MIN), sum = 0;
                for (long i = 0; i < iters; i++) { len = 0; push(0, 0); int root = makeA(d); sum += checkA(L, R, root); }
                out.append(iters).append('\n').append(d).append('\n').append(sum).append('\n');
            }
            out.append(checkA(ll, lr, lroot)).append('\n');
        }
        System.out.print(out);
    }
}
