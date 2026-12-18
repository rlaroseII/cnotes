/*
 * First-time setup without a screen: package managers, what each feature
 * needs and what it is called on each system, the install command, the
 * config file's lines, Obsidian's vaults and the editors that are here.
 */
#include "setup.h"
#include "config.h"
#include "json.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const PM_NAMES[PM_COUNT] = {
    [PM_NONE] = "", [PM_DNF] = "dnf", [PM_YUM] = "yum", [PM_APT] = "apt-get",
    [PM_ZYPPER] = "zypper", [PM_PACMAN] = "pacman", [PM_APK] = "apk", [PM_BREW] = "brew",
};

const char *setup_pm_name(int pm)
{
    return pm > PM_NONE && pm < PM_COUNT ? PM_NAMES[pm] : "";
}

static int on_path(const char *prog)
{
    if (!prog || !*prog)
        return 0;
    if (strchr(prog, '/'))
        return access(prog, X_OK) == 0;
    const char *path = getenv("PATH");
    if (!path)
        path = "/usr/bin:/bin";
    for (const char *p = path; ; ) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char full[1100];
        snprintf(full, sizeof full, "%.*s/%s", (int)(n ? n : 1), n ? p : ".", prog);
        struct stat st;
        if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && access(full, X_OK) == 0)
            return 1;
        if (!e)
            return 0;
        p = e + 1;
    }
}

int setup_pkg_manager(void)
{
#ifdef __APPLE__
    if (on_path("brew"))
        return PM_BREW;
#endif
    static const int order[] = { PM_DNF, PM_YUM, PM_APT, PM_ZYPPER, PM_PACMAN, PM_APK, PM_BREW };
    for (size_t i = 0; i < sizeof order / sizeof *order; i++)
        if (on_path(PM_NAMES[order[i]]))
            return order[i];
    return PM_NONE;
}

static const char *const FEAT_NAMES[FEAT_COUNT] = {
    [FEAT_SESSIONS] = "SSH sessions", [FEAT_SERIAL] = "Serial consoles",
    [FEAT_TELNET] = "Telnet (console servers)", [FEAT_RDP] = "Remote desktop (RDP)",
    [FEAT_VNC] = "VNC", [FEAT_CLIPBOARD] = "Copying to the clipboard",
    [FEAT_OPEN] = "Opening links and attachments", [FEAT_REMINDERS] = "Desktop reminders",
    [FEAT_CAPTURE] = "Packet captures", [FEAT_NETCHECK] = "Network checks",
};
static const char *const FEAT_WHY[FEAT_COUNT] = {
    [FEAT_SESSIONS] = "S, C, F and $: connections and a shell beside your notes, in tmux",
    [FEAT_SERIAL] = "a console cable to a switch, router or server",
    [FEAT_TELNET] = "console servers and older network gear",
    [FEAT_RDP] = "Windows desktops, in a window of their own",
    [FEAT_VNC] = "other remote desktops, in a window of their own",
    [FEAT_CLIPBOARD] = "y, Y and Ctrl-C put text on your desktop's clipboard",
    [FEAT_OPEN] = "Enter on a web link, PDF or image opens it",
    [FEAT_REMINDERS] = "a notification when a task is due, even with cnotes closed",
    [FEAT_CAPTURE] = ":capture and cnotes capture: tcpdump, here or on a host, kept in a note",
    [FEAT_NETCHECK] = ":trace, :dns and :http (ping and :port need nothing more)",
};

const char *setup_feature_name(int f)
{
    return f >= 0 && f < FEAT_COUNT ? FEAT_NAMES[f] : "";
}

const char *setup_feature_why(int f)
{
    return f >= 0 && f < FEAT_COUNT ? FEAT_WHY[f] : "";
}

/* Package names, as each system calls them (NULL: none known there). */
#define ALL(p) { [PM_DNF] = p, [PM_YUM] = p, [PM_APT] = p, [PM_ZYPPER] = p, \
                 [PM_PACMAN] = p, [PM_APK] = p, [PM_BREW] = p }
static const SetupNeed NEED_TMUX = { FEAT_SESSIONS, "tmux", ALL("tmux") };
static const SetupNeed NEED_SSH = { FEAT_SESSIONS, "ssh", {
    [PM_DNF] = "openssh-clients", [PM_YUM] = "openssh-clients", [PM_APT] = "openssh-client",
    [PM_ZYPPER] = "openssh-clients", [PM_PACMAN] = "openssh", [PM_APK] = "openssh-client",
    [PM_BREW] = "openssh" } };
