# Security

## Reporting a vulnerability

Please report it privately, not in a public issue:
**[Report a vulnerability](https://github.com/rlaroseII/cnotes/security/advisories/new)**
(GitHub's private reporting, on the Security tab).

Say what you found, how to reproduce it (a small vault or config that
shows it is ideal), and what an attacker could do with it.

What happens next:

| When | What |
|---|---|
| within 7 days | you get an answer saying whether it is accepted as a vulnerability |
| within 30 days (severe ones sooner) | a fixed release, or a plan with a date if it needs longer |
| at the release | a GitHub security advisory (and a CVE where it warrants one), crediting you unless you prefer not |

Please give us until the fix is released, or 90 days, whichever is first,
before telling others.

## Supported versions

| Version | Security fixes |
|---|---|
| the latest minor release (1.x) | yes |
| the one before it | for 6 months after the latest came out |
| older | no: please upgrade |

Before 1.0, only the latest release is supported.

## What cnotes protects against

cnotes treats **a vault as untrusted**: you may open notes someone else
wrote (a shared folder, a cloned repository). Reading a vault, browsing it,
searching it and opening notes must never:

- run a command (a vault's `.obsidian` files cannot set the editor, the
  clipboard command, `ssh_command`, or anything else that runs);
- write outside the vault (paths in notes, templates, daily-note settings
  and journals are kept inside it, including past symbolic links to
  folders elsewhere);
- send escape sequences to your terminal (control characters from notes
  are shown as `?`, on screen and in command output; for command output
  this needs a C library that lets cnotes filter it, as glibc, macOS and
  the BSDs do; with musl, as on Alpine, use `--json` or a pipe in scripts);
- take unbounded time or memory (bounded nesting, file sizes, and regular
  expressions without back-references).

**Runbooks** (`!` beside `cnotes ssh`) send a note's commands to a session
only after showing every command in full and asking; a command with a
control character in it is refused. An administrator can turn `!` off
(`ssh_runbooks = off` in the policy below).

**Host notes** are checked before anything runs: each value (host, user,
port, key file, jump host, serial device and speed) must look like what it
is, none may start with `-`, a serial device must be under `/dev` with no
`..`, and each goes to the program as an argument of its own, never
through a shell. A shared vault can say where to connect, not what to run.

**Running a note's commands here.** With no session open, `!` runs a
code block on this computer as you, in the vault's folder. Nothing runs
until the box showing the exact commands has had its `y`, and a command
with a control character in it is refused, as for sessions; but a code
block in a vault someone else wrote is still their commands, so read the
box. `local_run = off` (in the policy, for everyone) turns it off.

**Snapshots, scans and certificates.** As with backups, a note only
names a snapshot (`snapshot: disk`); the command comes from cnotes or your
`snapshot_profile` settings, and a name is a-z 0-9 - _ (it names a folder),
so a shared vault cannot choose what runs. `cnotes certs` runs `openssl
s_client` and `openssl x509` with the host and port as arguments of their
own, checked to be a host and a port (nothing starting with `-`), never
through a shell. `cnotes scan` only opens TCP connections, sends nothing,
and is limited to a /16: sweep only networks you are allowed to.
`:runbook` runs a note's commands only after a `y` for each step, with the
same refusal of control characters as `!`, and only where `!` may run
(`ssh_runbooks`, `local_run`). Ticket ids and snippet names never become
paths outside their folders: an id is letters, digits, `. _ -`.

**The inventory** (`cnotes fanout`, `cnotes backup`) runs commands over ssh
on many hosts. The command for `fanout` is what you type; the one for
`backup` comes from a profile in your settings (or the built-in ones), and
a note only names the profile, so a shared vault cannot choose what runs.
Both use ssh with `BatchMode=yes`, never typing a password. Kept
configurations and output written into notes have secrets hidden as
recordings do (`backup_redact`, `ssh_redact`). The Sessions view checks
each host's port once a minute: plain TCP connections to what the host
notes name, nothing sent; `host_status = off` turns that off (a vault from
someone else can name hosts you would rather not touch).

**Telnet** sends everything, passwords included, unencrypted; cnotes says
so wherever it shows a telnet session. **RDP and VNC** viewers run as
separate programs in their own windows: cnotes keeps no passwords for
them, and cannot record them, so a policy that asks for recordings stops
them (and sftp) rather than letting them through unrecorded.

**Recordings and captures** (`cnotes ssh --record`, `c`) hide passwords,
private keys, access keys and tokens before saving (see `ssh_redact` in
`man cnotes`). This is a safety net, not a guarantee: a secret in a shape
no pattern knows is saved as it was shown.

**Trusted:** your own config file, the system's files in `/etc/cnotes`,
and the programs they name (your editor, `ssh_command`, `telnet_command`,
`serial_command`, `rdp_command`, `vnc_command`, the clipboard command),
which run as you.

**Out of scope:** someone who can already write your config file or run
programs as you; the security of the SSH servers you connect to; Obsidian
plugins; secrets you choose to write in your notes (cnotes does not
encrypt the vault: use full-disk encryption).

## For administrators

`/etc/cnotes/policy` fixes settings for everyone on a machine: the same
format as the config file, read last, so neither a user's config nor a
vault's `.obsidian` folder can change what it sets (`cnotes config` marks
them "set by the policy"). Lists such as `exclude` and `ssh_redact` add up,
so a policy can add patterns that no one can remove. A policy that cannot
be parsed stops cnotes rather than being skipped. For example:

    # /etc/cnotes/policy
    ssh_runbooks = off          # no sending commands from notes
    ssh_record = off            # sessions are never recorded
    ssh_redact_builtin = on     # hide secrets in captures
    install_offers = off        # setup shows install commands, never runs them

**Installing software.** `cnotes setup` (and the first start) checks the
programs the chosen features need and can install the missing ones. It
always shows the exact command first, runs it only when asked, and then
only through `sudo` in the open terminal (so sudo asks for the password,
and the system's sudo rules apply), or `brew` on macOS. With
`install_offers = off` it shows the command and leaves it to the
administrators.
    ssh_redact = (ticket-)[0-9]+
    protocols = ssh, serial, rdp   # no telnet, no VNC

`/etc/cnotes/config` holds defaults for everyone that each user can still
change. Packages built with another `SYSCONFDIR` use that instead of `/etc`.

Both files can name programs that every user then runs (`editor`,
`ssh_command`, the other `*_command` settings, `clipboard`), so, like sudo and sshd, cnotes reads them only
if they and their folder belong to root and only root can write them
(`chown root:root /etc/cnotes /etc/cnotes/*; chmod 755 /etc/cnotes;
chmod 644 /etc/cnotes/*`). Otherwise it stops and says what to fix.

## How it is checked

Every push runs the unit, command-line, terminal UI, crash-safety and
policy tests with AddressSanitizer and UndefinedBehaviorSanitizer, a fuzz
run of every parser, and CodeQL. Each release has a written audit (static
analysis, sanitizers, valgrind, a long fuzz run, a security review) and
ships with `SHA256SUMS`, an SBOM, and signed build attestations
(`gh attestation verify FILE --repo rlaroseII/cnotes`).
