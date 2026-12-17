/*
 * Attachments (attach.h). Programs that read the clipboard are run with
 * fixed words (hosts_run); nothing from a note, a file name or the
 * clipboard reaches a shell.
 */
#define _XOPEN_SOURCE 700
#include "attach.h"
#include "clip.h"
#include "hosts.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void attach_folder(const Settings *s, const char *note_rel, char *out, size_t n)
{
    const char *f = s->attachment_folder;
    if (!f[0])
        f = s->obsidian ? "/" : "attachments";
    char dir[1024] = "";
    const char *slash = note_rel ? strrchr(note_rel, '/') : NULL;
    if (slash)
        snprintf(dir, sizeof dir, "%.*s", (int)(slash - note_rel), note_rel);
    Buf b = {0};
    buf_add(&b, "", 0);
    if (!strcmp(f, "/")) {
        ;                                   /* the top */
    } else if (!strncmp(f, "./", 2) || !strcmp(f, ".")) {
        buf_adds(&b, dir);                  /* the note's folder, or one in it */
        const char *sub = f[1] ? f + 2 : "";
        if (*sub && b.len)
            buf_adds(&b, "/");
        buf_adds(&b, sub);
    } else {
        buf_adds(&b, f + (*f == '/'));
    }
    Buf clean = {0};                        /* its folders: no empty ones, no . or .. */
    buf_add(&clean, "", 0);
    int up = 0;
    for (const char *p = b.s; *p; ) {
        size_t k = strcspn(p, "/");
        if (k == 2 && !strncmp(p, "..", 2))
            up = 1;
        else if (k && !(k == 1 && *p == '.')) {
            if (clean.len)
                buf_adds(&clean, "/");
            buf_add(&clean, p, k);
        }
        p += k + (p[k] == '/');
    }
    /* a folder outside the vault (a shared vault's settings could say so): no */
    snprintf(out, n, "%s", up ? "attachments" : clean.s);
    buf_free(&clean);
    buf_free(&b);
}

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned le16(const unsigned char *p) { return (unsigned)p[1] << 8 | p[0]; }
static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}
static long le32s(const unsigned char *p)
{
    unsigned long u = (unsigned long)p[3] << 24 | (unsigned long)p[2] << 16 |
                      (unsigned long)p[1] << 8 | p[0];
    return u > 0x7FFFFFFFul ? -(long)(0xFFFFFFFFul - u) - 1 : (long)u;
}

