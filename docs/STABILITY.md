# What stays stable

From version 1.0, cnotes follows [semantic versioning](https://semver.org).
Scripts, editor plugins and other tools can rely on everything listed
under "Stable": within a major version (1.x) it only grows. Removing or
changing any of it needs a new major version (2.0), and is announced in
CHANGELOG.md at least one minor release before, with the old behaviour
still working and a warning on stderr where it is used.

## Stable

**Commands and options.** Every command, option and argument in
`cnotes --help` and the man page keeps its name and meaning. New commands
and options can be added.

**Exit codes.**

| Code | Meaning |
|---|---|
| 0 | it worked (`check`: no broken links) |
| 1 | it could not be done: a note not found, a file not written, `check` found broken links |
| 2 | the command line was wrong: a missing argument, an unknown option |

**`--json` output.** Every field listed in `tests/stable/json-shape.txt`
keeps its name, its type and its meaning. New fields can be added; read
fields by name and ignore ones you don't know. `make test` checks this
(`python3 tools/json_shape.py ./cnotes --check`).

**Settings.** Every key in the config file (`cnotes config` lists them)
keeps its name and the values it accepts. New keys and values can be
added. Defaults can change only in a minor release that says so in the
changelog, never in a patch release.

**Your notes.** cnotes reads and writes plain Markdown that Obsidian also
reads. What it writes into notes keeps its format: `[[links]]` or
Markdown links (as `link_style` says), frontmatter properties, task
lines with `[due:: ]` and `[repeat:: ]`, host notes (their `host`, `user`,
`port`, `identity`, `jump`, `x11`, `protocol`, `device`, `baud` and
`last_connected` properties, and the protocol names `ssh`, `telnet`,
`serial`, `rdp`, `vnc`) and their dated visits (`## DATE TIME`, which
cnotes may finish with ` – END (LENGTH…)` or ` (could not connect)` when the
session ends; read anything after the date and time as free text),
`.trash/`. A newer cnotes always reads what an older one wrote.

**Environment variables.** `CNOTES_VAULT`, `CNOTES_CONFIG`,
`CNOTES_EDITOR`, `CNOTES_LOG`, `CNOTES_SYNC_HOST` keep their meaning.

**System files.** `/etc/cnotes/config` and `/etc/cnotes/policy` (under
`SYSCONFDIR`) keep their place, format and order (see the man page).

**The Vim plugin's commands and mappings**, as `:help cnotes` lists them.

## Not stable

These can change in any release, so don't parse them:

- the terminal UI's layout, colours and status-line wording (its keys are
  stable as listed in the man page, but new ones can be added);
- the human-readable output of commands (use `--json` instead);
- `cnotes dump`, the log file's lines (`CNOTES_LOG`), error message wording;
- anything starting with `_` (such as `cnotes _ssh-log`), and the
  `CNOTES_SSH_*` variables cnotes ssh sets for itself;
- test-only variables (`CNOTES_NOW`, `CNOTES_NO_BUILD`, and in test builds
  `CNOTES_TEST_CRASH`, `CNOTES_SYSCONFDIR`);
- the journal files (`.cnotes-journal-*`) and temp files (`*.cnotes-tmp`)
  cnotes keeps in the vault while it changes notes.

## Releases

- **Patch (1.0.x):** fixes only. No new settings, no changed defaults.
- **Minor (1.x.0):** new features, commands, options, settings, JSON fields;
  deprecation notices.
- **Major (x.0.0):** may remove what was deprecated.

Security fixes go into the latest minor release, and into the one before
it for six months after a new minor release (see SECURITY.md).
