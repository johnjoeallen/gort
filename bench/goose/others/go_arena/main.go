// Binary-trees, Go, one slice of nodes per tree with uint32 child indices, cleared (length reset) between trees: the hand-written arena.
package main

import "fmt"

const maxDepth, minDepth = 17, 4

type node struct{ l, r uint32 }

func make_(p *[]node, d int) uint32 {
	if d == 0 {
		*p = append(*p, node{})
		return uint32(len(*p) - 1)
	}
	l := make_(p, d-1)
	r := make_(p, d-1)
	*p = append(*p, node{l, r})
	return uint32(len(*p) - 1)
}
func check(p []node, i uint32) int64 {
	n := p[i]
	if n.l == 0 || n.r == 0 {
		return 1
	}
	return 1 + check(p, n.l) + check(p, n.r)
}

var scratch []node

func treeCheck(d int) int64 {
	scratch = append(scratch[:0], node{}) // index 0 is the null sentinel
	return check(scratch, make_(&scratch, d))
}

func main() {
	fmt.Println(treeCheck(maxDepth + 1))
	long := []node{{}}
	lroot := make_(&long, maxDepth)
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
	fmt.Println(check(long, lroot))
}