int attach_image_mem(const unsigned char *p, size_t n, char *kind, size_t kn, int *w, int *h)
{
    *w = *h = 0;
    if (kn)
        kind[0] = '\0';
    if (n >= 24 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8) && !memcmp(p + 12, "IHDR", 4)) {
        unsigned long pw = be32(p + 16), ph = be32(p + 20);
        *w = pw > 1000000 ? 0 : (int)pw;
        *h = ph > 1000000 ? 0 : (int)ph;
        snprintf(kind, kn, "PNG");
        return 1;
    }
    if (n >= 10 && (!memcmp(p, "GIF87a", 6) || !memcmp(p, "GIF89a", 6))) {
        *w = (int)le16(p + 6);
        *h = (int)le16(p + 8);
        snprintf(kind, kn, "GIF");
        return 1;
    }
    if (n >= 4 && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF) {
        snprintf(kind, kn, "JPEG");
        size_t i = 2;
        while (i + 9 < n) {                 /* markers, to the frame's size */
            if (p[i] != 0xFF) {
                i++;
                continue;
            }
            unsigned m = p[i + 1];
            if (m == 0xFF) {
                i++;
                continue;
            }
            if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
                i += 2;
                continue;
            }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                *h = (int)be16(p + i + 5);
                *w = (int)be16(p + i + 7);
                break;
            }
            if (m == 0xD9 || m == 0xDA)
                break;
            unsigned len = be16(p + i + 2);
            if (len < 2)
                break;
            i += 2 + len;
        }
        return 1;
    }
    if (n >= 30 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WEBP", 4)) {
        snprintf(kind, kn, "WebP");
        if (!memcmp(p + 12, "VP8X", 4)) {
            *w = (int)(1 + (p[24] | p[25] << 8 | p[26] << 16));
            *h = (int)(1 + (p[27] | p[28] << 8 | p[29] << 16));
        } else if (!memcmp(p + 12, "VP8L", 4) && p[20] == 0x2F) {
            unsigned long b = (unsigned long)p[21] | (unsigned long)p[22] << 8 |
                              (unsigned long)p[23] << 16 | (unsigned long)p[24] << 24;
            *w = (int)(1 + (b & 0x3FFF));
            *h = (int)(1 + ((b >> 14) & 0x3FFF));
        } else if (!memcmp(p + 12, "VP8 ", 4)) {
            *w = (int)(le16(p + 26) & 0x3FFF);
            *h = (int)(le16(p + 28) & 0x3FFF);
        }
        return 1;
    }
    if (n >= 26 && p[0] == 'B' && p[1] == 'M') {
        long bw = le32s(p + 18), bh = le32s(p + 22);
        *w = bw > 0 && bw < 1000000 ? (int)bw : 0;
        bh = bh < 0 ? -bh : bh;
        *h = bh > 0 && bh < 1000000 ? (int)bh : 0;
        snprintf(kind, kn, "BMP");
        return 1;
    }
    size_t k = 0;                           /* SVG: XML with an <svg near the top */
    while (k < n && k < 3 && p[k] >= 0x80)
        k++;                                /* (a byte-order mark) */
    while (k < n && isspace(p[k]))
        k++;
    if (k < n && p[k] == '<') {
        for (size_t i = k; i + 4 <= n && i < 2048; i++)
            if (!memcmp(p + i, "<svg", 4)) {
                snprintf(kind, kn, "SVG");
                return 1;
            }
    }
    return 0;
}

int attach_image_file(const char *path, char *kind, size_t kn, int *w, int *h)
{
    int fd = open(path, O_RDONLY | O_NOCTTY);
    if (fd < 0)
        return -1;
    unsigned char buf[65536];
    size_t got = 0;
    ssize_t r;
    while (got < sizeof buf && ((r = read(fd, buf + got, sizeof buf - got)) > 0 ||
                                (r < 0 && errno == EINTR)))
        if (r > 0)
            got += (size_t)r;
    close(fd);
    return attach_image_mem(buf, got, kind, kn, w, h);
}

static const char *ext_of(const char *name)
{
    const char *s = strrchr(name, '/');
    const char *d = strrchr(s ? s : name, '.');
    return d ? d + 1 : "";
}

int attach_is_embedded(const char *name)
{
    static const char *const shown[] = {
        "png", "jpg", "jpeg", "gif", "webp", "bmp", "svg", "avif", "pdf",
        "mp3", "wav", "m4a", "ogg", "3gp", "flac", "webm", "mp4", "mkv", "mov", "ogv", NULL
    };
    const char *e = ext_of(name);
    for (int i = 0; shown[i]; i++)
        if (str_ieq(e, shown[i]))
            return 1;
    return 0;
}

void attach_clean_name(const char *name, char *out, size_t n)
{
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    size_t k = 0;
    for (const char *p = base; *p && k + 1 < n; p++) {
        unsigned char c = (unsigned char)*p;
        out[k++] = c < 0x20 || c == 0x7F || strchr("[]#^|\\", c) ? '-' : (char)c;
    }
    out[k] = '\0';
    while (k > 0 && (out[k - 1] == ' ' || out[k - 1] == '.'))
        out[--k] = '\0';                    /* (no trailing dots or spaces) */
    size_t lead = strspn(out, ". ");
    if (lead)
        memmove(out, out + lead, k - lead + 1);
    if (!out[0])
        snprintf(out, n, "attachment");
}

/* Is the file at `path` the same as data (or the file at src)? */
static int same_file(const char *path, const char *src, const void *data, size_t len)
{
    size_t n1 = 0, n2 = 0;
    char *a = read_file_len(path, &n1);
    int same = 0;
    if (a && data) {
        same = n1 == len && !memcmp(a, data, len);
    } else if (a) {
        char *b = read_file_len(src, &n2);
        same = b && n1 == n2 && !memcmp(a, b, n1);
        free(b);
    }
    free(a);
    return same;
}

