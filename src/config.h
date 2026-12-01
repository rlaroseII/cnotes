#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>

enum { NEW_ROOT, NEW_FOLDER, NEW_CURRENT };

/*
 * Settings, built in three layers (later layers win, key by key):
 *   1. defaults (Obsidian's own defaults)
 *   2. the config file: $CNOTES_CONFIG, else $XDG_CONFIG_HOME/cnotes/config,
 *      else ~/.config/cnotes/config
 *   3. the vault's .obsidian/daily-notes.json, templates.json and app.json,
 *      for the keys those files actually contain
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
    int  ssh_record;             /* cnotes ssh records sessions */
    int  ssh_left;               /* the session left of the notes (else right) */
    int  mouse;                  /* the UI takes the mouse (Shift+drag: the terminal's) */
    int  markdown_links;         /* new links as [text](Note.md), not [[Note]] */
    int  auto_reload;            /* the UI reloads when files change on disk */
    char exclude[2048];          /* excluded files: patterns, one per line
                                  * ("Archive/" a path start, "/regex/") */
    char config_path[1024];      /* config file that was read, "" if none */
    int  obsidian;               /* the vault has a .obsidian folder */
} Settings;

/* How the preview shows a note's properties (Obsidian's "Properties in
 * document" option): a table at the top, not at all, or the YAML as is. */
enum { PROPS_VISIBLE, PROPS_HIDDEN, PROPS_SOURCE };

void settings_defaults(Settings *s);

/* Reads the config file. A missing file is fine unless it was named by
 * $CNOTES_CONFIG. Returns -1 with a message on a bad line. */
int settings_read_config(Settings *s, char *err, size_t errlen);

/* Applies <root>/.obsidian settings. Never fails; bad JSON is ignored. */
void settings_read_obsidian(Settings *s, const char *root);

/* Strips "./", leading and trailing '/' in place. */
void settings_norm_folder(char *f);

#endif