static const SetupNeed NEED_SERIAL = { FEAT_SERIAL, "picocom tio minicom screen", ALL("picocom") };
static const SetupNeed NEED_TELNET = { FEAT_TELNET, "telnet", {
    [PM_DNF] = "telnet", [PM_YUM] = "telnet", [PM_APT] = "telnet", [PM_ZYPPER] = "telnet",
    [PM_PACMAN] = "inetutils", [PM_APK] = "busybox-extras", [PM_BREW] = "telnet" } };
static const SetupNeed NEED_RDP = { FEAT_RDP,
    "xfreerdp3 xfreerdp sdl-freerdp3 sdl-freerdp wlfreerdp3 wlfreerdp remmina", {
    [PM_DNF] = "freerdp", [PM_YUM] = "freerdp", [PM_APT] = "freerdp2-x11",
    [PM_ZYPPER] = "freerdp", [PM_PACMAN] = "freerdp", [PM_APK] = "freerdp",
    [PM_BREW] = "freerdp" } };
static const SetupNeed NEED_VNC = { FEAT_VNC, "vncviewer remmina", {
    [PM_DNF] = "tigervnc", [PM_YUM] = "tigervnc", [PM_APT] = "tigervnc-viewer",
    [PM_ZYPPER] = "tigervnc", [PM_PACMAN] = "tigervnc", [PM_APK] = "tigervnc",
    [PM_BREW] = "--cask tigervnc-viewer" } };
#ifndef __APPLE__                           /* (macOS: pbcopy and open, built in) */
static const SetupNeed NEED_WAYLAND = { FEAT_CLIPBOARD, "wl-copy", {
    [PM_DNF] = "wl-clipboard", [PM_YUM] = "wl-clipboard", [PM_APT] = "wl-clipboard",
    [PM_ZYPPER] = "wl-clipboard", [PM_PACMAN] = "wl-clipboard", [PM_APK] = "wl-clipboard" } };
static const SetupNeed NEED_X11 = { FEAT_CLIPBOARD, "xclip xsel", {
    [PM_DNF] = "xclip", [PM_YUM] = "xclip", [PM_APT] = "xclip", [PM_ZYPPER] = "xclip",
    [PM_PACMAN] = "xclip", [PM_APK] = "xclip" } };
static const SetupNeed NEED_OPEN = { FEAT_OPEN, "xdg-open", {
    [PM_DNF] = "xdg-utils", [PM_YUM] = "xdg-utils", [PM_APT] = "xdg-utils",
    [PM_ZYPPER] = "xdg-utils", [PM_PACMAN] = "xdg-utils", [PM_APK] = "xdg-utils" } };
#endif
static const SetupNeed NEED_TCPDUMP = { FEAT_CAPTURE, "tcpdump", ALL("tcpdump") };
static const SetupNeed NEED_MTR = { FEAT_NETCHECK, "mtr traceroute tracepath", {
    [PM_DNF] = "mtr", [PM_YUM] = "mtr", [PM_APT] = "mtr-tiny", [PM_ZYPPER] = "mtr",
    [PM_PACMAN] = "mtr", [PM_APK] = "mtr", [PM_BREW] = "mtr" } };
static const SetupNeed NEED_DIG = { FEAT_NETCHECK, "dig host nslookup", {
    [PM_DNF] = "bind-utils", [PM_YUM] = "bind-utils", [PM_APT] = "dnsutils",
    [PM_ZYPPER] = "bind-utils", [PM_PACMAN] = "bind", [PM_APK] = "bind-tools",
    [PM_BREW] = "bind" } };
static const SetupNeed NEED_CURL = { FEAT_NETCHECK, "curl", ALL("curl") };
static const SetupNeed NEED_NOTIFY = { FEAT_REMINDERS, "notify-send", {
    [PM_DNF] = "libnotify", [PM_YUM] = "libnotify", [PM_APT] = "libnotify-bin",
    [PM_ZYPPER] = "libnotify-tools", [PM_PACMAN] = "libnotify", [PM_APK] = "libnotify" } };

size_t setup_needs(int feature, const SetupNeed **out, size_t cap)
{
    const SetupNeed *list[3];
    size_t n = 0;
    switch (feature) {
    case FEAT_SESSIONS:
        list[n++] = &NEED_TMUX;
        list[n++] = &NEED_SSH;
        break;
    case FEAT_SERIAL:    list[n++] = &NEED_SERIAL; break;
    case FEAT_TELNET:    list[n++] = &NEED_TELNET; break;
    case FEAT_RDP:       list[n++] = &NEED_RDP; break;
    case FEAT_VNC:       list[n++] = &NEED_VNC; break;
#ifndef __APPLE__                               /* (macOS: pbcopy and open, built in) */
    case FEAT_CLIPBOARD: {
        const char *w = getenv("WAYLAND_DISPLAY");
        list[n++] = w && *w ? &NEED_WAYLAND : &NEED_X11;
        break;
    }
    case FEAT_OPEN:      list[n++] = &NEED_OPEN; break;
#endif
    case FEAT_REMINDERS: list[n++] = &NEED_NOTIFY; break;
    case FEAT_CAPTURE:   list[n++] = &NEED_TCPDUMP; break;
    case FEAT_NETCHECK:
        list[n++] = &NEED_MTR;
        list[n++] = &NEED_DIG;
        list[n++] = &NEED_CURL;
        break;
    default: break;
    }
    size_t k = 0;
    for (size_t i = 0; i < n && k < cap; i++)
        out[k++] = list[i];
    return k;
}