/* Writes data (or src's bytes) to a new file at `path`, never over one that
 * is there: written aside, then linked in. 0; 1 if `path` is taken; -1. */
static int write_new(const char *path, const char *src, const void *data, size_t len)
{
    Buf tmp = {0};
    buf_adds(&tmp, path);
    buf_adds(&tmp, ".cnotes-tmp-XXXXXX");
    int fd = mkstemp(tmp.s);
    if (fd < 0) {
        buf_free(&tmp);
        return -1;
    }
    int ok = 1;
    if (data) {
        const char *p = data;
        for (size_t done = 0; done < len && ok; ) {
            ssize_t w = write(fd, p + done, len - done);
            if (w < 0 && errno == EINTR)
                continue;
            ok = w > 0;
            done += w > 0 ? (size_t)w : 0;
        }
    } else {
        int in = open(src, O_RDONLY | O_NOCTTY);
        struct stat st;
        ok = in >= 0 && fstat(in, &st) == 0 && S_ISREG(st.st_mode);
        char buf[65536];
        for (ssize_t r; ok && ((r = read(in, buf, sizeof buf)) != 0); ) {
            if (r < 0 && errno == EINTR)
                continue;
            if (r < 0) {
                ok = 0;
                break;
            }
            for (ssize_t done = 0; done < r && ok; ) {
                ssize_t w = write(fd, buf + done, (size_t)(r - done));
                if (w < 0 && errno == EINTR)
                    continue;
                ok = w > 0;
                done += w > 0 ? w : 0;
            }
        }
        if (in >= 0)
            close(in);
    }
    ok = ok && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    int rc = -1;
    if (ok) {
        if (link(tmp.s, path) == 0)
            rc = 0;
        else if (errno == EEXIST)
            rc = 1;
    }
    unlink(tmp.s);
    buf_free(&tmp);
    return rc;
}

int attach_put(const Vault *v, const char *folder, const char *name, const char *src,
               const void *data, size_t len, int dry_run, char *rel_out, size_t rn,
               int *copied, char *err, size_t en)
{
    *copied = 0;
    rel_out[0] = '\0';
    if (!data) {                            /* a file: one that is there, not a folder */
        struct stat st;
        if (stat(src, &st) != 0) {
            snprintf(err, en, "%s: %s", src, strerror(errno));
            return -1;
        }
        if (!S_ISREG(st.st_mode)) {
            snprintf(err, en, "%s is not a file", src);
            return -1;
        }
        char *real = realpath(src, NULL), *root = realpath(v->root, NULL);
        size_t rl = root ? strlen(root) : 0;
        if (real && root && !strncmp(real, root, rl) && real[rl] == '/') {
            snprintf(rel_out, rn, "%s", real + rl + 1);     /* in the vault: linked as is */
            free(real);
            free(root);
            return 0;
        }
        free(real);
        free(root);
    }
    char clean[256];
    attach_clean_name(name, clean, sizeof clean);
    const char *dot = strrchr(clean, '.');
    size_t stem = dot && dot != clean ? (size_t)(dot - clean) : strlen(clean);
    Buf dir = {0};
    buf_adds(&dir, v->root);
    if (folder && *folder) {
        buf_adds(&dir, "/");
        buf_adds(&dir, folder);
    }
    if (!dry_run) {
        Buf probe = {0};                    /* (cn_mkdir_parents makes a file's folders) */
        buf_adds(&probe, dir.s);
        buf_adds(&probe, "/x");
        cn_mkdir_parents(probe.s);
        buf_free(&probe);
    }
    if (!dry_run) {                         /* the folder is the vault's, not a link out */
        char *rd = realpath(dir.s, NULL), *rr = realpath(v->root, NULL);
        size_t rl = rr ? strlen(rr) : 0;
        int inside = rd && rr && !strncmp(rd, rr, rl) && (rd[rl] == '/' || !rd[rl]);
        free(rd);
        free(rr);
        if (!inside) {
            snprintf(err, en, "%s is not a folder inside the vault", folder && *folder ? folder
                     : ".");
            buf_free(&dir);
            return -1;
        }
    }
    int rc = -1;
    for (int k = 0; k < 1000; k++) {
        char as[300];
        if (k == 0)
            snprintf(as, sizeof as, "%s", clean);
        else
            snprintf(as, sizeof as, "%.*s %d%s", (int)stem, clean, k, clean + stem);
        Buf path = {0};
        buf_adds(&path, dir.s);
        buf_adds(&path, "/");
        buf_adds(&path, as);
        snprintf(rel_out, rn, "%s%s%s", folder && *folder ? folder : "",
                 folder && *folder ? "/" : "", as);
        struct stat st;
        int there = lstat(path.s, &st) == 0;
        if (there && S_ISREG(st.st_mode) && same_file(path.s, src, data, len)) {
            buf_free(&path);                /* the same file: used as it is */
            rc = 0;
            break;
        }
        if (there) {
            buf_free(&path);
            continue;
        }
        if (dry_run) {
            *copied = 1;
            buf_free(&path);
            rc = 0;
            break;
        }
        int w = write_new(path.s, src, data, len);
        buf_free(&path);
        if (w == 0) {
            *copied = 1;
            rc = 0;
            break;
        }
        if (w < 0) {
            snprintf(err, en, "could not write %s/%s: %s", folder && *folder ? folder : ".", as,
                     strerror(errno));
            break;
        }
    }
    if (rc != 0 && !err[0])
        snprintf(err, en, "too many files called %s", clean);
    buf_free(&dir);
    return rc;
}

