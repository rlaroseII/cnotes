# Roadmap

Where cnotes is going, and what it deliberately leaves out. Ideas are
welcome as issues; this page changes as they come in.

## The aim

A terminal note-taker that is small, fast, dependable and compatible with
Obsidian vaults: your notes stay plain Markdown files that any editor,
Obsidian, git or a sync tool can share. It runs as you, on your machine,
and never touches the network on its own.

## 1.x: what's left

1.0 shipped (v1.0.0 to v1.2.0 are tagged). What makes it something an IT
department can approve, and what is still open:

- [x] Packages (RPM, .deb, Arch, Homebrew), signed release builds,
      checksums and an SBOM; a written promise of what stays compatible
- [x] Crash-safe writes: folders flushed, multi-note changes journaled and
      finished after a crash
- [x] A security policy, CodeQL, secret redaction for SSH recordings, and
      a system policy file administrators control
- [x] macOS and musl builds in CI; colour-blind and no-colour themes; key
      remapping; tested at 100,000 notes
- [ ] A Fedora COPR repository and an Ubuntu PPA, so `dnf upgrade` and
      `apt upgrade` bring new versions
- [ ] The macOS CI job green and made blocking
- [ ] A second maintainer with commit rights

## Later

Being considered; nothing here is promised:

- Splitting the remaining long functions (`main`, `links_mentions`,
  `ops_rename`, `search_complete`, `cmd_check`)
- An index kept on disk, if vaults well past 100,000 notes need faster
  loading (today: 1.25 s at 100,000)
- Task reminders on macOS (launchd) as well as Linux (systemd)
- Translations of the interface

## Left out on purpose

- **A graphical interface.** The core (everything but `src/ui_*.c`) has no
  terminal code, so someone could build one on it; cnotes itself stays in
  the terminal.
- **Plugins, Canvas, Dataview queries.** They would make cnotes large and
  fragile. cnotes reads and keeps such files, but does not run them.
- **Its own sync, accounts or cloud.** Use git, Syncthing, Obsidian Sync
  or a shared folder; cnotes works with all of them.
- **Encrypting the vault.** Use full-disk encryption or an encrypted
  folder; doing crypto well is a project of its own.
- **Telemetry, update checks, or any network use of its own.**
