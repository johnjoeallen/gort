// Variant B, Java 21 + Caffeine (com.github.ben-manes.caffeine:caffeine). NOT COMPILED.
package cache;

import com.github.benmanes.caffeine.cache.AsyncLoadingCache;
import com.github.benmanes.caffeine.cache.Caffeine;
import java.time.Duration;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.Executors;

public final class CaffeineCache {
    private final AsyncLoadingCache<String, String> cache;

    public CaffeineCache(long maxSize, Duration ttl) {
        this.cache = Caffeine.newBuilder()
            .maximumSize(maxSize)
            .expireAfterWrite(ttl)
            .executor(Executors.newVirtualThreadPerTaskExecutor())   // the loader runs here, not on the caller
            .buildAsync(Cache::loadFromDb);
    }

    public String get(String key) throws Exception {
        try {
            return cache.get(key).get();            // all callers, including the first, wait on one future
        } catch (ExecutionException e) {
            throw e.getCause() instanceof Exception ex ? ex : e;
        }
    }
}