/* `rel` (a vault path) as seen from the folder `from` ("" the top). */
static void rel_from(const char *from, const char *rel, Buf *out)
{
    const char *f = from, *r = rel;
    while (*f) {                            /* the folders both are in */
        size_t fn = strcspn(f, "/"), rn = strcspn(r, "/");
        if (!r[rn] || fn != rn || strncmp(f, r, fn) != 0)
            break;
        f += fn + (f[fn] == '/');
        r += rn + 1;
    }
    size_t ups = *f ? 1 : 0;
    for (const char *p = f; *p; p++)
        ups += *p == '/';
    for (size_t i = 0; i < ups; i++)
        buf_adds(out, "../");
    buf_adds(out, r);
}

void attach_link(const Vault *v, const char *note_rel, const char *rel, int markdown, Buf *out)
{
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    int bang = attach_is_embedded(rel);
    if (markdown) {
        char dir[1024] = "";
        const char *slash = strrchr(note_rel, '/');
        if (slash)
            snprintf(dir, sizeof dir, "%.*s", (int)(slash - note_rel), note_rel);
        Buf path = {0};
        buf_add(&path, "", 0);
        rel_from(dir, rel, &path);
        int paren = strpbrk(path.s, "()<>") != NULL;
        buf_adds(out, bang ? "![" : "[");
        if (!bang)
            buf_add(out, base, strlen(base) - strlen(ext_of(base)) - (*ext_of(base) ? 1 : 0));
        buf_adds(out, paren ? "](<" : "](");
        for (const char *p = path.s; *p; p++) {
            if (*p == ' ' && !paren)
                buf_adds(out, "%20");
            else
                buf_add(out, p, 1);
        }
        buf_adds(out, paren ? ">)" : ")");
        buf_free(&path);
        return;
    }
    int unique = 1;                         /* another file with its name: the path */
    for (size_t i = 0; i < v->attachments.len; i++) {
        const char *o = v->attachments.items[i], *ob = strrchr(o, '/');
        ob = ob ? ob + 1 : o;
        if (strcmp(o, rel) != 0 && str_ieq(ob, base))
            unique = 0;
    }
    buf_adds(out, bang ? "![[" : "[[");
    buf_adds(out, unique ? base : rel);
    buf_adds(out, "]]");
}

void attach_paste_name(time_t now, const char *ext, char *out, size_t n)
{
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf(out, n, "Pasted image %04d%02d%02d%02d%02d%02d.%s", tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, ext);
}

void attach_clip_free(ClipGot *got)
{
    buf_free(&got->data);
    sv_free(&got->files);
}