int setup_have_any(const char *progs)
{
    char word[128];
    for (const char *p = progs; p && *p; ) {
        while (*p == ' ')
            p++;
        size_t n = strcspn(p, " ");
        if (n && n < sizeof word) {
            memcpy(word, p, n);
            word[n] = '\0';
            if (on_path(word))
                return 1;
        }
        p += n;
    }
    return 0;
}

size_t setup_missing(int feature, const SetupNeed **out, size_t cap)
{
    const SetupNeed *all[4] = { NULL };
    size_t n = setup_needs(feature, all, 4), k = 0;
    for (size_t i = 0; i < n && k < cap; i++)
        if (!setup_have_any(all[i]->progs))
            out[k++] = all[i];
    return k;
}

int setup_install_argv(int pm, const char *pkgs, int root, StrVec *argv)
{
    if (pm <= PM_NONE || pm >= PM_COUNT || !pkgs || !*pkgs)
        return -1;
    if (!root && pm != PM_BREW)
        sv_push(argv, xstrdup("sudo"));
    switch (pm) {
    case PM_DNF: case PM_YUM: case PM_ZYPPER:
        sv_push(argv, xstrdup(PM_NAMES[pm]));
        sv_push(argv, xstrdup("install"));
        sv_push(argv, xstrdup("-y"));
        break;
    case PM_APT:
        sv_push(argv, xstrdup("apt-get"));
        sv_push(argv, xstrdup("install"));
        sv_push(argv, xstrdup("-y"));
        break;
    case PM_PACMAN:
        sv_push(argv, xstrdup("pacman"));
        sv_push(argv, xstrdup("-S"));
        sv_push(argv, xstrdup("--needed"));
        sv_push(argv, xstrdup("--noconfirm"));
        break;
    case PM_APK:
        sv_push(argv, xstrdup("apk"));
        sv_push(argv, xstrdup("add"));
        break;
    case PM_BREW:
        sv_push(argv, xstrdup("brew"));
        sv_push(argv, xstrdup("install"));
        break;
    }
    char word[128];
    for (const char *p = pkgs; *p; ) {
        while (*p == ' ')
            p++;
        size_t n = strcspn(p, " ");
        if (n && n < sizeof word) {
            memcpy(word, p, n);
            word[n] = '\0';
            sv_push(argv, xstrdup(word));
        }
        p += n;
    }
    return 0;
}

