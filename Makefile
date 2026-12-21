CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I.

.PHONY: all examples clean
all: wfflet examples

wfflet: src/wfflet

examples: examples/dimacs examples/parse examples/prefix

clean:
	rm -f examples/dimacs examples/parse examples/prefix
	rm -f src/wfflet