int attach_base64(const char *in, Buf *out)
{
    static const char abc[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned long acc = 0;
    int bits = 0, pad = 0;
    buf_add(out, "", 0);
    for (const char *p = in; *p; p++) {
        if (isspace((unsigned char)*p))
            continue;
        if (*p == '=') {
            pad++;
            continue;
        }
        const char *k = strchr(abc, *p);
        if (!k || pad)
            return -1;
        acc = (acc << 6 | (unsigned long)(k - abc)) & 0xFFFFFF;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            char c = (char)((acc >> bits) & 0xFF);
            buf_add(out, &c, 1);
        }
    }
    return pad > 2 ? -1 : 0;
}

/* The picture type to take from a list of the clipboard's types (one a
 * line), and its extension; or text/uri-list (files): 2; 0 for neither. */
static int pick_type(const char *types, char *type, size_t tn, char *ext, size_t en)
{
    static const char *const want[][2] = {
        { "image/png", "png" }, { "image/jpeg", "jpg" }, { "image/gif", "gif" },
        { "image/webp", "webp" }, { "image/bmp", "bmp" }, { "image/svg+xml", "svg" },
    };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
        for (const char *p = types; p && *p; ) {
            size_t n = strcspn(p, "\r\n");
            if (n == strlen(want[i][0]) && !strncmp(p, want[i][0], n)) {
                snprintf(type, tn, "%s", want[i][0]);
                snprintf(ext, en, "%s", want[i][1]);
                return 1;
            }
            p += n;
            p += strspn(p, "\r\n");
        }
    for (const char *p = types; p && *p; ) {
        size_t n = strcspn(p, "\r\n");
        if (n == 13 && !strncmp(p, "text/uri-list", 13))
            return 2;
        p += n;
        p += strspn(p, "\r\n");
    }
    return 0;
}

static int is_wsl(void)
{
    if (getenv("WSL_DISTRO_NAME") || getenv("WSL_INTEROP"))
        return 1;
    char *v = read_file("/proc/sys/kernel/osrelease");
    int yes = v && (strstr(v, "microsoft") || strstr(v, "Microsoft"));
    free(v);
    return yes;
}

/* A Windows path (C:\..., \\wsl$\...) as this system sees it, by wslpath. */
static char *from_windows(const char *w)
{
    if (!cn_on_path("wslpath"))
        return NULL;
    char *argv[] = { "wslpath", "-u", (char *)w, NULL };
    Buf out = {0};
    int rc = hosts_run(argv, &out);
    char *r = NULL;
    if (rc == 0 && out.s) {
        out.s[strcspn(out.s, "\r\n")] = '\0';
        if (out.s[0] == '/')
            r = xstrdup(out.s);
    }
    buf_free(&out);
    return r;
}

static int windows_path(const char *s)
{
    return (isalpha((unsigned char)s[0]) && s[1] == ':' && (s[2] == '\\' || s[2] == '/')) ||
           (s[0] == '\\' && s[1] == '\\');
}

/* file:///a/b%20c -> /a/b c (a host before the path is skipped). */
static char *from_uri(const char *u)
{
    const char *p = u + 7;
    if (*p != '/')
        p = strchr(p, '/');
    if (!p)
        return NULL;
    Buf b = {0};
    for (; *p; p++) {
        if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
            char hex[3] = { p[1], p[2], 0 };
            char c = (char)strtol(hex, NULL, 16);
            if (!c)
                break;
            buf_add(&b, &c, 1);
            p += 2;
        } else {
            buf_add(&b, p, 1);
        }
    }
    return buf_take(&b);
}

/* One pasted name to an absolute path of a file that exists, or NULL. */
static char *pasted_file(const char *w)
{
    char *path = NULL;
    if (!strncmp(w, "file://", 7))
        path = from_uri(w);
    else if (windows_path(w))
        path = from_windows(w);
    else if (w[0] == '~' && (w[1] == '/' || !w[1]) && getenv("HOME")) {
        Buf b = {0};
        buf_adds(&b, getenv("HOME"));
        buf_adds(&b, w + 1);
        path = buf_take(&b);
    } else {
        path = xstrdup(w);
    }
    if (!path)
        return NULL;
    struct stat st;
    char *real = stat(path, &st) == 0 && S_ISREG(st.st_mode) ? realpath(path, NULL) : NULL;
    free(path);
    return real;
}

