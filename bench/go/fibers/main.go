// Group 1 comparator: goroutine idle footprint and yield cost (see ../../results/group1.md).
// usage: taskset -c 0 ./gofibers n=100000 state=1024 yields=100
package main

import (
	"fmt"
	"os"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"
)

func rss() uint64 {
	b, _ := os.ReadFile("/proc/self/statm")
	f := strings.Fields(string(b))
	p, _ := strconv.ParseUint(f[1], 10, 64)
	return p * uint64(os.Getpagesize())
}

var sink byte

func main() {
	n, state, yields := 100000, 0, 100
	for _, a := range os.Args[1:] {
		kv := strings.SplitN(a, "=", 2)
		v, _ := strconv.Atoi(kv[1])
		switch kv[0] {
		case "n":
			n = v
		case "state":
			state = v
		case "yields":
			yields = v
		}
	}
	runtime.GOMAXPROCS(1)
	runtime.GC()
	base := rss()
	var ms0 runtime.MemStats
	runtime.ReadMemStats(&ms0)

	// idle footprint: n goroutines parked on a channel, each holding `state` bytes
	release := make(chan struct{})
	var started, done sync.WaitGroup
	started.Add(n)
	done.Add(n)
	t0 := time.Now()
	for i := 0; i < n; i++ {
		go func() {
			buf := make([]byte, state)
			if state > 0 {
				buf[0] = 1
				buf[state-1] = 1
			}
			started.Done()
			<-release
			sink += byte(len(buf))
			done.Done()
		}()
	}
	started.Wait()
	create := time.Since(t0)
	runtime.GC()
	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	fmt.Printf("idle n=%d state=%dB: rss/unit=%d B  stackInuse/unit=%d B  create=%d ns/unit\n",
		n, state, (rss()-base)/uint64(n), (ms.StackInuse-ms0.StackInuse)/uint64(n), create.Nanoseconds()/int64(n))

	t1 := time.Now()
	close(release)
	done.Wait()
	td := time.Since(t1)
	fmt.Printf("teardown %d ns/unit\n", td.Nanoseconds()/int64(n))

	var wg sync.WaitGroup
	wg.Add(n)
	start := make(chan struct{})
	for i := 0; i < n; i++ {
		go func() {
			<-start
			for j := 0; j < yields; j++ {
				runtime.Gosched()
			}
			wg.Done()
		}()
	}
	time.Sleep(200 * time.Millisecond)
	t2 := time.Now()
	close(start)
	wg.Wait()
	el := time.Since(t2)
	fmt.Printf("yield n=%d: %.1f ns per Gosched\n", n, float64(el.Nanoseconds())/float64(n*yields))
}
