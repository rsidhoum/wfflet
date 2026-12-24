CPPFLAGS += -I.
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2

EXAMPLES = examples/dimacs examples/parse examples/prefix examples/tptp

.PHONY: all examples clean
all: src/wfflet examples

src/wfflet: src/main.c src/typecheck.h wfflet.h wfftptp.h wffprint.h wffdimacs.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter %.c,$^) $(LDLIBS)

examples: $(EXAMPLES)

$(EXAMPLES): %: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)

examples/dimacs: wffdimacs.h wffprint.h wfflet.h
examples/parse: wfflet.h
examples/prefix: wffprint.h wfflet.h
examples/tptp: wfftptp.h wffprint.h wfflet.h

clean:
	rm -f $(EXAMPLES)
	rm -f src/wfflet
