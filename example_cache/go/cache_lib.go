// Variant B, Go: golang.org/x/sync/singleflight + hashicorp/golang-lru/v2/expirable. NOT COMPILED.
//
// Why not otter v2: I did not verify (no network or docs read in this session) whether its loading
// Get coalesces concurrent misses or where the loader runs, so I used the pair whose semantics I can
// state. If otter v2 is confirmed to coalesce, it replaces both imports in about 10 lines.
package cache

import (
	"context"
	"fmt"
	"time"

	"github.com/hashicorp/golang-lru/v2/expirable"
	"golang.org/x/sync/singleflight"
)

type LibCache struct {
	lru  *expirable.LRU[string, string]
	sf   singleflight.Group
	load func(ctx context.Context, key string) (string, error)
}

func NewLib(size int, ttl time.Duration, load func(context.Context, string) (string, error)) *LibCache {
	return &LibCache{lru: expirable.NewLRU[string, string](size, nil, ttl), load: load}
}

func (c *LibCache) Get(ctx context.Context, key string) (string, error) {
	if v, ok := c.lru.Get(key); ok {
		return v, nil
	}
	detached := context.WithoutCancel(ctx) // else the first caller's cancel fails everyone
	ch := c.sf.DoChan(key, func() (any, error) { // DoChan runs fn on its own goroutine
		if v, ok := c.lru.Get(key); ok { // re-check: a load may have finished just before this one began
			return v, nil
		}
		v, err := safeLoad(detached, c.load, key)
		if err == nil {
			c.lru.Add(key, v) // TTL counts from Add, i.e. from load completion
		}
		return v, err
	})
	r := <-ch // everyone waits, including the first caller
	if r.Err != nil {
		return "", r.Err
	}
	return r.Val.(string), nil
}

// safeLoad turns a panic into an error: a panic inside a DoChan call is re-raised on a separate
// goroutine and would crash the process.
func safeLoad(ctx context.Context, f func(context.Context, string) (string, error), key string) (v string, err error) {
	defer func() {
		if r := recover(); r != nil {
			err = fmt.Errorf("loader panic: %v", r)
		}
	}()
	return f(ctx, key)
}
