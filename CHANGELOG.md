# Changelog

All notable changes to cnotes. Versions follow [semantic versioning](https://semver.org).

## [0.6.0] - 2026-11-27

First public release.

### Terminal interface
- Note list, Markdown preview (headings, bold, italic, code, lists, quotes,
  links) and backlinks and links panes.
- Quick switcher (`o` or `Ctrl-P`) that fuzzy-finds notes by title, folder or
  alias, and creates the note when nothing matches.
- Search (`/`) for text or `#tag`: matches are counted per note, highlighted
  in the preview, and the preview jumps to the first one.
- Tag pane (`t`), new notes (`n`), notes from templates (`N`), daily notes
  (`d`), rename with link updates (`R`), delete to the vault's trash (`D`),
  and a key help screen (`?`).
- Notes are edited in your own editor; with none set, nano is used if
  installed.

### Command line
- `list`, `search`, `links`, `backlinks`, `tags`, `daily`, `new`, `rename`,
  `delete`, `check` and `config`, all with `--json` output.
- `check` reports broken links with line numbers, and orphan notes; it exits
  1 when a link is broken, for use in git hooks.

### Obsidian compatibility
- Reads the vault's `.obsidian` settings for daily notes, templates, where new
  notes go and what deleting does.
- `[[Note]]`, `[[Note|alias]]`, `[[Note#Heading]]`, `[[folder/Note]]`, the
  table form `[[Note\|alias]]`, frontmatter tags and aliases, and links to
  attachments. Links inside code are ignored, as in Obsidian.
- Daily note names and template dates use moment.js date formats.

### Docs and packaging
- Beginner's guide (`docs/GUIDE.md`), man page, `make install`.
- CI on Ubuntu and Fedora runs unit, command-line, terminal UI and guide
  walkthrough tests with AddressSanitizer and UBSan.

### Known limits
- Markdown links of the form `[text](Note.md)` are not followed or updated.
- Case-insensitive matching is ASCII only.
- Wide characters (CJK, emoji) can misalign wrapping in the preview.

[0.6.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.0
