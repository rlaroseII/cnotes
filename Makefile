CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -Wpedantic -O2 -g
# These stay even when a packager passes its own CPPFLAGS or CFLAGS
# (make CFLAGS="$RPM_OPT_FLAGS"). A function used without its declaration
# is always an error: the compiler would guess its return type, which
# silently breaks pointers.
override CPPFLAGS += -D_POSIX_C_SOURCE=200809L -MMD -MP -DCNOTES_SYSCONFDIR='"$(SYSCONFDIR)"'
override CFLAGS   += -std=c11 -Werror=implicit-function-declaration
LDLIBS   += -lncursesw

# macOS: its own extensions (funopen), and Homebrew's ncurses (the system's
# is too old), found with brew or given: make NCURSES_PREFIX=/path
# (PLATFORM: the same for the test, fuzz and coverage builds below)
PLATFORM :=
ifeq ($(shell uname -s),Darwin)
PLATFORM := -D_DARWIN_C_SOURCE
override CPPFLAGS += $(PLATFORM)
NCURSES_PREFIX ?= $(shell brew --prefix ncurses 2>/dev/null)
ifneq ($(NCURSES_PREFIX),)
override CPPFLAGS += -I$(NCURSES_PREFIX)/include
override LDFLAGS  += -L$(NCURSES_PREFIX)/lib
endif
endif

VERSION := $(shell sed -n 's/^\#define VERSION "\(.*\)"/\1/p' src/main.c)

PREFIX   ?= /usr/local
# where the system's settings are: SYSCONFDIR/cnotes/config and .../policy
SYSCONFDIR ?= /etc
BINDIR   ?= $(PREFIX)/bin
MANDIR   ?= $(PREFIX)/share/man/man1
ICONDIR  ?= $(PREFIX)/share/icons/hicolor/scalable/apps
BASHCOMPDIR ?= $(PREFIX)/share/bash-completion/completions
ZSHCOMPDIR ?= $(PREFIX)/share/zsh/site-functions
REMIND_AT ?=

CORE = src/util.c src/vault.c src/links.c src/search.c src/meta.c src/ops.c \
       src/json.c src/datefmt.c src/config.c src/tasks.c src/recur.c src/props.c \
       src/hosts.c src/setup.c src/tutorial.c src/tutorial_data.c src/course.c src/course_report.c src/quiz.c src/inventory.c src/netcalc.c \
       src/mdtable.c src/clip.c src/worklog.c src/xlsx.c src/dbs.c src/secrets.c src/publish.c src/spell.c src/sync.c src/printout.c \
       src/help.c src/help_data.c src/attach.c src/nettools.c src/xml.c src/nmapxml.c src/evidence.c src/ir.c src/baseline.c src/harden.c src/patches.c \
       src/cvss.c src/findings.c src/findtools.c
UI   = src/ui_tui.c src/ui_state.c src/ui_draw.c src/ui_preview.c src/ui_keys.c \
       src/ui_mouse.c src/ui_notes.c src/ui_ssh.c src/ui_setup.c src/ui_tutorial.c src/ui_cmd.c src/ui_sync.c src/ui_help.c src/ui_attach.c src/ui_net.c
SRC  = src/main.c src/cli_inventory.c src/cli_net.c src/cli_work.c src/cli_sheets.c src/cli_db.c src/cli_secret.c src/cli_change.c src/cli_publish.c src/cli_spell.c src/cli_print.c src/cli_attach.c src/cli_capture.c src/cli_nmap.c src/cli_engage.c src/machine.c src/cli_ir.c src/cli_baseline.c src/cli_harden.c src/cli_patches.c src/cli_finding.c src/cli_findreport.c src/imports.c $(CORE) $(UI)
OBJ  = $(SRC:.c=.o)

cnotes: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

# Objects remember the flags that built them: switching between `make` and
# `make debug` (sanitizers) rebuilds everything instead of mixing the two.
BUILD_FLAGS = $(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS)
.build-flags: FORCE
	@echo '$(BUILD_FLAGS)' | cmp -s - $@ || echo '$(BUILD_FLAGS)' > $@
$(OBJ): .build-flags

