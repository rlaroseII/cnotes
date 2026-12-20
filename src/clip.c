/*
 * The clipboard: a program for it if there is one (the setting, then the
 * desktop's usual ones), fed the text on its standard input. The command
 * is the setting's own words or a fixed one; the text never reaches a
 * shell's command line.
 */
#include "clip.h"
#include "util.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int cn_on_path(const char *cmd)
{
    const char *path = getenv("PATH");
    if (!path || !*cmd || strchr(cmd, '/'))
        return path && strchr(cmd, '/') ? access(cmd, X_OK) == 0 : 0;
    for (const char *p = path; *p; ) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        Buf f = {0};
        buf_add(&f, p, n);
        buf_adds(&f, "/");
        buf_adds(&f, cmd);
        int ok = access(f.s, X_OK) == 0;
        buf_free(&f);
        if (ok)
            return 1;
        p = e ? e + 1 : p + n;
    }
    return 0;
}

int cn_clip_copy(const Settings *s, const char *text, const char **via)
{
    const char *cmd = NULL;
    *via = NULL;
    if (s->clipboard[0])
        cmd = s->clipboard, *via = "your clipboard setting";
    else if (getenv("WAYLAND_DISPLAY") && cn_on_path("wl-copy"))
        cmd = "wl-copy", *via = "wl-copy";
    else if (getenv("DISPLAY") && cn_on_path("xclip"))
        cmd = "xclip -selection clipboard", *via = "xclip";
    else if (getenv("DISPLAY") && cn_on_path("xsel"))
        cmd = "xsel --clipboard --input", *via = "xsel";
    else if (cn_on_path("pbcopy") && !getenv("SSH_CONNECTION"))
        cmd = "pbcopy", *via = "pbcopy";    /* macOS, sitting at it */
    if (!cmd)
        return -1;
    Buf c = {0};                            /* grouped: its own > still works */
    buf_adds(&c, "{ ");
    buf_adds(&c, cmd);
    buf_adds(&c, "\n} >/dev/null 2>&1");
    fflush(stdout);
    FILE *f = popen(c.s, "w");
    buf_free(&c);
    if (!f)
        return -1;
    fwrite(text, 1, strlen(text), f);
    int rc = pclose(f);
    cn_log("copy %zu bytes with '%s' -> %d", strlen(text), cmd, rc);
    return rc == 0 ? 0 : -1;
}

/* The command to read back what `via` copied, to check before clearing. */
static const char *clip_paste(const char *via)
{
    if (!via)
        return NULL;
    if (!strcmp(via, "wl-copy"))
        return "wl-paste -n";
    if (!strcmp(via, "xclip"))
        return "xclip -o -selection clipboard";
    if (!strcmp(via, "xsel"))
        return "xsel --clipboard --output";
    if (!strcmp(via, "pbcopy"))
        return "pbpaste";
    return NULL;
}

int cn_clip_hold(const Settings *s, const char *text, int seconds, const char **via)
{
    if (cn_clip_copy(s, text, via) != 0)
        return -1;
    char *keep = xstrdup(text);
    const char *v = *via;
    pid_t pid = fork();
    if (pid != 0) {                         /* the parent returns at once */
        free(keep);
        return 0;
    }
    setsid();
    int null = open("/dev/null", O_RDWR);
    if (null >= 0) {
        dup2(null, 0);
        dup2(null, 1);
        dup2(null, 2);
        if (null > 2)
            close(null);
    }
    sleep((unsigned)seconds);
    const char *paste = clip_paste(v);
    int same = 1;
    if (paste) {
        FILE *f = popen(paste, "r");
        if (f) {
            char now[8192];
            size_t k = fread(now, 1, sizeof now - 1, f);
            now[k] = '\0';
            pclose(f);
            same = strlen(keep) == k && !memcmp(now, keep, k);
            memset(now, 0, sizeof now);
        }
    }
    if (same) {
        const char *v2;
        cn_clip_copy(s, "", &v2);
    }
    memset(keep, 0, strlen(keep));
    _exit(0);
}

void cn_clip_osc52(const char *s, Buf *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = strlen(s);
    buf_adds(out, "\033]52;c;");
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned char)s[i] << 16;
        if (i + 1 < n)
            v |= (unsigned char)s[i + 1] << 8;
        if (i + 2 < n)
            v |= (unsigned char)s[i + 2];
        char q[4] = { t[v >> 18 & 63], t[v >> 12 & 63],
                      i + 1 < n ? t[v >> 6 & 63] : '=', i + 2 < n ? t[v & 63] : '=' };
        buf_add(out, q, 4);
    }
    buf_adds(out, "\a");
}
