// Variant A, Java 21, JDK only. NOT COMPILED unless the README says otherwise.
package cache;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ThreadLocalRandom;
import java.util.concurrent.locks.ReentrantReadWriteLock;

/** Set-associative cache: N buckets x 4 ways, one RW lock per bucket, per-key coalescing. */
public final class Cache {
    private static final int WAYS = 4;

    public interface Loader { String load(String key) throws Exception; }

    /** Level-triggered completion (a latch) plus a result slot that is written before countDown(). */
    private static final class Pending {
        final CountDownLatch done = new CountDownLatch(1);
        String value;       // plain fields: the latch gives happens-before (countDown -> await)
        Throwable error;
    }

    private static final class Entry {
        boolean used;
        String key;
        String value;
        long expiresAtNanos;
        Pending pending;      // non-null while loading
        void clear() { used = false; key = null; value = null; pending = null; }
    }

    private static final class Bucket {
        final ReentrantReadWriteLock lock = new ReentrantReadWriteLock();
        final Entry[] ways = new Entry[WAYS];       // guarded by `lock` BY CONVENTION only
        Bucket() { for (int i = 0; i < WAYS; i++) ways[i] = new Entry(); }
    }

    private final Bucket[] buckets;
    private final long ttlNanos;
    private final Loader loader;

    public Cache(int nBuckets, long ttlNanos, Loader loader) {
        this.buckets = new Bucket[nBuckets];
        for (int i = 0; i < nBuckets; i++) buckets[i] = new Bucket();
        this.ttlNanos = ttlNanos;
        this.loader = loader;
    }

    /** Simulated slow database. */
    public static String loadFromDb(String key) throws InterruptedException {
        Thread.sleep(50);
        return "value-of-" + key;
    }

    public String get(String key) throws Exception {
        Bucket b = buckets[Math.floorMod(key.hashCode(), buckets.length)];

        // (1) read-locked hit check
        b.lock.readLock().lock();
        try {
            Entry e = find(b, key);
            if (e != null && e.pending == null && System.nanoTime() - e.expiresAtNanos < 0) return e.value;
        } finally {
            b.lock.readLock().unlock();
        }

        // (2) write-locked join-or-start
        Pending pending;
        boolean mine = false;
        b.lock.writeLock().lock();
        try {
            Entry e = find(b, key);
            if (e != null && e.pending == null && System.nanoTime() - e.expiresAtNanos < 0) {
                return e.value;                         // loaded while we were between the two locks
            }
            if (e != null && e.pending != null) {
                pending = e.pending;                      // join
            } else {
                pending = new Pending();
                mine = true;
                Entry way = (e != null) ? e : victim(b);  // expired same-key way, else free/random non-loading
                if (way != null) {                      // null => all 4 ways loading => bypass (not cached)
                    way.used = true; way.key = key; way.value = null; way.pending = pending;
                }
            }
        } finally {
            b.lock.writeLock().unlock();
        }

        // (3) the starter spawns the loader on a virtual thread; nobody holds a lock here
        if (mine) {
            final Pending f = pending;
            Thread.startVirtualThread(() -> runLoad(b, key, f));
        }

        // (4) everybody, including the starter, waits and reads the result
        pending.done.await();
        if (pending.error != null) throw new Exception(pending.error);
        return pending.value;
    }

    private void runLoad(Bucket b, String key, Pending f) {
        String v = null;
        Throwable err = null;
        try {
            v = loader.load(key);
        } catch (Throwable t) {                         // Exception or Error: every failure is reported
            err = t;
        }
        f.value = v;                                    // result slot first ...
        f.error = err;
        long expires = System.nanoTime() + ttlNanos;    // TTL counts from load completion
        b.lock.writeLock().lock();
        try {
            for (Entry e : b.ways) {
                if (e.pending == f) {                    // find our way by pending identity
                    if (err == null) { e.value = v; e.expiresAtNanos = expires; e.pending = null; }
                    else e.clear();                     // failure: nothing cached, pending cleared
                    break;
                }
            }                                           // bypass loads are in no way: nothing to do
        } finally {
            b.lock.writeLock().unlock();
        }
        f.done.countDown();                             // ... then complete the load
    }

    private static Entry find(Bucket b, String key) {
        for (Entry e : b.ways) if (e.used && e.key.equals(key)) return e;
        return null;
    }

    /** A free way, else a random way that is not loading, else null. Caller holds the write lock. */
    private static Entry victim(Bucket b) {
        for (Entry e : b.ways) if (!e.used) return e;
        int n = 0;
        for (Entry e : b.ways) if (e.pending == null) n++;
        if (n == 0) return null;
        int pick = ThreadLocalRandom.current().nextInt(n);
        for (Entry e : b.ways) if (e.pending == null && pick-- == 0) return e;
        return null;
    }
}