# The UI needs the ncurses headers; say how to get them instead of failing
# with a bare "ncurses.h: No such file or directory".
$(UI:.c=.o): | check-deps

check-deps:
	@printf '#include <ncurses.h>\nint main(void){return 0;}\n' | \
	  $(CC) -x c -o /dev/null - $(LDFLAGS) $(LDLIBS) 2>/dev/null || { \
	  echo "cnotes needs the ncurses development files:"; \
	  echo "  Fedora/RHEL:   sudo dnf install ncurses-devel"; \
	  echo "  Debian/Ubuntu: sudo apt install libncurses-dev"; \
	  echo "  Arch:          sudo pacman -S ncurses"; \
	  echo "  macOS:         brew install ncurses"; \
	  exit 1; }

# Debug build with sanitizers: make debug
# Test builds also have the test hooks (CNOTES_TEST_CRASH, CNOTES_SYSCONFDIR),
# which a normal build leaves out.
debug: CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -O0 -g -fsanitize=address,undefined \
               -Werror=implicit-function-declaration -DCNOTES_TEST_HOOKS
debug: LDFLAGS += -fsanitize=address,undefined
debug: clean cnotes

# Unit tests (core only, sanitizers on), CLI tests, crash safety, policy: make test
test:
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -O0 -g -fsanitize=address,undefined \
	    -Werror=implicit-function-declaration \
	    -D_POSIX_C_SOURCE=200809L $(PLATFORM) -Isrc -o tests/unit tests/unit.c $(CORE)
	./tests/unit
	sh tests/test_core.sh
	CNOTES_NO_BUILD=1 sh tests/test_crash.sh
	CNOTES_NO_BUILD=1 sh tests/test_policy.sh

# Every suite there is, whatever fails: make check (about 25 minutes; see
# tests/all.sh to run only some)
check:
	sh tests/all.sh

# Release files from the committed tree (see docs/HACKING.md, Releasing):
# the source tarball, its SBOM (SPDX), and SHA256SUMS. make dist checks
# that every place naming the version agrees first.
DIST = cnotes-$(VERSION)
dist: check-version
	git archive --format=tar.gz --prefix=$(DIST)/ -o $(DIST).tar.gz HEAD
	python3 tools/sbom.py $(VERSION) $(DIST).tar.gz > $(DIST).spdx.json
	sha256sum $(DIST).tar.gz $(DIST).spdx.json > SHA256SUMS
	@echo; cat SHA256SUMS
	@echo "(the tarball's sha256 goes in packaging/arch/PKGBUILD and packaging/homebrew/cnotes.rb)"

check-version:
	@sh tools/check_version.sh

# make install [PREFIX=/usr/local] [DESTDIR=staging-dir]
install: cnotes
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)" "$(DESTDIR)$(ICONDIR)" \
	           "$(DESTDIR)$(BASHCOMPDIR)" "$(DESTDIR)$(ZSHCOMPDIR)"
	install -m 755 cnotes "$(DESTDIR)$(BINDIR)/cnotes"
	install -m 644 cnotes.1 "$(DESTDIR)$(MANDIR)/cnotes.1"
	install -m 644 docs/icon/cnotes.svg "$(DESTDIR)$(ICONDIR)/cnotes.svg"
	install -m 644 contrib/completion/cnotes.bash "$(DESTDIR)$(BASHCOMPDIR)/cnotes"
	install -m 644 contrib/completion/_cnotes "$(DESTDIR)$(ZSHCOMPDIR)/_cnotes"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/cnotes" "$(DESTDIR)$(MANDIR)/cnotes.1" \
	      "$(DESTDIR)$(ICONDIR)/cnotes.svg" "$(DESTDIR)$(BASHCOMPDIR)/cnotes" \
	      "$(DESTDIR)$(ZSHCOMPDIR)/_cnotes"

# Desktop reminders: task times and a morning summary (systemd user timer
# that checks every minute; no sudo):
#   make install-reminder [VAULT=~/notes] [REMIND_AT=08:00]
install-reminder:
	@BIN="$(BINDIR)/cnotes" VAULT="$(VAULT)" REMIND_AT="$(REMIND_AT)" sh tools/reminder.sh install

