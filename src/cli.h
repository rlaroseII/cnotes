#ifndef CLI_H
#define CLI_H
/* What the command-line commands share (main.c, cli_inventory.c). */
#include "config.h"
#include "util.h"
#include "vault.h"

typedef struct {
    const char *root;
    Settings *set;
    int json, dry, all, scheduled;
    int at;                 /* --at HH:MM for remind, minutes; -1 if not given */
    const char *tpl;
    int record;             /* --record 1, --no-record 0, else -1 */
    const char *pane;       /* --pane %N for sftp: split that tmux pane */
    int argc;               /* arguments after the command name */
    char **argv;
    /* the inventory's commands (cli_inventory.c) */
    const char *folder;     /* --folder: import into this folder */
    const char *command;    /* --command: what fanout and backup run */
    int jobs;               /* --jobs: at once (default 8) */
    int timeout;            /* --timeout: seconds, or 0 for the command's default */
    int csv, tsv;           /* --csv, --tsv: inventory and status as tables */
    int update;             /* --update: import adds to notes that exist */
    int no_note;            /* --no-note: fanout only prints */
    int dashdash;           /* where -- was, in argv (fanout's command), or -1 */
    /* the work log, tickets, snippets (cli_work.c) */
    const char *ticket;     /* --ticket ID: log to that ticket */
    int spent;              /* --spent: minutes, or 0 */
    int copy;               /* --copy: to the clipboard, not printed */
    int close, reopen;      /* --close, --reopen: a ticket */
    /* scan, snapshot, certs */
    const char *ports;      /* --ports 22,3389: what scan tries */
    int add;                /* --add: scan makes host notes for what answers */
    int names;              /* --names: scan looks up each answering address's name */
    int days;               /* --days: certs warns this many days before (30) */
    /* spreadsheets (cli_sheets.c) */
    const char *xlsx;       /* --xlsx FILE: the output as an Excel workbook */
    const char *from, *to;  /* --from, --to DATE: the timesheet's and report's days */
    int replace;            /* --replace: import changes values that differ too */
    int write;              /* --write: sql may change data */
    int save;               /* --save: sql keeps its rows in the note */
    const char *with;       /* --with HOST: snapshot-diff against another host's */
    int check;              /* --check: secret only asks whether the manager has it */
    const char *title;      /* --title TEXT: a change's title */
    /* print (cli_print.c) */
    const char *printer;    /* --printer NAME */
    int copies;             /* --copies N (1-99), or 0 */
    int plist;              /* --list: the printers */
    const char *lines;      /* --lines A-B: only these lines of the note */
    int browser;            /* --browser: a page that prints itself */
    /* attach (cli_attach.c) */
    int clipboard;          /* --clipboard: the clipboard's picture or files */
    int print;              /* --print: copy them, print the links, leave the note */
} Ctx;

typedef int (*CmdFn)(const Ctx *c, const Vault *v);

/* The ssh command for a session: ssh_command's words, then `args`; plain
 * ssh gets a ConnectTimeout unless one is set (main.c). */
void ssh_argv(const Ctx *c, const StrVec *args, StrVec *cmd);

/* cli_inventory.c */
int cmd_import(const Ctx *c, const Vault *v);
int cmd_status(const Ctx *c, const Vault *v);
int cmd_inventory(const Ctx *c, const Vault *v);
int cmd_fanout(const Ctx *c, const Vault *v);
int cmd_backup(const Ctx *c, const Vault *v);
int cmd_backups(const Ctx *c, const Vault *v);
int cmd_backup_diff(const Ctx *c, const Vault *v);
int cmd_scan(const Ctx *c, const Vault *v);
int cmd_snapshot(const Ctx *c, const Vault *v);
int cmd_snapshots(const Ctx *c, const Vault *v);
int cmd_snapshot_diff(const Ctx *c, const Vault *v);
int cmd_certs(const Ctx *c, const Vault *v);

/* cli_sheets.c */
/* Runs `fn` with --json and writes what it printed as a workbook to c->xlsx. */
int xlsx_command(const Ctx *c, const Vault *v, const char *name, CmdFn fn);
/* inventory --template FILE: a blank sheet with the columns import reads. */
int inventory_template(const Ctx *c, const char *path);
int cmd_report(const Ctx *c, const Vault *v);
int cmd_timesheet(const Ctx *c, const Vault *v);
int cmd_table(const Ctx *c, const Vault *v);
/* subnet --xlsx FILE (no vault). */
int xlsx_subnet(int argc, char **argv, int split, const char *path);

