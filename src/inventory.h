#ifndef INVENTORY_H
#define INVENTORY_H

/*
 * The host inventory: the host notes as a list of devices.
 *   - import: host notes from ~/.ssh/config, a CSV file, an Ansible INI
 *     inventory or an nmap XML scan;
 *   - choose hosts: by folder, #tag, name or all;
 *   - status: is each host answering on its session's port;
 *   - backup: a device's configuration kept as dated files beside its
 *     note, and the difference between two of them.
 * No ncurses here; the commands are in cli_inventory.c.
 */

#include <stddef.h>

#include "util.h"
#include "vault.h"

/* --- import -------------------------------------------------------------- */

/* A host to make a note for: its name, a folder under the hosts folder
 * (may be ""), and properties in order (keys lowercase). */
typedef struct {
    char name[256];
    char folder[200];
    StrVec keys, vals;
    StrVec tags;
    StrVec aliases;         /* other names for it (a scanned host's DNS names) */
} ImportHost;

typedef struct {
    ImportHost *items;
    size_t len, cap;
    StrVec problems;        /* lines it skipped, and why */
} ImportSet;

enum { IMPORT_SSH_CONFIG, IMPORT_CSV, IMPORT_ANSIBLE, IMPORT_NMAP };
/* "ssh-config", "csv", "ansible", "nmap" -> IMPORT_*, or -1. */
int inv_import_kind(const char *name);
/* Reads `text` as that kind of file into `out`. 0, or -1 if it is not one
 * at all (a message in out->problems). */
int inv_import(int kind, const char *text, ImportSet *out);
void inv_import_free(ImportSet *s);

/* Is `name` usable as a host note's name: letters, digits, . _ - @ and
 * spaces, not starting with . or -, at most 200 bytes? */
/* A host for the set (made if new; one per name), and a property on it
 * (key and value both non-empty, or nothing). For imports made in code. */
ImportHost *inv_add_host(ImportSet *s, const char *name);
void inv_set(ImportHost *h, const char *key, const char *val);

int inv_name_ok(const char *name);
/* `in` made into a usable name (what inv_name_ok refuses replaced or
 * dropped), at most n-1 bytes. */
void inv_name_of(const char *in, char *out, size_t n);
/* A folder under the hosts folder: names as above, joined by /. */
int inv_folder_ok(const char *folder);

/* The new note for a host: frontmatter with its properties (values quoted
 * as YAML needs) and tags, "# name", and, if it has a warranty date, a
 * task 30 days before it ends. Caller frees. */
char *inv_note_text(const ImportHost *h);
/* An existing note's text with the host's properties it lacks added (none
 * replaced). Sets *added to how many. Caller frees. */
char *inv_note_merge(const char *text, const ImportHost *h, int *added);
/* An existing note's text with the properties whose value differs from the
 * host's changed to it (lists, tags and empty values left alone); each
 * change, as "model: old -> new", into `changes`. Caller frees. */
char *inv_note_replace(const char *text, const ImportHost *h, StrVec *changes);

/* --- choosing hosts ------------------------------------------------------ */

/* The host notes (hosts_is_session) that any of `sel` picks: "all", a #tag,
 * a folder under the hosts folder ("lab" or "lab/"), or a host's name. The
 * vault indices, in name order, no repeats. A selector that picks nothing
 * is named in `unmatched`. */
void inv_select(const Vault *v, const char *folder, char *const *sel, size_t nsel,
                IdxVec *out, StrVec *unmatched);

/* --- status -------------------------------------------------------------- */

enum { PROBE_UNKNOWN, PROBE_UP, PROBE_CLOSED, PROBE_DOWN, PROBE_NONAME, PROBE_LOCAL };
typedef struct {
    char name[256];
    char host[256];
    int port;
    int state;              /* PROBE_* */
    int ms;                 /* how long the answer took */
    char why[120];          /* for down and no name: what happened */
} Probe;

