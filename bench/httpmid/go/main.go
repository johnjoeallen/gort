// net/http equivalent of gort/http-mid for the routes the benchmark uses: GET / and /health, GET|PUT|DELETE /kv/{key}.
// Shared state: a map under an RWMutex and a write counter, as store.gort does. usage: httpmid --port=18121 --workers=4 (workers = GOMAXPROCS)
package main

import (
	"flag"
	"fmt"
	"io"
	"net/http"
	"runtime"
	"sync"
	"sync/atomic"
)

type store struct {
	mu     sync.RWMutex
	kv     map[string]string
	writes atomic.Int64
}

func main() {
	port := flag.Int("port", 8080, "")
	workers := flag.Int("workers", 1, "")
	flag.Parse()
	runtime.GOMAXPROCS(*workers)
	s := &store{kv: map[string]string{}}
	mux := http.NewServeMux()
	text := func(w http.ResponseWriter, code int, body string) {
		w.Header().Set("Content-Type", "text/plain")
		w.WriteHeader(code)
		io.WriteString(w, body)
	}
	mux.HandleFunc("GET /{$}", func(w http.ResponseWriter, r *http.Request) { text(w, 200, "hello\n") })
	mux.HandleFunc("GET /health", func(w http.ResponseWriter, r *http.Request) { text(w, 200, "ok\n") })
	mux.HandleFunc("GET /kv/{key}", func(w http.ResponseWriter, r *http.Request) {
		s.mu.RLock()
		v, ok := s.kv[r.PathValue("key")]
		s.mu.RUnlock()
		if !ok {
			text(w, 404, "no such key\n")
			return
		}
		text(w, 200, v+"\n")
	})
	mux.HandleFunc("PUT /kv/{key}", func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(http.MaxBytesReader(w, r.Body, 1<<20))
		k := r.PathValue("key")
		s.mu.Lock()
		_, existed := s.kv[k]
		s.kv[k] = string(b)
		s.mu.Unlock()
		s.writes.Add(1)
		if existed {
			text(w, 200, "replaced\n")
			return
		}
		w.Header().Set("Location", "/kv/"+k)
		text(w, 201, "created\n")
	})
	mux.HandleFunc("DELETE /kv/{key}", func(w http.ResponseWriter, r *http.Request) {
		k := r.PathValue("key")
		s.mu.Lock()
		_, existed := s.kv[k]
		delete(s.kv, k)
		s.mu.Unlock()
		if !existed {
			text(w, 404, "no such key\n")
			return
		}
		s.writes.Add(1)
		w.WriteHeader(204)
	})
	if err := http.ListenAndServe(fmt.Sprintf(":%d", *port), mux); err != nil {
		panic(err)
	}
}
