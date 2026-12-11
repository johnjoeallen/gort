// Variant A, Go, stdlib only. NOT COMPILED unless the README says otherwise.
package cache

import (
	"fmt"
	"math/rand/v2"
	"sync"
	"time"
)

const ways = 4

// pending: close(done) is the level-triggered completion; val/err are written before it.
type pending struct {
	done chan struct{}
	val  string
	err  error
}

type entry struct {
	used bool
	key  string
	val  string
	exp  time.Time
	p   *pending // non-nil while loading
}

type bucket struct {
	mu   sync.RWMutex
	ways [ways]entry // guarded by mu BY CONVENTION only
}

type Cache struct {
	buckets []bucket
	ttl     time.Duration
	load    func(key string) (string, error)
}

func New(nBuckets int, ttl time.Duration, load func(string) (string, error)) *Cache {
	return &Cache{buckets: make([]bucket, nBuckets), ttl: ttl, load: load}
}

// LoadFromDb simulates a slow database.
func LoadFromDb(key string) (string, error) {
	time.Sleep(50 * time.Millisecond)
	return "value-of-" + key, nil
}

func hash(s string) uint32 { // FNV-1a
	h := uint32(2166136261)
	for i := 0; i < len(s); i++ {
		h ^= uint32(s[i])
		h *= 16777619
	}
	return h
}

func (c *Cache) Get(key string) (string, error) {
	b := &c.buckets[hash(key)%uint32(len(c.buckets))]

	// (1) read-locked hit check
	if v, ok := b.hit(key); ok {
		return v, nil
	}
	// (2) write-locked join-or-start
	v, ok, p, mine := b.joinOrStart(key)
	if ok {
		return v, nil
	}
	// (3) the starter spawns the loader goroutine; no lock is held
	if mine {
		go c.runLoad(b, key, p)
	}
	// (4) everybody waits, then reads the result
	<-p.done
	return p.val, p.err
}

func (b *bucket) hit(key string) (string, bool) {
	b.mu.RLock()
	defer b.mu.RUnlock()
	if w := b.find(key); w != nil && w.p == nil && time.Now().Before(w.exp) {
		return w.val, true
	}
	return "", false
}

func (b *bucket) joinOrStart(key string) (val string, hit bool, p *pending, mine bool) {
	b.mu.Lock()
	defer b.mu.Unlock() // released on every exit path
	w := b.find(key)
	switch {
	case w != nil && w.p != nil:
		return "", false, w.p, false // join
	case w != nil && time.Now().Before(w.exp):
		return w.val, true, nil, false // filled between the two locks
	}
	p = &pending{done: make(chan struct{})}
	if w == nil {
		w = b.victim() // may be nil: all ways loading => bypass
	}
	if w != nil {
		*w = entry{used: true, key: key, p: p}
	}
	return "", false, p, true
}

func (c *Cache) runLoad(b *bucket, key string, p *pending) {
	func() {
		defer func() {
			if r := recover(); r != nil {
				p.err = fmt.Errorf("loader panic: %v", r)
			}
		}()
		p.val, p.err = c.load(key)
	}()
	if p.err != nil {
		p.val = ""
	}
	exp := time.Now().Add(c.ttl) // TTL from load completion
	b.mu.Lock()
	for i := range b.ways {
		w := &b.ways[i]
		if w.p == p { // by pending identity
			if p.err == nil {
				w.val, w.exp, w.p = p.val, exp, nil
			} else {
				*w = entry{}
			}
			break
		}
	}
	b.mu.Unlock()
	close(p.done)
}

func (b *bucket) find(key string) *entry {
	for i := range b.ways {
		if b.ways[i].used && b.ways[i].key == key {
			return &b.ways[i]
		}
	}
	return nil
}

// victim: a free way, else a random way that is not loading, else nil. Caller holds mu.
func (b *bucket) victim() *entry {
	var cand [ways]*entry
	n := 0
	for i := range b.ways {
		if !b.ways[i].used {
			return &b.ways[i]
		}
		if b.ways[i].p == nil {
			cand[n] = &b.ways[i]
			n++
		}
	}
	if n == 0 {
		return nil
	}
	return cand[rand.IntN(n)]
}