/* cli_db.c */
int cmd_handoff(const Ctx *c, const Vault *v);
int cmd_change(const Ctx *c, const Vault *v);
int cmd_publish(const Ctx *c, const Vault *v);
int cmd_spell(const Ctx *c, const Vault *v);
/* cli_print.c */
int cmd_print(const Ctx *c, const Vault *v);
int cmd_attach(const Ctx *c, const Vault *v);
int cmd_changes(const Ctx *c, const Vault *v);
/* cli_inventory.c: a host's newest kept configuration and snapshots:
 * kinds "configuration", "snapshot NAME", and their vault-relative files */
void inv_kept_newest(const Ctx *c, const Vault *v, const Note *n, StrVec *kinds,
                     StrVec *paths);
/* cli_inventory.c: what of a host's backups and snapshots changed after
 * `since` (YYYY-MM-DD_HHMMSS): "configuration", "snapshot NAME" */
void inv_changes_since(const Ctx *c, const Vault *v, const Note *n, const char *since,
                       StrVec *out);
int cmd_secret(const Ctx *c, const Vault *v);
/* ssh's askpass (cli_secret.c): CNOTES_ASKPASS is the secret's reference */
int secret_askpass(const Settings *s, const char *prompt);
int secret_fetch(const Settings *s, const char *ref, int tty, char *buf, size_t n,
                 char *err, size_t errlen);
int cmd_sql(const Ctx *c, const Vault *v);
int cmd_import_schema(const Ctx *c, const Vault *v);
/* A database note's snapshot `name` (schema, tables): its client's command
 * in argv. 0; 1 if `n` is not a database's note; -1 with why. */
int db_snapshot_argv(const Note *n, const char *name, const char *root, StrVec *argv,
                     char *why, size_t wl);
/* Runs argv with no terminal for up to `timeout` seconds; stdout and stderr
 * apart. Its exit status, -2 if it took too long, -1 if it could not run. */
int db_run(char *const argv[], int timeout, Buf *out, Buf *errs);

/* cli_work.c */
int cmd_log(const Ctx *c, const Vault *v);
int cmd_ticket(const Ctx *c, const Vault *v);
int cmd_tickets(const Ctx *c, const Vault *v);
int cmd_snip(const Ctx *c, const Vault *v);

/* cli_net.c: no vault, no settings; `split`: --split N, or 0 */
int cmd_subnet(int argc, char **argv, int json, int split);
/* cli_capture.c: packet captures and the network checks */
int cmd_capture(const Ctx *c, const Vault *v);
int cmd_nmap(const Ctx *c, const Vault *v);
int cmd_jobs(const Ctx *c, const Vault *v);
int cmd_engagement(const Ctx *c, const Vault *v);
int cmd_loot(const Ctx *c, const Vault *v);
/* nmap's XML files into host notes (cnotes import nmap FILE...). */
int cmd_import_nmap(const Ctx *c, const Vault *v, int nfiles, char **files);
/* Other tools' output into host notes by address (masscan, naabu, nuclei,
 * httpx, ffuf, testssl, nessus, burp, nikto, ...). */
int cmd_import_tool(const Ctx *c, const Vault *v, const char *tool, int nfiles, char **files);
/* cli_engage.c, shared with cases: a name for a vault's folder, and a file
 * (its folders made) in `dir`. */
int engage_name_ok(const char *s);
int engage_write(const char *dir, const char *rel, const char *text);
/* cli_ir.c */
int cmd_ir(const Ctx *c, const Vault *v);
int cmd_case(const Ctx *c, const Vault *v);
/* cli_baseline.c */
int cmd_baseline(const Ctx *c, const Vault *v);
int cmd_drift(const Ctx *c, const Vault *v);
/* cli_harden.c */
int cmd_harden(const Ctx *c, const Vault *v);
/* cli_patches.c: the security updates that wait, per host and for all */
int cmd_patches(const Ctx *c, const Vault *v);
/* cli_finding.c: findings and their report; cvss needs no vault */
int cmd_findings(const Ctx *c, const Vault *v);
int cmd_finding(const Ctx *c, const Vault *v);
int cmd_cvss(int argc, char **argv, int json);
size_t findings_count(const Vault *v, size_t *open);    /* for the case and the engagement */
/* Is `name` an nmap profile (built in, or nmap_profile in the settings)? */
int nmap_is_profile(const Settings *s, const char *name);
int cmd_net(const Ctx *c, const Vault *v);

#endif
