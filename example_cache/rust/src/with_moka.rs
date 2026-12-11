//! Variant B, Rust, moka (future cache) + tokio. NOT COMPILED.
//!
//! moka::sync::Cache would run the init closure on the first caller's thread, which breaks "the loader
//! runs on its own thread". The future cache lets the init future hand the blocking load to
//! spawn_blocking, so the caller only awaits.

use moka::future::Cache;
use std::sync::Arc;
use std::time::Duration;

pub struct MokaCache {
    cache: Cache<String, String>,
}

impl MokaCache {
    pub fn new(max_capacity: u64, ttl: Duration) -> Self {
        Self { cache: Cache::builder().max_capacity(max_capacity).time_to_live(ttl).build() }
    }

    /// Concurrent misses on one key share one init future; every waiter gets Arc<E> on failure.
    pub async fn get(&self, key: &str) -> Result<String, Arc<String>> {
        let k = key.to_owned();
        self.cache
            .try_get_with(k.clone(), async move {
                tokio::task::spawn_blocking(move || super::Cache::load_from_db(&k))
                    .await
                    .map_err(|e| format!("loader panicked: {e}"))? // JoinError => failure for all waiters
            })
            .await
    }
}