int attach_pasted_paths(const char *text, StrVec *out)
{
    StrVec names = {0};
    for (const char *p = text; p && *p; ) {
        size_t n = strcspn(p, "\r\n");
        char *line = xstrndup(p, n);
        p += n;
        p += strspn(p, "\r\n");
        char *s = line + strspn(line, " \t");
        size_t l = strlen(s);
        while (l && (s[l - 1] == ' ' || s[l - 1] == '\t'))
            s[--l] = '\0';
        if (!*s) {
            free(line);
            continue;
        }
        if (*s == '\'' || *s == '"') {      /* 'one' 'two': each quoted */
            for (char *q = s; *q; ) {
                q += strspn(q, " \t");
                if (!*q)
                    break;
                char quote = *q;
                if (quote != '\'' && quote != '"') {
                    sv_push(&names, xstrdup(""));   /* (not all quoted: not paths) */
                    break;
                }
                char *e = strchr(q + 1, quote);
                if (!e) {
                    sv_push(&names, xstrdup(""));
                    break;
                }
                sv_push(&names, xstrndup(q + 1, (size_t)(e - q - 1)));
                q = e + 1;
            }
        } else if (windows_path(s)) {
            sv_push(&names, xstrdup(s));
        } else {                            /* a\ b: the space is the name's */
            Buf b = {0};
            buf_add(&b, "", 0);
            for (const char *q = s; *q; q++) {
                if (*q == '\\' && q[1])
                    q++;
                buf_add(&b, q, 1);
            }
            sv_push(&names, buf_take(&b));
        }
        free(line);
    }
    int all = names.len > 0;
    for (size_t i = 0; i < names.len && all; i++) {
        char *f = names.items[i][0] ? pasted_file(names.items[i]) : NULL;
        if (f)
            sv_push(out, f);
        else
            all = 0;
    }
    sv_free(&names);
    if (!all)
        sv_free(out);
    return all;
}

/* The lines of a text/uri-list (comments skipped), as files that exist. */
static void uri_files(const char *list, StrVec *out)
{
    for (const char *p = list; *p; ) {
        size_t n = strcspn(p, "\r\n");
        char *line = xstrndup(p, n);
        p += n;
        p += strspn(p, "\r\n");
        if (line[0] && line[0] != '#' && !strncmp(line, "file://", 7)) {
            char *f = pasted_file(line);
            if (f)
                sv_push(out, f);
        }
        free(line);
    }
}

/* Reads the clipboard with a program whose words list its types (`list`)
 * and give one type's bytes (`get`, the type put where "TYPE" is). */
static int from_program(char *const list[], char *const get[], const char *via, ClipGot *got,
                        char *err, size_t en)
{
    Buf types = {0};
    int rc = hosts_run(list, &types);
    if (rc != 0 || !types.s) {
        buf_free(&types);
        snprintf(err, en, "the clipboard is empty");
        return 0;
    }
    char type[40], ext[8];
    int k = pick_type(types.s, type, sizeof type, ext, sizeof ext);
    buf_free(&types);
    if (!k) {
        snprintf(err, en, "the clipboard holds text, not a picture or a file");
        return 0;
    }
    char *argv[16];
    int i = 0;
    for (; i < 15 && get[i]; i++)
        argv[i] = !strcmp(get[i], "TYPE") ? (k == 2 ? "text/uri-list" : type) : get[i];
    argv[i] = NULL;
    Buf data = {0};
    rc = hosts_run(argv, &data);
    snprintf(got->via, sizeof got->via, "%s", via);
    if (rc != 0 || !data.len) {
        buf_free(&data);
        snprintf(err, en, "%s gave nothing for %s", via, k == 2 ? "the files" : type);
        return 0;
    }
    if (k == 2) {
        uri_files(data.s, &got->files);
        buf_free(&data);
        if (!got->files.len) {
            snprintf(err, en, "the files on the clipboard are not here");
            return 0;
        }
        return 2;
    }
    got->data = data;
    snprintf(got->ext, sizeof got->ext, "%s", ext);
    return 1;
}

