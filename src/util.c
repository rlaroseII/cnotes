#define _XOPEN_SOURCE 700         /* realpath() */
#include "util.h"

#include "casefold.h"
#include "unorm.h"

#include <ctype.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>                    /* _NSGetExecutablePath() */
#include <stdint.h>
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return p;
}

void *xrealloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return p;
}

char *xstrndup(const char *s, size_t n)
{
    char *d = xmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

char *xstrdup(const char *s)
{
    return xstrndup(s, strlen(s));
}

void sv_push(StrVec *v, char *s)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->items = xrealloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = s;
}

void sv_free(StrVec *v)
{
    for (size_t i = 0; i < v->len; i++)
        free(v->items[i]);
    free(v->items);
    v->items = NULL;
    v->len = v->cap = 0;
}

void iv_push(IdxVec *v, size_t i)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 16;
        v->items = xrealloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = i;
}

void iv_free(IdxVec *v)
{
    free(v->items);
    v->items = NULL;
    v->len = v->cap = 0;
}

char *read_file(const char *path)
{
    return read_file_len(path, NULL);
}

char *read_file_len(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;

    /* As big as the file says it is, so a vault of small notes does not keep
     * a mostly empty buffer per note; it still grows if the file does. */
    struct stat st;
    size_t cap = fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0
                 ? (size_t)st.st_size + 2 : 4096, len = 0;
    char *buf = xmalloc(cap);
    for (;;) {
        size_t n = fread(buf + len, 1, cap - len - 1, f);
        len += n;
        if (n == 0)
            break;
        if (len + 1 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        free(buf);
        return NULL;
    }
    buf[len] = '\0';
    if (cap - len > 4096)                   /* it shrank while being read */
        buf = xrealloc(buf, len + 1);
    if (len_out)
        *len_out = len;
    return buf;
}

void buf_add(Buf *b, const char *s, size_t n)
{
    if (!b->s || b->len + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        while (c < b->len + n + 1)
            c *= 2;
        b->s = xrealloc(b->s, c);
        b->cap = c;
    }
    if (n)
        memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = '\0';
}

void buf_adds(Buf *b, const char *s)
{
    buf_add(b, s, strlen(s));
}

char *buf_take(Buf *b)
{
    char *r = b->s ? b->s : xstrdup("");
    b->s = NULL;
    b->len = b->cap = 0;
    return r;
}

void buf_free(Buf *b)
{
    free(b->s);
    b->s = NULL;
    b->len = b->cap = 0;
}


int sv_has_i(const StrVec *v, const char *s)
{
    for (size_t i = 0; i < v->len; i++)
        if (str_ieq(v->items[i], s))
            return 1;
    return 0;
}

void cn_log(const char *fmt, ...)
{
    static FILE *f;
    static int tried;
    if (!tried) {
        tried = 1;
        const char *path = getenv("CNOTES_LOG");
        if (path && *path)
            f = fopen(path, "a");
    }
    if (!f)
        return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    fprintf(f, "%02d:%02d:%02d.%03ld [%ld] ", tm.tm_hour, tm.tm_min, tm.tm_sec,
            ts.tv_nsec / 1000000, (long)getpid());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fflush(f);
}

size_t cn_safe_text(const char *in, size_t n, char *out, int *pending)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)in[i];
        if (*pending) {                     /* after 0xC2: a C1 control? */
            *pending = 0;
            if (c >= 0x80 && c <= 0x9F) {
                out[o++] = '?';
                continue;
            }
            out[o++] = (char)0xC2;
        }
        if (c == 0xC2)
            *pending = 1;
        else if ((c < 0x20 && c != '\n' && c != '\t') || c == 0x7F)
            out[o++] = '?';
        else
            out[o++] = (char)c;
    }
    return o;
}

