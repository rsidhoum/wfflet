CFLAGS = -std=c99 -Wall -Wextra -pedantic
EXAMPLES = uniconv fof2eps typecheck subst lambda
BIN = $(addprefix examples/,$(EXAMPLES))

.PHONY: all clean
all: $(BIN)

examples/%: examples/%.c wfflet.h examples/io.h examples/print.h examples/subst.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)

clean:
	rm -f $(BIN)

