# ---- C-- compiler build -------------------------------------------------
CC      ?= cc
CFLAGS  ?= -O2 -g -std=c99 -Wall -Wextra -Wno-unused-parameter
LDFLAGS ?=
PREFIX  ?= /usr/local
DESTDIR ?=

OBJS = util.o lex.o parse.o sema.o g6502.o gx86.o main.o
HDR  = ccm.h

all: ccm

ccm: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c $(HDR)
	$(CC) $(CFLAGS) -c $< -o $@

# --- tests ---------------------------------------------------------------
TESTS = $(wildcard tests/*.cmm)

check: ccm
	@fail=0; \
	for t in $(TESTS); do \
	  base=$${t%.cmm}; \
	  printf '== %s: ' $$base; \
	  if ./tests/run.sh $$t; then echo ok; else echo FAIL; fail=1; fi; \
	done; \
	exit $$fail

test: check

6502: ccm
	@for t in $(TESTS); do b=$${t%.cmm}; \
	  ./ccm -t 6502 -o $$b.6502 $$t && \
	  (command -v ca65 >/dev/null && ca65 -o $$b.6502.o $$b.6502.s && echo "assembled $$b" || echo "ca65 not installed"); \
	done

x86: ccm
	@for t in $(TESTS); do b=$${t%.cmm}; \
	  ./ccm -t x86 -o $$b.x86 $$t && as --64 -o $$b.x86.o $$b.x86.s && echo "assembled $$b"; \
	done

clean:
	rm -f $(OBJS) ccm tests/*.s tests/*.o tests/a.out tests/*.6502.s tests/*.x86.s

install: ccm
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 ccm $(DESTDIR)$(PREFIX)/bin/ccm

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/ccm

.PHONY: all check test 6502 x86 clean install uninstall