char *write_file_stage(const char *path_in, const char *data, size_t len)
{
    /* A note that is a symbolic link is written where the link points, so
     * the link survives (renaming over it would replace it with a copy). */
    char *real = NULL;
    const char *path = path_in;
    struct stat st;
    if (lstat(path_in, &st) == 0 && S_ISLNK(st.st_mode) && (real = realpath(path_in, NULL)))
        path = real;

    size_t pl = strlen(path);
    char *tmp = xmalloc(pl + 16);
    snprintf(tmp, pl + 16, "%s.cnotes-tmp", path);
    /* A new file of our own: never through a link someone left at that name.
     * One left over from a crash is removed and made again. */
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0 && errno == EEXIST && unlink(tmp) == 0)
        fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        free(tmp);
        free(real);
        return NULL;
    }
    int ok = 1;
    for (size_t done = 0; ok && done < len; ) {
        ssize_t w = write(fd, data + done, len - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            ok = 0;
        else
            done += (size_t)w;
    }
    mode_t mode;                            /* the old file's permissions, or the */
    if (stat(path, &st) == 0) {             /* usual ones for a new file */
        mode = st.st_mode & 07777;
    } else {
        mode_t mask = umask(0);
        umask(mask);
        mode = 0666 & ~mask;
    }
    ok = ok && fchmod(fd, mode) == 0;
    ok = ok && cn_fsync(fd) == 0;           /* on disk before it replaces the old */
    ok = (close(fd) == 0) && ok;
    free(real);
    if (!ok) {
        unlink(tmp);
        free(tmp);
        return NULL;
    }
    return tmp;
}

/* This program's own path, so cnotes ssh can start it beside the session. */
char *cn_self_exe(void)
{
    char buf[4096];
#ifdef __APPLE__
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0)
        return xstrdup("cnotes");
    char *real = realpath(buf, NULL);
    return real ? real : xstrdup(buf);
#else
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0)
        return xstrdup("cnotes");
    buf[n] = '\0';
    return xstrdup(buf);
#endif
}

int cn_fsync(int fd)
{
#ifdef F_FULLFSYNC
    if (fcntl(fd, F_FULLFSYNC) == 0)
        return 0;                           /* (else the filesystem cannot: fsync) */
#endif
    return fsync(fd);
}

int fsync_dir(const char *path)
{
    char *dir = xstrdup(path), *s = strrchr(dir, '/');
    if (s == dir)
        s[1] = '\0';                        /* "/file": the root */
    else if (s)
        *s = '\0';
    else
        strcpy(dir, ".");                   /* path is at least one byte */
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    free(dir);
    if (fd < 0)
        return -1;
    int rc = cn_fsync(fd);
    if (rc != 0 && (errno == EINVAL || errno == EROFS || errno == EBADF))
        rc = 0;                             /* the filesystem cannot: nothing to do */
    close(fd);
    return rc;
}

void cn_crash_point(void)
{
#ifdef CNOTES_TEST_HOOKS                    /* test builds (make debug) only */
    static long left = -2;
    if (left == -2) {
        const char *e = getenv("CNOTES_TEST_CRASH");
        left = e && *e ? atol(e) : -1;
    }
    if (left > 0 && --left == 0)
        _exit(99);
#endif
}

static int commit(char *tmp, int sync)
{
    size_t n = strlen(tmp);                 /* "<path>.cnotes-tmp" -> "<path>" */
    char *path = xstrndup(tmp, n - strlen(".cnotes-tmp"));
    cn_crash_point();
    int rc = rename(tmp, path) == 0 ? 0 : -1;
    if (rc != 0)
        unlink(tmp);
    else if (sync)
        fsync_dir(path);
    free(path);
    free(tmp);
    return rc;
}

int write_file_commit(char *tmp)
{
    return commit(tmp, 1);
}

int write_file_commit_unsynced(char *tmp)
{
    return commit(tmp, 0);
}

void fsync_dirs_of(const char *const *paths, size_t n)
{
    StrVec done = {0};
    for (size_t i = 0; i < n; i++) {
        if (!paths[i])
            continue;
        const char *s = strrchr(paths[i], '/');
        char *dir = s ? xstrndup(paths[i], (size_t)(s - paths[i])) : xstrdup(".");
        int seen = 0;
        for (size_t k = 0; k < done.len && !seen; k++)
            seen = !strcmp(done.items[k], dir);
        if (seen) {
            free(dir);
            continue;
        }
        fsync_dir(paths[i]);
        sv_push(&done, dir);
    }
    sv_free(&done);
}

/* ---------------------------------------------------------------- journal */

#define JOURNAL_PREFIX ".cnotes-journal-"
#define JOURNAL_MAGIC "cnotes-journal 1\n"