uninstall-reminder:
	@sh tools/reminder.sh uninstall

# Vim completion for [[links]], headings and tags (into your ~/.vim; no sudo):
#   make install-vim [VIMDIR=~/.vim]   (Neovim: VIMDIR=~/.local/share/nvim/site)
VIMDIR ?= $(HOME)/.vim
VIMPACK = $(VIMDIR)/pack/cnotes/start/cnotes
install-vim:
	@if [ "$$(id -u)" = 0 ] && [ -z "$(FORCE_ROOT)" ]; then \
	  echo "make install-vim: run it without sudo; it installs into your own ~/.vim"; exit 1; fi
	install -d "$(VIMPACK)/plugin" "$(VIMPACK)/autoload" "$(VIMPACK)/doc"
	install -m 644 contrib/vim/plugin/cnotes.vim "$(VIMPACK)/plugin/cnotes.vim"
	install -m 644 contrib/vim/autoload/cnotes.vim "$(VIMPACK)/autoload/cnotes.vim"
	install -m 644 contrib/vim/doc/cnotes.txt "$(VIMPACK)/doc/cnotes.txt"
	@if command -v vim >/dev/null 2>&1; then \
	  vim -Nu NONE -i NONE -es -c 'helptags $(VIMPACK)/doc' -c q || true; fi
	@echo "Vim completion installed in $(VIMPACK). In a note, type [[ to try it; :help cnotes"

uninstall-vim:
	rm -rf "$(VIMDIR)/pack/cnotes"

# Random notes through every parser, with sanitizers: make fuzz [ROUNDS=n SEED=n]
# A problem stops it with a report; fuzz-crash.md has the notes that caused it.
ROUNDS ?= 20000
fuzz:
	$(CC) -std=c11 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	    -fno-omit-frame-pointer -D_POSIX_C_SOURCE=200809L $(PLATFORM) -Isrc \
	    -o tests/fuzz tests/fuzz.c $(CORE)
	./tests/fuzz $(ROUNDS) $(SEED)

# Which lines the command-line, UI, ssh and mouse tests run: make coverage
# (needs gcov; pyte and tmux for the UI parts, which are skipped without them).
coverage:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=c11 -O0 -g --coverage -DCNOTES_TEST_HOOKS" LDFLAGS="--coverage" cnotes
	# the unit tests and a fuzz run count too: linked to the same objects
	$(CC) -std=c11 -O0 -g --coverage -D_POSIX_C_SOURCE=200809L $(PLATFORM) -Isrc -o tests/unit \
	    tests/unit.c $(CORE:.c=.o)
	./tests/unit
	$(CC) -std=c11 -O0 -g --coverage -D_POSIX_C_SOURCE=200809L $(PLATFORM) -Isrc -o tests/fuzz \
	    tests/fuzz.c $(CORE:.c=.o)
	./tests/fuzz 3000 1 >/dev/null
	CNOTES_NO_BUILD=1 sh tests/test_core.sh
	CNOTES_NO_BUILD=1 sh tests/test_crash.sh
	CNOTES_NO_BUILD=1 sh tests/test_policy.sh
	-python3 tests/drive_tui.py
	-python3 tests/test_access.py
	-python3 tests/test_sessions.py
	-python3 tests/test_ssh.py
	-python3 tests/test_mouse.py
	@gcov -n -o src $(SRC) 2>/dev/null | awk '/^File/{f=$$2; next} /^Lines/ && f {print f, $$2, $$3, $$4; f=""}' | \
	    tr -d "'" | sed 's/executed://' | sort -k2 -n
	@echo "per line: gcov -o src src/FILE.c, then read FILE.c.gcov (##### = never run)"

clean:
	rm -f $(OBJ) $(OBJ:.o=.d) cnotes tests/unit tests/fuzz .build-flags \
	    src/*.gcda src/*.gcno *.gcov fuzz-crash.md cnotes-*.tar.gz cnotes-*.spdx.json SHA256SUMS

-include $(OBJ:.o=.d)

.PHONY: check check-deps check-version dist debug test install uninstall install-reminder uninstall-reminder \
        install-vim uninstall-vim clean fuzz coverage FORCE
FORCE:
