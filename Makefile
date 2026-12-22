CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I.

.PHONY: all examples clean
src/all: src/wfflet src/wffinfer examples

src/wfflet: src/wfflet.c

examples: examples/dimacs examples/parse examples/prefix

clean:
	rm -f examples/dimacs examples/parse examples/prefix
	rm -f src/wfflet