static void journal_add(Journal *j, char kind, const char *a, const char *b)
{
    if (!j->b.len)
        buf_adds(&j->b, JOURNAL_MAGIC);
    buf_add(&j->b, &kind, 1);
    buf_add(&j->b, "", 1);                  /* fields end with a NUL byte */
    buf_add(&j->b, a, strlen(a) + 1);
    if (b)
        buf_add(&j->b, b, strlen(b) + 1);
}

void journal_commit_note(Journal *j, const char *rel)
{
    journal_add(j, 'C', rel, NULL);
}

void journal_move_note(Journal *j, const char *from_rel, const char *to_rel)
{
    journal_add(j, 'M', from_rel, to_rel);
}

static int lock_fd(int fd)
{
    struct flock fl;
    memset(&fl, 0, sizeof fl);
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;                 /* l_start 0, l_len 0: the whole file */
    return fcntl(fd, F_SETLK, &fl);
}

int journal_begin(const char *root, Journal *j)
{
    static unsigned serial;
    cn_crash_point();
    journal_add(j, 'E', "", NULL);          /* the end mark: written whole */
    size_t n = strlen(root) + sizeof JOURNAL_PREFIX + 48;
    j->path = xmalloc(n);
    snprintf(j->path, n, "%s/%s%ld-%u", root, JOURNAL_PREFIX, (long)getpid(), serial++);
    j->fd = open(j->path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    int ok = j->fd >= 0 && lock_fd(j->fd) == 0;
    for (size_t done = 0; ok && done < j->b.len; ) {
        ssize_t w = write(j->fd, j->b.s + done, j->b.len - done);
        if (w < 0 && errno == EINTR)
            continue;
        ok = w > 0;
        if (ok)
            done += (size_t)w;
    }
    ok = ok && cn_fsync(j->fd) == 0 && fsync_dir(j->path) == 0;
    if (!ok) {
        int e = errno;
        if (j->fd >= 0) {
            unlink(j->path);
            close(j->fd);
        }
        free(j->path);
        j->path = NULL;
        buf_free(&j->b);
        errno = e;
        return -1;
    }
    cn_crash_point();
    return 0;
}

void journal_end(Journal *j)
{
    if (j->path) {
        if (unlink(j->path) == 0)
            fsync_dir(j->path);
        close(j->fd);                       /* and its lock */
        free(j->path);
        j->path = NULL;
    }
    buf_free(&j->b);
}

/* A note's vault path, as a journal may name it: inside the vault. */
static int journal_rel_ok(const char *rel)
{
    if (!*rel || *rel == '/' || strlen(rel) > 1000)
        return 0;
    for (const char *s = rel; ; ) {
        const char *e = strchr(s, '/');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        if (n == 0 || (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'))
            return 0;
        if (!e)
            return 1;
        s = e + 1;
    }
}

static char *journal_note(const char *root, const char *rel)
{
    size_t n = strlen(root) + strlen(rel) + 5;
    char *p = xmalloc(n);
    snprintf(p, n, "%s/%s.md", root, rel);
    return p;
}

/* Is the folder holding `path` really inside the vault (no symbolic link on
 * the way leads out)? cnotes never reads notes in linked folders, so a real
 * journal never names one; one that does was planted. */
static int journal_inside(const char *root_real, const char *path)
{
    char *dir = xstrdup(path), *s = strrchr(dir, '/');
    if (s)
        *s = '\0';
    char *real = realpath(dir, NULL);
    size_t n = strlen(root_real);
    int in = real && strncmp(real, root_real, n) == 0 && (real[n] == '\0' || real[n] == '/');
    free(real);
    free(dir);
    return in;
}

/* Does one step; 1 if it changed something. */
static int journal_step(const char *root, char kind, const char *a, const char *b)
{
    if (!journal_rel_ok(a) || (b && !journal_rel_ok(b)))
        return 0;
    char *root_real = realpath(root, NULL);
    int inside = 0;
    if (root_real) {
        char *pa = journal_note(root, a), *pb = b ? journal_note(root, b) : NULL;
        inside = journal_inside(root_real, pa) && (!pb || journal_inside(root_real, pb));
        free(pa);
        free(pb);
        free(root_real);
    }
    if (!inside)
        return 0;
    char *path = journal_note(root, a);
    struct stat st;
    int did = 0;
    if (kind == 'C') {                      /* its staged text, if still there */
        char *real = NULL;
        const char *target = path;
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode) && (real = realpath(path, NULL)))
            target = real;                  /* as write_file_stage did */
        size_t tl = strlen(target) + sizeof ".cnotes-tmp";
        char *tmp = xmalloc(tl);
        snprintf(tmp, tl, "%s.cnotes-tmp", target);
        if (lstat(tmp, &st) == 0 && S_ISREG(st.st_mode) && rename(tmp, target) == 0) {
            fsync_dir(target);
            did = 1;
        }
        free(tmp);
        free(real);
    } else {                                /* the note's move, if not done */
        char *to = journal_note(root, b);
        if (lstat(path, &st) == 0 && lstat(to, &st) != 0 && rename(path, to) == 0) {
            fsync_dir(path);
            fsync_dir(to);
            did = 1;
        }
        free(to);
    }
    free(path);
    return did;
}

/* One journal's steps, if it was written whole. */
static size_t journal_replay(const char *root, const char *text, size_t len)
{
    size_t ml = strlen(JOURNAL_MAGIC), steps = 0;
    if (len < ml + 3 || memcmp(text, JOURNAL_MAGIC, ml) != 0 ||
        memcmp(text + len - 3, "E\0\0", 3) != 0)
        return 0;                           /* cut short: nothing was changed yet */
    const char *p = text + ml, *end = text + len;
    while (p + 2 <= end && p[1] == '\0' && p[0] != 'E') {
        char kind = p[0];
        const char *a = p + 2, *ae = memchr(a, '\0', (size_t)(end - a));
        if (!ae || (kind != 'C' && kind != 'M'))
            break;
        const char *b = NULL, *be = ae;
        if (kind == 'M') {
            b = ae + 1;
            be = b < end ? memchr(b, '\0', (size_t)(end - b)) : NULL;
            if (!be)
                break;
        }
        steps += (size_t)journal_step(root, kind, a, b);
        p = be + 1;
    }
    return steps;
}

size_t journal_recover(const char *root)
{
    DIR *d = opendir(root);
    if (!d)
        return 0;
    size_t steps = 0, pl = strlen(JOURNAL_PREFIX);
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, JOURNAL_PREFIX, pl) != 0)
            continue;
        size_t n = strlen(root) + strlen(e->d_name) + 2;
        char *jp = xmalloc(n);
        snprintf(jp, n, "%s/%s", root, e->d_name);
        int fd = open(jp, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
        struct stat st;
        if (fd >= 0 && lock_fd(fd) == 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
            st.st_size < (1 << 24)) {       /* not in use: its cnotes is gone */
            size_t len = 0;
            char *text = read_file_len(jp, &len);
            if (text)
                steps += journal_replay(root, text, len);
            free(text);
            if (unlink(jp) == 0)
                fsync_dir(jp);
        }
        if (fd >= 0)
            close(fd);
        free(jp);
    }
    closedir(d);
    if (steps)
        cn_log("journal: finished an interrupted change (%zu step%s)", steps,
               steps == 1 ? "" : "s");
    return steps;
}

