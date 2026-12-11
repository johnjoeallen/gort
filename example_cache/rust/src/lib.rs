//! Variant A, Rust, std only. NOT COMPILED unless the README says otherwise.
//! std has no RNG, so victim choice uses a tiny splitmix counter (assumption).

use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Condvar, Mutex, RwLock};
use std::time::{Duration, Instant};

pub mod with_moka;

const WAYS: usize = 4;
type Loader = dyn Fn(&str) -> Result<String, String> + Send + Sync;

/// Level-triggered completion: Mutex<Option<result>> + Condvar, waited on in a loop.
struct Pending {
    state: Mutex<Option<Result<String, String>>>,
    cv: Condvar,
}
impl Pending {
    fn new() -> Arc<Self> { Arc::new(Pending { state: Mutex::new(None), cv: Condvar::new() }) }
    fn complete(&self, r: Result<String, String>) {
        *self.state.lock().unwrap() = Some(r); // result slot written before the notify
        self.cv.notify_all();
    }
    fn wait(&self) -> Result<String, String> {
        let mut g = self.state.lock().unwrap();
        while g.is_none() { g = self.cv.wait(g).unwrap(); }
        g.clone().unwrap()
    }
}

#[derive(Default)]
struct Entry {
    used: bool,
    key: String,
    value: String,
    expires_at: Option<Instant>,
    pending: Option<Arc<Pending>>,
}
impl Entry {
    fn fresh(&self, key: &str, now: Instant) -> bool {
        self.used && self.pending.is_none() && self.key == key && self.expires_at.map_or(false, |t| now < t)
    }
}

type Ways = [Entry; WAYS];

pub struct Cache {
    buckets: Vec<RwLock<Ways>>, // the lock OWNS the data: it cannot be reached without a guard
    ttl: Duration,
    loader: Arc<Loader>,
    rng: AtomicU64,
}

enum Join { Hit(String), Wait(Arc<Pending>, bool /* started by us */) }

impl Cache {
    pub fn new(n_buckets: usize, ttl: Duration, loader: Arc<Loader>) -> Arc<Self> {
        let buckets = (0..n_buckets).map(|_| RwLock::new(std::array::from_fn(|_| Entry::default()))).collect();
        Arc::new(Cache { buckets, ttl, loader, rng: AtomicU64::new(0x9E37_79B9_7F4A_7C15) })
    }

    pub fn load_from_db(key: &str) -> Result<String, String> {
        std::thread::sleep(Duration::from_millis(50));
        Ok(format!("value-of-{key}"))
    }

    fn index(&self, key: &str) -> usize {
        use std::hash::{BuildHasher, BuildHasherDefault, DefaultHasher};
        (BuildHasherDefault::<DefaultHasher>::default().hash_one(key) as usize) % self.buckets.len()
    }

    pub fn get(self: &Arc<Self>, key: &str) -> Result<String, String> {
        let idx = self.index(key);

        // (1) read-locked hit check (guard dropped at end of block)
        {
            let ways = self.buckets[idx].read().unwrap();
            let now = Instant::now();
            if let Some(e) = ways.iter().find(|e| e.fresh(key, now)) { return Ok(e.value.clone()); }
        }

        // (2) write-locked join-or-start
        let join = {
            let mut ways = self.buckets[idx].write().unwrap();
            self.join_or_start(&mut ways, key)
        };
        let (pending, mine) = match join { Join::Hit(v) => return Ok(v), Join::Wait(f, m) => (f, m) };

        // (3) the starter spawns the loader (an OS thread: std has no virtual threads)
        if mine {
            let (me, k, f) = (Arc::clone(self), key.to_owned(), Arc::clone(&pending));
            let spawned = std::thread::Builder::new().spawn(move || me.run_load(idx, &k, &f));
            if let Err(e) = spawned {
                // without this a spawn failure would leave every waiter hanging
                self.finish(idx, &pending, Err(format!("spawn failed: {e}")));
            }
        }

        // (4) everybody waits and reads the result
        pending.wait()
    }

    fn join_or_start(&self, ways: &mut Ways, key: &str) -> Join {
        let now = Instant::now();
        if let Some(e) = ways.iter().find(|e| e.used && e.key == key) {
            if let Some(f) = &e.pending { return Join::Wait(Arc::clone(f), false); }
            if e.fresh(key, now) { return Join::Hit(e.value.clone()); }
        }
        let pending = Pending::new();
        let slot = match ways.iter().position(|e| e.used && e.key == key) {
            Some(i) => Some(i),                          // expired same-key way
            None => self.victim(ways),
        };
        if let Some(i) = slot {                          // None => all 4 loading => bypass
            ways[i] = Entry { used: true, key: key.to_owned(), value: String::new(), expires_at: None, pending: Some(Arc::clone(&pending)) };
        }
        Join::Wait(pending, true)
    }

    fn run_load(&self, idx: usize, key: &str, pending: &Arc<Pending>) {
        let r = match catch_unwind(AssertUnwindSafe(|| (self.loader)(key))) {
            Ok(r) => r,
            Err(_) => Err("loader panicked".to_owned()),
        };
        self.finish(idx, pending, r);
    }

    fn finish(&self, idx: usize, pending: &Arc<Pending>, r: Result<String, String>) {
        let expires = Instant::now() + self.ttl; // TTL from load completion
        {
            let mut ways = self.buckets[idx].write().unwrap();
            if let Some(e) = ways.iter_mut().find(|e| e.pending.as_ref().map_or(false, |f| Arc::ptr_eq(f, pending))) {
                match &r {
                    Ok(v) => { e.value = v.clone(); e.expires_at = Some(expires); e.pending = None; }
                    Err(_) => *e = Entry::default(),
                }
            }
        } // guard dropped before completion
        pending.complete(r);
    }

    /// A free way, else a random way that is not loading, else None. Caller holds the write lock.
    fn victim(&self, ways: &Ways) -> Option<usize> {
        if let Some(i) = ways.iter().position(|e| !e.used) { return Some(i); }
        let cand: Vec<usize> = (0..WAYS).filter(|&i| ways[i].pending.is_none()).collect();
        if cand.is_empty() { return None; }
        let mut z = self.rng.fetch_add(0x9E37_79B9_7F4A_7C15, Ordering::Relaxed);
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        Some(cand[((z ^ (z >> 31)) as usize) % cand.len()])
    }
}