int setup_config_set(Buf *text, const char *key, const char *value)
{
    if (!*key || strpbrk(key, "\n\r= \t#") || strpbrk(value, "\n\r"))
        return -1;
    size_t kl = strlen(key);
    const char *s = text->s ? text->s : "";
    for (const char *line = s; *line; ) {
        const char *end = strchr(line, '\n');
        size_t ll = end ? (size_t)(end - line) : strlen(line);
        const char *p = line;
        while (p < line + ll && (*p == ' ' || *p == '\t'))
            p++;
        const char *q = p + kl;
        if ((size_t)(p - line) + kl <= ll && !strncmp(p, key, kl)) {
            while (q < line + ll && (*q == ' ' || *q == '\t'))
                q++;
            if (q < line + ll && *q == '=') {   /* this line sets it: replace */
                Buf out = {0};
                buf_add(&out, s, (size_t)(line - s));
                buf_adds(&out, key);
                buf_adds(&out, " = ");
                buf_adds(&out, value);
                buf_adds(&out, line + ll);
                buf_free(text);
                *text = out;
                return 0;
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (text->len && text->s && text->s[text->len - 1] != '\n')
        buf_adds(text, "\n");
    buf_adds(text, key);
    buf_adds(text, " = ");
    buf_adds(text, value);
    buf_adds(text, "\n");
    return 0;
}

void setup_obsidian_vaults(StrVec *out)
{
    const char *home = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME");
    char path[1200];
    if (!home || !*home)
        return;
#ifdef __APPLE__
    (void)x;
    snprintf(path, sizeof path, "%s/Library/Application Support/obsidian/obsidian.json", home);
#else
    if (x && *x)
        snprintf(path, sizeof path, "%s/obsidian/obsidian.json", x);
    else
        snprintf(path, sizeof path, "%s/.config/obsidian/obsidian.json", home);
#endif
    char *text = read_file(path);
    if (!text)
        return;
    JsonValue doc;
    if (json_parse(text, &doc) == 0) {
        const JsonValue *vaults = json_object_get(&doc, "vaults");
        for (size_t i = 0; vaults && vaults->type == JSON_OBJECT && i < vaults->len; i++) {
            const JsonValue *p = json_object_get(&vaults->items[i], "path");
            struct stat st;
            if (p && p->type == JSON_STRING && p->str && stat(p->str, &st) == 0 &&
                S_ISDIR(st.st_mode)) {
                int seen = 0;
                for (size_t k = 0; k < out->len && !seen; k++)
                    seen = !strcmp(out->items[k], p->str);
                if (!seen)
                    sv_push(out, xstrdup(p->str));
            }
        }
        json_value_free(&doc);
    }
    free(text);
}

void setup_editors(StrVec *out)
{
    const char *first[] = { getenv("VISUAL"), getenv("EDITOR") };
    static const char *const known[] = { "nano", "micro", "vim", "nvim", "emacs", "hx", "kak",
                                         "vi" };
    for (size_t i = 0; i < 2 + sizeof known / sizeof *known; i++) {
        const char *e = i < 2 ? first[i] : known[i - 2];
        if (!e || !*e)
            continue;
        char prog[256];                     /* "code -w": is code here? */
        snprintf(prog, sizeof prog, "%.*s", (int)strcspn(e, " \t"), e);
        if (!on_path(prog))
            continue;
        int seen = 0;
        for (size_t k = 0; k < out->len && !seen; k++)
            seen = !strcmp(out->items[k], e);
        if (!seen)
            sv_push(out, xstrdup(e));
    }
}

char *setup_state_file(const char *name)
{
    const char *x = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    Buf b = {0};
    if (x && *x) {
        buf_adds(&b, x);
    } else if (home && *home) {
        buf_adds(&b, home);
        buf_adds(&b, "/.local/state");
    } else {
        return NULL;
    }
    buf_adds(&b, "/cnotes/");
    buf_adds(&b, name);
    return buf_take(&b);
}

int setup_save(const char *vault, const char *editor, int mouse, int theme, int markdown,
               const char *daily, const char *when, char *err, size_t errlen)
{
    char path[1024];
    if (!settings_user_path(path, sizeof path)) {
        snprintf(err, errlen, "there is nowhere to keep settings: HOME is not set");
        return -1;
    }
    struct stat st;
    if (vault[0] && stat(vault, &st) != 0) {    /* a new vault: its folder */
        Buf probe = {0};
        buf_adds(&probe, vault);
        buf_adds(&probe, "/x");
        cn_mkdir_parents(probe.s);
        buf_free(&probe);
        if (stat(vault, &st) != 0 || !S_ISDIR(st.st_mode)) {
            snprintf(err, errlen, "could not make the folder %s: %s", vault, strerror(errno));
            return -1;
        }
    } else if (vault[0] && !S_ISDIR(st.st_mode)) {
        snprintf(err, errlen, "%s is a file, not a folder", vault);
        return -1;
    }
    char *old = read_file(path);
    Buf text = {0};
    if (old) {
        buf_adds(&text, old);
        free(old);
    } else {
        buf_adds(&text,
                 "# cnotes settings: one per line, key = value; # starts a comment.\n"
                 "# Every setting, with its default: cnotes config, and man cnotes (CONFIGURATION).\n"
                 "# Written by cnotes setup, which changes only the settings it asks about.\n\n");
    }
    static const char *const themes[] = { "default", "colorblind", "mono" };
    int bad = 0;
    if (vault[0])
        bad |= setup_config_set(&text, "vault", vault);
    if (editor[0])
        bad |= setup_config_set(&text, "editor", editor);
    bad |= setup_config_set(&text, "mouse", mouse ? "on" : "off");
    bad |= setup_config_set(&text, "theme", themes[theme >= 0 && theme < 3 ? theme : 0]);
    bad |= setup_config_set(&text, "link_style", markdown ? "markdown" : "wiki");
    if (daily[0])
        bad |= setup_config_set(&text, "daily_folder", daily);
    if (when[0])
        bad |= setup_config_set(&text, "remind_at", when);
    if (bad) {
        snprintf(err, errlen, "a setting has a line break in it");
        buf_free(&text);
        return -1;
    }
    cn_mkdir_parents(path);
    int rc = write_file_atomic(path, text.s, text.len);
    buf_free(&text);
    if (rc != 0) {
        snprintf(err, errlen, "could not write %s: %s", path, strerror(errno));
        return -1;
    }
    return 0;
}