/* Windows' clipboard, from WSL: PowerShell says PNG:<base64>, FILE:<path>
 * lines, or NONE. */
static const char PS_SCRIPT[] =
    "Add-Type -AssemblyName System.Windows.Forms,System.Drawing;"
    "$c=[System.Windows.Forms.Clipboard];"
    "if($c::ContainsImage()){$m=New-Object System.IO.MemoryStream;"
    "$c::GetImage().Save($m,[System.Drawing.Imaging.ImageFormat]::Png);"
    "'PNG:'+[Convert]::ToBase64String($m.ToArray())}"
    "elseif($c::ContainsFileDropList()){foreach($f in $c::GetFileDropList()){'FILE:'+$f}}"
    "else{'NONE'}";

static int from_windows_clipboard(ClipGot *got, char *err, size_t en)
{
    char *argv[] = { "powershell.exe", "-NoProfile", "-NonInteractive", "-STA", "-Command",
                     (char *)PS_SCRIPT, NULL };
    Buf out = {0};
    int rc = hosts_run(argv, &out);
    snprintf(got->via, sizeof got->via, "PowerShell");
    if (rc != 0 || !out.s) {
        buf_free(&out);
        snprintf(err, en, "PowerShell could not read the Windows clipboard");
        return 0;
    }
    int k = 0;
    if (!strncmp(out.s, "PNG:", 4)) {
        out.s[strcspn(out.s, "\r\n")] = '\0';
        if (attach_base64(out.s + 4, &got->data) == 0 && got->data.len) {
            snprintf(got->ext, sizeof got->ext, "png");
            k = 1;
        }
    } else {
        for (const char *p = out.s; *p; ) {
            size_t n = strcspn(p, "\r\n");
            if (n > 5 && !strncmp(p, "FILE:", 5)) {
                char *w = xstrndup(p + 5, n - 5);
                char *f = pasted_file(w);
                if (f)
                    sv_push(&got->files, f);
                free(w);
            }
            p += n;
            p += strspn(p, "\r\n");
        }
        k = got->files.len ? 2 : 0;
    }
    if (!k)
        snprintf(err, en, "the Windows clipboard holds text, not a picture or a file");
    buf_free(&out);
    return k;
}

int attach_clipboard(ClipGot *got, char *err, size_t en)
{
    memset(got, 0, sizeof *got);
    err[0] = '\0';
    if (getenv("WAYLAND_DISPLAY") && cn_on_path("wl-paste")) {
        char *list[] = { "wl-paste", "--list-types", NULL };
        char *get[] = { "wl-paste", "--no-newline", "--type", "TYPE", NULL };
        return from_program(list, get, "wl-paste", got, err, en);
    }
    if (getenv("DISPLAY") && cn_on_path("xclip")) {
        char *list[] = { "xclip", "-selection", "clipboard", "-t", "TARGETS", "-o", NULL };
        char *get[] = { "xclip", "-selection", "clipboard", "-t", "TYPE", "-o", NULL };
        return from_program(list, get, "xclip", got, err, en);
    }
    if (is_wsl() && cn_on_path("powershell.exe"))
        return from_windows_clipboard(got, err, en);
    if (cn_on_path("pngpaste")) {           /* macOS */
        char *argv[] = { "pngpaste", "-", NULL };
        int rc = hosts_run(argv, &got->data);
        snprintf(got->via, sizeof got->via, "pngpaste");
        if (rc == 0 && got->data.len) {
            snprintf(got->ext, sizeof got->ext, "png");
            return 1;
        }
        buf_free(&got->data);
        snprintf(err, en, "the clipboard holds no picture");
        return 0;
    }
    snprintf(err, en, "nothing here reads pictures from the clipboard: install wl-clipboard "
             "(Wayland) or xclip (X11)%s", is_wsl() ? "; under WSL, powershell.exe must be on "
             "the PATH" : "");
    return -1;
}