void write_file_discard(char *tmp)
{
    if (tmp)
        unlink(tmp);
    free(tmp);
}

int write_file_atomic(const char *path, const char *data, size_t len)
{
    char *tmp = write_file_stage(path, data, len);
    return tmp ? write_file_commit(tmp) : -1;
}

size_t utf8_decode(const char *s, unsigned *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned c = p[0];
    if (c == 0) {
        *cp = 0;
        return 0;
    }
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    size_t n;
    unsigned v, min;
    if (c >= 0xC2 && c <= 0xDF) {
        n = 2; v = c & 0x1F; min = 0x80;
    } else if (c >= 0xE0 && c <= 0xEF) {
        n = 3; v = c & 0x0F; min = 0x800;
    } else if (c >= 0xF0 && c <= 0xF4) {
        n = 4; v = c & 0x07; min = 0x10000;
    } else {
        *cp = UTF8_INVALID + c;
        return 1;
    }
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) {    /* also stops at the NUL */
            *cp = UTF8_INVALID + c;
            return 1;
        }
        v = (v << 6) | (p[i] & 0x3F);
    }
    if (v < min || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) {
        *cp = UTF8_INVALID + c;
        return 1;
    }
    *cp = v;
    return n;
}

/* ---------------------------------------------------------- case folding */

