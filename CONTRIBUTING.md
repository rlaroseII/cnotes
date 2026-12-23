# Contributing to cnotes

Thank you for helping. Bug reports, fixes, documentation and ideas are all
welcome. This page says how to get a change merged quickly.

## Before you start

- **A bug:** open an issue with the bug form. A small vault (or the
  steps to make one) that shows it is the most useful thing you can give.
  Run with `CNOTES_LOG=/tmp/cnotes.log` and attach the log.
- **A feature:** open an issue first and say what you want to do and why,
  so we can agree on the shape before you write code. cnotes aims to stay
  small, fast, dependable and Obsidian-compatible; see ROADMAP.md for what
  is planned and what is deliberately left out.
- **A security problem:** never in a public issue. See SECURITY.md.

## Making a change

1. Read docs/HACKING.md: the map of the code, the rules that matter (only
   `src/ui_*.c` use ncurses; read a note from disk again before rewriting
   it; several notes at once go through a journal), and the checklists
   for a new setting, command or key.
2. Build and test:

       make CFLAGS="-Wall -Wextra -Wpedantic -Werror -O2 -g"
       make test                      # unit, CLI, crash safety, policy (sanitizers on)
       sh tests/all.sh drive_tui help # the suites you touched, by name
       make check                     # all of them, before you send it

   CI runs every suite on Ubuntu and Fedora, the main ones on Alpine and
   macOS, plus CodeQL.
3. Add a test that fails without your change and passes with it.
4. Update the docs the change touches: the man page (`cnotes.1`), README,
   docs/GUIDE.md if people will use it, and CHANGELOG.md's "Unreleased"
   section, written for users.
5. Keep compatibility (docs/STABILITY.md): commands, options, exit codes,
   settings and `--json` fields only grow within a major version. `make
   test` checks the `--json` shape.

## Style

C11 plus POSIX 2008, four-space indent, no tabs, lines under 100
characters. Small functions with a comment saying what they promise, in
plain words. No new dependencies beyond the C library and ncurses without
discussing it first. Commit messages say what changed and why, in a
sentence a user could read.

## Licence

cnotes is MIT licensed (LICENSE). By sending a change you agree that it
is released under the same licence, and you confirm you have the right to
contribute it.

## Conduct

Be kind and assume good faith. Discuss the work, not the person.
Harassment, insults and personal attacks are not welcome in issues, pull
requests or anywhere else in the project; the maintainer may remove such
comments and block those who make them. Report a problem privately to the
maintainer through GitHub.
