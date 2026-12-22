#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>

enum { NEW_ROOT, NEW_FOLDER, NEW_CURRENT };

/*
 * Settings, built in layers (later layers win, key by key):
 *   1. defaults (Obsidian's own defaults)
 *   2. the system's config file, /etc/cnotes/config: an organisation's
 *      defaults, which each user can change
 *   3. the user's config file: $CNOTES_CONFIG, else
 *      $XDG_CONFIG_HOME/cnotes/config, else ~/.config/cnotes/config
 *   4. the vault's .obsidian/daily-notes.json, templates.json and app.json,
 *      for the keys those files actually contain
 *   5. the system's policy, /etc/cnotes/policy: settings an administrator
 *      fixes; nothing before can change them (Settings.locked lists them)
 * Keys that may be given more than once (exclude, ssh_redact, backup_profile,
 * snapshot_profile) add up across
 * the layers, so a policy can add patterns but nobody can remove one.
 * Folders are stored without leading or trailing '/'; "" is the vault root.
 */
typedef struct {
    char vault[1024];            /* default vault directory */
    char editor[256];            /* overrides $VISUAL / $EDITOR */
    char clipboard[256];         /* command that copies stdin; empty: detect */
    char daily_folder[256];      /* "" = vault root */
    char daily_format[64];       /* moment.js pattern, e.g. YYYY-MM-DD */
    char daily_template[256];    /* template note, "" = none */
    char template_folder[256];
    char change_folder[256];         /* cnotes change: one note per change */
    char ticket_folder[256];         /* cnotes ticket: one note per ticket */
    char snippet_folder[256];        /* cnotes snip: canned replies */
    char attachment_folder[256];     /* new attachments: "/", "./", "./sub" or a folder;
                                        "": the top (Obsidian), else attachments */
    char date_format[64];        /* {{date}} in templates */
    char time_format[64];        /* {{time}} in templates */
    char new_note_template[256]; /* applied to every new note, "" = none */
    int  new_location;           /* NEW_ROOT, NEW_FOLDER or NEW_CURRENT */
    char new_folder[256];        /* used with NEW_FOLDER */
    int  delete_permanent;       /* 0: deleting moves notes to <vault>/.trash */
    int  remind_at;              /* morning summary, minutes after midnight */
    int  props_mode;             /* PROPS_VISIBLE, PROPS_HIDDEN or PROPS_SOURCE */
    int  line_numbers;           /* 1 on, 0 off, -1 not chosen (off; Vim keeps its own) */
    char ssh_folder[256];        /* cnotes ssh: a note per host in this folder */
    char ssh_command[256];       /* what cnotes ssh runs, "ssh" */
    char telnet_command[256];    /* the programs for the other protocols; */
    char serial_command[256];    /* "" picks the first installed of the */
    char rdp_command[256];       /* usual ones (picocom, xfreerdp, ...) */
    char vnc_command[256];
    char spell_lang[32];             /* spell: the dictionary (en_US); "": from LANG */
    char keepassxc_database[1024];   /* secret: keepassxc:ENTRY reads this .kdbx */
    char opener[256];            /* opens links and attachments; "": open (macOS),
                                  * else xdg-open with a desktop */
    int  protocols;              /* allowed: bit (1 << PROTO_*) for each */
    int  ssh_record;             /* cnotes ssh records sessions */
    int  ssh_left;               /* the session left of the notes (else right) */
    int  mouse;                  /* the UI takes the mouse (Shift+drag: the terminal's) */
    int  markdown_links;         /* new links as [text](Note.md), not [[Note]] */
    int  auto_reload;            /* the UI reloads when files change on disk */
    int  sync;                   /* sync = on: the UI syncs the vault by itself (cnotes sync) */
    char exclude[2048];          /* excluded files: patterns, one per line
                                  * ("Archive/" a path start, "/regex/") */
    int  theme;                  /* THEME_DEFAULT, THEME_COLORBLIND or THEME_MONO */
    int  theme_chosen;           /* set in a file (else NO_COLOR picks mono) */
    char keys[1024];             /* key remaps, "FROM TO" one per line (the UI reads them) */
    int  ssh_runbooks;           /* ! sends a note's commands to the session */
    int  ssh_capture;            /* c copies the session's screen into the note */
    int  ssh_redact_builtin;    /* hide passwords, keys, tokens in recordings, c */
    int  install_offers;        /* setup may offer to install missing programs */
    char ssh_redact[2048];       /* more patterns to hide, one per line */
    char backup_profiles[2048];  /* cnotes backup: "name: command", one per line */
    char snapshot_profiles[2048];   /* cnotes snapshot: "name: command", one per line */
    char nmap_profiles[2048];       /* cnotes nmap: "name: nmap arguments", one per line */
    char drift_ignore[4096];        /* cnotes drift: what may change, one pattern per line */
    char evidence_folder[256];      /* where tools' output files are kept (evidence) */
    char engagement[120];           /* set in an engagement vault: its name (marks the vault) */
    char credentials[300];          /* where loot is kept: local:PATH (age file) or host:NOTE */
    char age_identity[512];         /* the age identity file for the loot store (age -i) */
    int  backup_redact;          /* hide secrets in kept configurations */
    int  host_status;            /* S checks, every minute, which hosts answer */
    int  local_run;              /* ! with no session runs a note's commands here */
    char config_path[1024];      /* config file that was read, "" if none */
    char system_path[1024];      /* the system config file that was read, or "" */
    char policy_path[1024];      /* the policy file that was read, or "" */
    char locked[1024];           /* keys the policy sets: " key key ... " */
    int  obsidian;               /* the vault has a .obsidian folder */
} Settings;

