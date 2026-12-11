// Binary-trees, Go, one heap object per node (what idiomatic Go does); the GC reclaims the trees. Depth 17 like the Goose and Gort versions.
package main

import "fmt"

const maxDepth, minDepth = 17, 4

type node struct{ l, r *node }

func make_(d int) *node {
	if d == 0 {
		return &node{}
	}
	l := make_(d - 1)
	r := make_(d - 1)
	return &node{l, r}
}
func check(n *node) int64 {
	if n.l == nil || n.r == nil {
		return 1
	}
	return 1 + check(n.l) + check(n.r)
}
func treeCheck(d int) int64 { return check(make_(d)) }

func main() {
	fmt.Println(treeCheck(maxDepth + 1))
	long := make_(maxDepth)
	for d := minDepth; d <= maxDepth; d += 2 {
		iters := int64(1) << (maxDepth - d + minDepth)
		var sum int64
		for i := int64(0); i < iters; i++ {
			sum += treeCheck(d)
		}
		fmt.Println(iters)
		fmt.Println(d)
		fmt.Println(sum)
	}
	fmt.Println(check(long))
}
