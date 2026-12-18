#ifndef SETUP_H
#define SETUP_H

#include "util.h"

/*
 * First-time setup's pieces that need no screen: which package manager the
 * computer has, which programs each feature needs and what they are called
 * there, the command that installs them, and changing one setting in a
 * config file's text without disturbing the rest of it.
 */

enum { PM_NONE, PM_DNF, PM_YUM, PM_APT, PM_ZYPPER, PM_PACMAN, PM_APK, PM_BREW, PM_COUNT };

/* The package manager here: Homebrew on macOS, else the first of dnf, yum,
 * apt-get, zypper, pacman, apk on the PATH; PM_NONE if none. */
int setup_pkg_manager(void);
const char *setup_pm_name(int pm);            /* "dnf", "apt", ... "" */

/* What a feature needs. */
enum { FEAT_SESSIONS, FEAT_SERIAL, FEAT_TELNET, FEAT_RDP, FEAT_VNC, FEAT_CLIPBOARD,
       FEAT_OPEN, FEAT_REMINDERS, FEAT_CAPTURE, FEAT_NETCHECK, FEAT_COUNT };
typedef struct {
    int feature;
    const char *progs;       /* any one of these, space-separated: "tmux" */
    const char *pkg[PM_COUNT]; /* its package for each manager; NULL: none known */
} SetupNeed;

const char *setup_feature_name(int feature);  /* "SSH sessions" */
const char *setup_feature_why(int feature);   /* what it is for, one line */
/* The feature's needs on this computer (the clipboard's follow Wayland or
 * X11; macOS has its own for some): up to `cap` into `out`, how many. */
size_t setup_needs(int feature, const SetupNeed **out, size_t cap);
/* Is one of `progs` (space-separated) on the PATH? */
int setup_have_any(const char *progs);
/* The same, only those that are missing here. */
size_t setup_missing(int feature, const SetupNeed **out, size_t cap);

/* The command that installs `pkgs` (space-separated) with `pm`, with sudo
 * in front unless `root` (or Homebrew, which must not run as root):
 * appended to `argv`. 0, or -1 for PM_NONE. */
int setup_install_argv(int pm, const char *pkgs, int root, StrVec *argv);

/* Sets `key = value` in the config file's text: the line that sets it now
 * (not a comment) is replaced, else the setting is added at the end. Other
 * lines, comments and blank lines stay as they were. -1 if the key or value
 * would not fit on one line. */
int setup_config_set(Buf *text, const char *key, const char *value);

/* The vaults Obsidian knows on this computer (from its obsidian.json),
 * folders that exist, appended to `out`. */
void setup_obsidian_vaults(StrVec *out);

/* Terminal editors that are installed, in a sensible order ($VISUAL and
 * $EDITOR first, then nano, micro, vim, nvim, emacs, hx, kak), each once:
 * appended to `out`. */
void setup_editors(StrVec *out);

/* Setup's answers into the user's config file (made if it is not there,
 * with a word on what it is; otherwise only these settings change), and
 * the vault's folder if it is new. 0, or -1 with a message. */
int setup_save(const char *vault, const char *editor, int mouse, int theme, int markdown,
               const char *daily, const char *when, char *err, size_t errlen);

/* $XDG_STATE_HOME/cnotes/NAME (else ~/.local/state/cnotes/NAME), or NULL.
 * Caller frees. */
char *setup_state_file(const char *name);

#endif
