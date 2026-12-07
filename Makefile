CC ?= cc
CFLAGS ?= -O2
PREFIX ?= /usr
TINYSCHEME ?= build/tinyscheme
TINYSCHEME_REV = 002bc9124f258c3aed3664a5e675b6414ac5496c

.PHONY: all fetch install check
all: build/quartz

fetch:
	mkdir -p build
	test -d "$(TINYSCHEME)/.git" || git clone https://github.com/quartz-os-upstream/tinyscheme.git "$(TINYSCHEME)"
	git -C "$(TINYSCHEME)" fetch origin $(TINYSCHEME_REV)
	git -C "$(TINYSCHEME)" checkout --detach $(TINYSCHEME_REV)

build/scheme.c: $(TINYSCHEME)/scheme.c tinyscheme-stream.patch
	mkdir -p build
	patch -o "$@.tmp" "$(TINYSCHEME)/scheme.c" tinyscheme-stream.patch
	mv "$@.tmp" "$@"

build/quartz: shell.c build/scheme.c $(TINYSCHEME)/scheme.h $(TINYSCHEME)/scheme-private.h $(TINYSCHEME)/opdefines.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c17 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -DSTANDALONE=0 -DUSE_DL=0 -DQUARTZ_COMMAND_PROMPT \
		-I"$(TINYSCHEME)" $(LDFLAGS) -o "$@" shell.c build/scheme.c -lm $(LDLIBS)

install: all
	install -Dm0755 build/quartz "$(DESTDIR)$(PREFIX)/bin/quartz"
	install -Dm0644 "$(TINYSCHEME)/COPYING" "$(DESTDIR)$(PREFIX)/share/licenses/quartz-cli/tinyscheme"

check: all
	test "$$(build/quartz -c '(write (run "sh" "-c" "exit 7"))')" = 7
	test "$$(build/quartz -c '(run "printf" "%s" "space ; literal")')" = 'space ; literal'
	test "$$(build/quartz -c '(cd "/") (run "pwd")')" = /
	build/quartz -c '(quit (run "true"))'
	test "$$(printf '%s\n' '(define (twice x) (+ x x)) (write (twice 21))' | build/quartz -)" = 42
	printf '%s\n' '(write 42)' > build/check.scm
	test "$$(build/quartz build/check.scm)" = 42