/* Tries a TCP connection to every probe's host and port at once, each for
 * up to `timeout_ms`; fills state, ms and why. Probes with port 0 are
 * left as they are (a serial console: PROBE_LOCAL). */
void inv_probe(Probe *p, size_t n, int timeout_ms);
const char *inv_probe_word(int state);    /* "up", "closed", "down", ... */

/* When each host last answered: a state file per vault (cn_state_path).
 * inv_seen_load fills names/times; inv_seen_save writes them back. */
void inv_seen_load(const char *root, StrVec *names, StrVec *times);
void inv_seen_save(const char *root, const StrVec *names, const StrVec *times);
long long inv_seen_get(const StrVec *names, const StrVec *times, const char *name);
void inv_seen_set(StrVec *names, StrVec *times, const char *name, long long t);

/* --- configuration backups ----------------------------------------------- */

/* The command a backup profile runs: `profiles` (backup_profile settings,
 * "name: command" per line) first, then the built-in ones (ios, iosxe,
 * nxos, eos, asa, aruba: show running-config; junos; fortios; mikrotik).
 * NULL if there is none by that name. */
const char *inv_profile_command(const char *profiles, const char *name, Buf *scratch);
/* The built-in profiles, for listing. */
extern const char *const INV_PROFILES[];

/* A host's backups: hosts folder/configs/KEY/YYYY-MM-DD_HHMMSS.txt, as
 * vault-relative paths, oldest first. KEY is the host note's path under the
 * hosts folder ("lab/r1"), so hosts of the same name in two folders keep
 * apart. */
void inv_backups(const char *root, const char *folder, const char *key, StrVec *out);
/* The folder they go in (vault-relative). */
void inv_backup_dir(const char *folder, const char *key, char *out, size_t n);
/* The kept versions in a folder (vault-relative), YYYY-MM-DD_HHMMSS.txt,
 * oldest first. */
void inv_versions(const char *root, const char *rel_dir, StrVec *out);

/* --- snapshots: any command's output, kept when it changes --------------- */

/* The command a snapshot runs: `custom` (snapshot_profile settings) first,
 * then the built-in ones (disk, routes, listening, mounts, packages-rpm,
 * packages-deb, ios-routes, ios-interfaces, ios-neighbors). NULL if none. */
const char *inv_snapshot_command(const char *custom, const char *name, Buf *scratch);
extern const char *const INV_SNAPSHOTS[];
/* A snapshot's name: a-z 0-9 - _, 1 to 40 (it names a folder). */
int inv_snapshot_name_ok(const char *name);
/* Where a host's snapshots called `name` go: hosts/snapshots/KEY/NAME. */
void inv_snapshot_dir(const char *folder, const char *key, const char *name, char *out,
                      size_t n);

/* Text as it should be kept: \r\n made \n, trailing spaces and the
 * prompt-like last line ("router#") taken off, one newline at the end. */
char *inv_backup_clean(const char *text);

/* The difference between two texts, line by line (Myers), as a unified
 * diff with `context` lines around each change. Sets *added and *removed.
 * Empty when they are the same. Caller frees. */
char *inv_diff(const char *a, const char *b, const char *name_a, const char *name_b,
               int context, int *added, int *removed);

/* --- certificates (cnotes certs) ---------------------------------------- */

/* The first PEM certificate in openssl s_client's output. Caller frees;
 * NULL if there is none. */
char *inv_cert_pem(const char *s_client_out);
/* From openssl x509 -noout -enddate -subject -issuer: when it ends
 * (seconds since 1970, UTC), its subject and issuer. -1 if no end date. */
int inv_cert_parse(const char *x509, long long *not_after, char *subject, size_t sn,
                   char *issuer, size_t in);
/* A time (seconds since 1970, UTC) as YYYY-MM-DD. */
void inv_epoch_date(long long t, char *out, size_t n);

#endif