/* How the preview shows a note's properties (Obsidian's "Properties in
 * document" option): a table at the top, not at all, or the YAML as is. */
enum { PROPS_VISIBLE, PROPS_HIDDEN, PROPS_SOURCE };

/* The terminal UI's colours: the usual ones; one that avoids telling red
 * from green and marks missing links in words too; or none at all. */
enum { THEME_DEFAULT, THEME_COLORBLIND, THEME_MONO };

void settings_defaults(Settings *s);

/* Reads the config file. A missing file is fine unless it was named by
 * $CNOTES_CONFIG. Returns -1 with a message on a bad line. */
int settings_read_config(Settings *s, char *err, size_t errlen);
/* Where the user's config file is ($CNOTES_CONFIG, else XDG_CONFIG_HOME or
 * ~/.config, /cnotes/config): 1, or 0 if there is nowhere (no HOME). */
int settings_user_path(char *out, size_t n);

/* Reads /etc/cnotes/config (the system's defaults; missing is fine).
 * Returns -1 with a message on a bad line. */
int settings_read_system(Settings *s, char *err, size_t errlen);

/* Applies <root>/.obsidian settings. Never fails; bad JSON is ignored. */
void settings_read_obsidian(Settings *s, const char *root);

/* Applies /etc/cnotes/policy last, and records its keys in s->locked.
 * Missing is fine; a bad line is an error (-1 with a message), since a
 * policy that cannot be read must not be quietly skipped. */
int settings_apply_policy(Settings *s, char *err, size_t errlen);

/* Did the policy set this key? */
int settings_locked(const Settings *s, const char *key);

/* Where the system's files are: /etc/cnotes (SYSCONFDIR/cnotes). */
const char *settings_sysdir(void);

/* The usual three: system, user, and (after the vault is known) .obsidian
 * then the policy. settings_load does all but .obsidian and the policy;
 * settings_finish does those two. */
int settings_load(Settings *s, char *err, size_t errlen);
int settings_finish(Settings *s, const char *root, char *err, size_t errlen);

/* Strips "./", leading and trailing '/' in place. */
void settings_norm_folder(char *f);

#endif