unsigned fold_cp(unsigned c)
{
    if (c < 0x80)
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c >= UTF8_INVALID)
        return c;
    size_t lo = 0, hi = sizeof CASEFOLD / sizeof CASEFOLD[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (CASEFOLD[mid][0] == c)
            return CASEFOLD[mid][1];
        if (CASEFOLD[mid][0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    return c;
}

/* The character a and the mark b make together in normalization form C,
 * or 0 if they don't combine (Hangul jamo by arithmetic, the rest by table). */
unsigned compose_pair(unsigned a, unsigned b)
{
    if (b < 0x300 || b >= UTF8_INVALID || a >= UTF8_INVALID)
        return 0;
    if (a >= 0x1100 && a < 0x1100 + 19 && b >= 0x1161 && b < 0x1161 + 21)
        return 0xAC00 + ((a - 0x1100) * 21 + (b - 0x1161)) * 28;
    if (a >= 0xAC00 && a <= 0xD7A3 && (a - 0xAC00) % 28 == 0 && b > 0x11A7 && b < 0x11A7 + 28)
        return a + (b - 0x11A7);
    size_t lo = 0, hi = sizeof COMPOSE / sizeof COMPOSE[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        const unsigned *e = COMPOSE[mid];
        if (e[0] == a && e[1] == b)
            return e[2];
        if (e[0] < a || (e[0] == a && e[1] < b))
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}

size_t utf8_decode_nfc(const char *s, unsigned *cp)
{
    size_t n = utf8_decode(s, cp);
    while (n) {
        unsigned m, c;
        size_t k = utf8_decode(s + n, &m);
        if (!k || !(c = compose_pair(*cp, m)))
            break;
        *cp = c;
        n += k;
    }
    return n;
}

unsigned unaccent_cp(unsigned c)
{
    size_t lo = 0, hi = sizeof UNACCENT / sizeof UNACCENT[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (UNACCENT[mid][0] == c)
            return UNACCENT[mid][1];
        if (UNACCENT[mid][0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    return c;
}

/* Appends code point cp (or the raw byte of an invalid one) as UTF-8. */
static void put_cp(Buf *b, unsigned cp)
{
    char t[4];
    size_t n;
    if (cp >= UTF8_INVALID) {
        t[0] = (char)(cp - UTF8_INVALID);
        n = 1;
    } else if (cp < 0x80) {
        t[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = (char)(0xC0 | (cp >> 6));
        t[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = (char)(0xE0 | (cp >> 12));
        t[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        t[0] = (char)(0xF0 | (cp >> 18));
        t[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        t[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    buf_add(b, t, n);
}

char *str_lower(const char *s)
{
    Buf b = {0};
    unsigned cp;
    size_t n;
    while ((n = utf8_decode_nfc(s, &cp)) != 0) {
        put_cp(&b, fold_cp(cp));
        s += n;
    }
    buf_add(&b, "", 0);
    return buf_take(&b);
}

/* Next folded code point of s, advancing it; 0 at the end. */
static unsigned next_fold(const char **s)
{
    unsigned cp;
    size_t n = utf8_decode_nfc(*s, &cp);
    *s += n;
    return n ? fold_cp(cp) : 0;
}

int str_icmp(const char *a, const char *b)
{
    for (;;) {
        unsigned x = next_fold(&a), y = next_fold(&b);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            return 0;
    }
}

char *str_fold_key(const char *s)
{
    Buf b = {0};
    for (unsigned x; (x = next_fold(&s)) != 0; ) {
        /* UTF-8's byte order is code point order; the 4-byte form also holds
         * UTF8_INVALID + byte (above U+10FFFF), which str_icmp ranks last too */
        unsigned char e[4];
        size_t n;
        if (x < 0x80) {
            e[0] = (unsigned char)x, n = 1;
        } else if (x < 0x800) {
            e[0] = (unsigned char)(0xC0 | x >> 6), e[1] = (unsigned char)(0x80 | (x & 0x3F)), n = 2;
        } else if (x < 0x10000) {
            e[0] = (unsigned char)(0xE0 | x >> 12), e[1] = (unsigned char)(0x80 | (x >> 6 & 0x3F));
            e[2] = (unsigned char)(0x80 | (x & 0x3F)), n = 3;
        } else {
            e[0] = (unsigned char)(0xF0 | x >> 18), e[1] = (unsigned char)(0x80 | (x >> 12 & 0x3F));
            e[2] = (unsigned char)(0x80 | (x >> 6 & 0x3F)), e[3] = (unsigned char)(0x80 | (x & 0x3F));
            n = 4;
        }
        buf_add(&b, (const char *)e, n);
    }
    return b.s ? buf_take(&b) : xstrdup("");
}

int str_ieq(const char *a, const char *b)
{
    return str_icmp(a, b) == 0;
}

int str_ieq_n(const char *a, size_t alen, const char *b)
{
    char *t = xstrndup(a, alen);
    int r = str_ieq(t, b);
    free(t);
    return r;
}

/* Does `s` start with `prefix`, ignoring case? Sets *len to the bytes of s
 * that matched (which can differ from strlen(prefix)). */
int str_istarts(const char *s, const char *prefix, size_t *len)
{
    const char *p = s;
    for (;;) {
        unsigned y = next_fold(&prefix);
        if (!y) {
            if (len)
                *len = (size_t)(p - s);
            return 1;
        }
        if (next_fold(&p) != y)
            return 0;
    }
}

const char *str_ifind(const char *h, const char *q, size_t *len)
{
    if (!*q) {
        if (len)
            *len = 0;
        return h;
    }
    /* fast path: the first folded character of the query */
    const char *q1 = q;
    unsigned first = next_fold(&q1);
    for (const char *p = h; *p; ) {
        const char *s = p;
        unsigned char ch = (unsigned char)*p;
        unsigned c;
        if (ch < 0x80 && (unsigned char)p[1] < 0x80) {  /* ASCII folds to itself, */
                                            /* A-Z to a-z (unless a mark follows) */
            c = ch >= 'A' && ch <= 'Z' ? ch + 32u : ch;   /* (other bytes may fold */
            s = p + 1;                                      /* to ASCII: K, so */
        } else {                                            /* they are decoded) */
            c = next_fold(&s);
        }
        if (c == first) {
            const char *a = s, *b = q1;
            for (;;) {
                unsigned y = next_fold(&b);
                if (!y) {
                    if (len)
                        *len = (size_t)(a - p);
                    return p;
                }
                if (!*a)
                    return NULL;            /* haystack ran out first */
                if (next_fold(&a) != y)
                    break;
            }
        }
        p = s;
    }
    return NULL;
}

const char *str_istr(const char *h, const char *q)
{
    return str_ifind(h, q, NULL);
}

time_t cn_now(void)
{
    const char *fake = getenv("CNOTES_NOW");
    return fake && *fake ? (time_t)strtoll(fake, NULL, 10) : time(NULL);
}

int cn_waitpid(int pid, int *status)
{
    int r;
    do
        r = (int)waitpid((pid_t)pid, status, 0);
    while (r < 0 && errno == EINTR);
    return r;
}

void cn_exec_attach(const char *target, const char *closed)
{
    static const char script[] =
        "tmux attach-session -t \"$1\"; "
        "if tmux has-session -t \"$1\" 2>/dev/null; then "
        "printf 'cnotes: still running in tmux, detached: tmux attach -t %s brings it back\\n' "
        "\"${1#=}\"; else printf '%s\\n' \"$2\"; fi";
    fflush(stdout);
    execlp("sh", "sh", "-c", script, "sh", target, closed, (char *)NULL);
}

char *cn_state_path(const char *root, const char *kind)
{
    char *abs = realpath(root, NULL);
    const char *key = abs ? abs : root;
    unsigned long long h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)key; *p; p++)
        h = (h ^ *p) * 1099511628211ULL;
    free(abs);
    Buf b = {0};
    const char *x = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    if (x && *x) {
        buf_adds(&b, x);
    } else if (home && *home) {
        buf_adds(&b, home);
        buf_adds(&b, "/.local/state");
    } else {
        return NULL;
    }
    char name[96];
    snprintf(name, sizeof name, "/cnotes/%.40s-%016llx", kind, h);
    buf_adds(&b, name);
    return buf_take(&b);
}

void cn_mkdir_parents(const char *path)
{
    char *dir = xstrdup(path), *s = strrchr(dir, '/');
    if (s && s != dir) {
        *s = '\0';
        for (char *p = dir + 1; *p; p++)    /* each folder down to it */
            if (*p == '/') {
                *p = '\0';
                mkdir(dir, 0700);
                *p = '/';
            }
        mkdir(dir, 0700);
    }
    free(dir);
}
