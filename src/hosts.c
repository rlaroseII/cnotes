#include "hosts.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void hosts_name(const char *dest, char *out, size_t n)
{
    const char *at = strrchr(dest, '@');
    snprintf(out, n, "%s", at ? at + 1 : dest);
}

static int name_cmp(const void *x, const void *y)
{
    return str_icmp(*(char *const *)x, *(char *const *)y);
}

void hosts_list(const char *ssh_config, const Vault *v, const char *folder, StrVec *out)
{
    StrVec all = {0};
    char *conf = ssh_config ? read_file(ssh_config) : NULL;
    for (const char *p = conf; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char *line = xstrndup(p, n);
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        size_t kl;
        if (str_istarts(s, "host", &kl) && (s[kl] == ' ' || s[kl] == '\t' || s[kl] == '=')) {
            for (char *t = strtok(s + kl + 1, " \t=\r"); t; t = strtok(NULL, " \t=\r"))
                if (!strpbrk(t, "*?!\"#"))
                    sv_push(&all, xstrdup(t));
                else if (*t == '#')
                    break;
        }
        free(line);
        p = e ? e + 1 : p + n;
    }
    free(conf);
    size_t fl = strlen(folder);
    for (size_t i = 0; v && i < v->count; i++) {
        const char *rel = v->notes[i].rel;
        if (!strncmp(rel, folder, fl) && rel[fl] == '/' && !strchr(rel + fl + 1, '/'))
            sv_push(&all, xstrdup(rel + fl + 1));
    }
    if (all.len)
        qsort(all.items, all.len, sizeof *all.items, name_cmp);
    for (size_t i = 0; i < all.len; i++) {
        if (out->len && str_ieq(out->items[out->len - 1], all.items[i]))
            free(all.items[i]);
        else
            sv_push(out, all.items[i]);
    }
    free(all.items);
}

/* Where the frontmatter's lines start and its closing line starts, if the
 * text has frontmatter. */
static int frontmatter(const char *text, const char **lo, const char **close)
{
    if (strncmp(text, "---\n", 4) && strncmp(text, "---\r\n", 5))
        return 0;
    const char *p = strchr(text, '\n') + 1;
    *lo = p;
    while (*p) {
        if ((!strncmp(p, "---", 3) || !strncmp(p, "...", 3)) &&
            (p[3] == '\n' || p[3] == '\r' || !p[3])) {
            *close = p;
            return 1;
        }
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

char *hosts_set_prop(const char *text, const char *name, const char *value)
{
    Buf b = {0};
    const char *lo, *close;
    if (!frontmatter(text, &lo, &close)) {
        buf_adds(&b, "---\n");
        buf_adds(&b, name);
        buf_adds(&b, ": ");
        buf_adds(&b, value);
        buf_adds(&b, "\n---\n");
        buf_adds(&b, text);
        return buf_take(&b);
    }
    size_t nl = strlen(name);
    for (const char *p = lo; p < close; ) {
        const char *e = strchr(p, '\n') + 1;
        if (str_ieq_n(p, nl, name) && p[nl] == ':') {
            while (e < close && (*e == ' ' || *e == '\t' || *e == '-'))   /* a list under it */
                e = strchr(e, '\n') + 1;
            buf_add(&b, text, (size_t)(p - text));
            buf_add(&b, p, nl);
            buf_adds(&b, ": ");
            buf_adds(&b, value);
            buf_adds(&b, "\n");
            buf_adds(&b, e);
            return buf_take(&b);
        }
        p = e;
    }
    buf_add(&b, text, (size_t)(close - text));
    buf_adds(&b, name);
    buf_adds(&b, ": ");
    buf_adds(&b, value);
    buf_adds(&b, "\n");
    buf_adds(&b, close);
    return buf_take(&b);
}

/* Adds text, ending it with a newline and then one blank line. */
static void end_paragraph(Buf *b, const char *text)
{
    buf_adds(b, text);
    if (b->len && b->s[b->len - 1] != '\n')
        buf_adds(b, "\n");
    if (b->len && !(b->len >= 2 && b->s[b->len - 2] == '\n'))
        buf_adds(b, "\n");
}

char *hosts_add_visit(const char *text, const char *heading, const char *body)
{
    Buf b = {0};
    end_paragraph(&b, text);
    buf_adds(&b, "## ");
    buf_adds(&b, heading);
    buf_adds(&b, "\n");
    if (body && *body) {
        buf_adds(&b, "\n");
        buf_adds(&b, body);
        if (b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
    }
    return buf_take(&b);
}

char *hosts_add_block(const char *text, const char *content)
{
    size_t n = strlen(content);
    while (n && isspace((unsigned char)content[n - 1]))
        n--;
    size_t longest = 0, run = 0;
    for (size_t i = 0; i < n; i++) {
        run = content[i] == '`' ? run + 1 : 0;
        if (run > longest)
            longest = run;
    }
    char fence[64];
    size_t fl = longest >= 3 ? longest + 1 : 3;
    if (fl >= sizeof fence)
        fl = sizeof fence - 1;
    memset(fence, '`', fl);
    fence[fl] = '\0';
    Buf b = {0};
    end_paragraph(&b, text);
    buf_adds(&b, fence);
    buf_adds(&b, "\n");
    buf_add(&b, content, n);
    buf_adds(&b, "\n");
    buf_adds(&b, fence);
    buf_adds(&b, "\n");
    return buf_take(&b);
}

/* A fence line: ``` or ~~~ (or longer), after up to three spaces. */
static size_t fence_len(const char *p, char *ch)
{
    int sp = 0;
    while (*p == ' ' && sp < 3)
        p++, sp++;
    if (*p != '`' && *p != '~')
        return 0;
    size_t n = 0;
    while (p[n] == *p)
        n++;
    if (n < 3)
        return 0;
    *ch = *p;
    return n;
}

int hosts_code_block(const char *text, size_t line, size_t *first, size_t *last)
{
    size_t ln = 1, open_at = 0, open_len = 0, seen = 0;
    char open_ch = 0;
    for (const char *p = text; *p; ln++) {
        char ch;
        seen = ln;
        size_t fl = fence_len(p, &ch);
        if (!open_at && fl) {
            open_at = ln;
            open_len = fl;
            open_ch = ch;
        } else if (open_at && fl >= open_len && ch == open_ch) {
            const char *q = p;          /* a closing fence has nothing after it */
            while (*q == ' ' || *q == open_ch)
                q++;
            if (*q == '\n' || *q == '\r' || !*q) {
                if (line >= open_at && line <= ln) {
                    *first = open_at + 1;
                    *last = ln - 1;
                    return 0;
                }
                open_at = 0;
            }
        }
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    if (open_at && line >= open_at && line <= seen) {   /* never closed: to the end */
        *first = open_at + 1;
        *last = seen;
        return 0;
    }
    return -1;
}

void hosts_commands(const char *text, size_t first, size_t last, StrVec *out)
{
    size_t ln = 1;
    for (const char *p = text; *p && ln <= last; ln++) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n && p[n - 1] == '\r')
            n--;
        char ch;
        if (ln >= first && !fence_len(p, &ch)) {
            const char *s = p, *end = p + n;
            while (s < end && (*s == ' ' || *s == '\t'))
                s++;
            if (end - s >= 2 && s[0] == '$' && s[1] == ' ')
                s += 2;
            while (end > s && (end[-1] == ' ' || end[-1] == '\t'))
                end--;
            if (s < end && *s != '#')
                sv_push(out, xstrndup(s, (size_t)(end - s)));
        }
        if (!e)
            break;
        p = e + 1;
    }
}

int hosts_is_connecting(const char *s, size_t n)
{
    size_t a = strlen(HOSTS_CONNECTING), z = strlen(HOSTS_CONNECTING_END);
    return s && n > a + z && memcmp(s, HOSTS_CONNECTING, a) == 0 &&
           memcmp(s + n - z, HOSTS_CONNECTING_END, z) == 0;
}

void logclean_feed(LogClean *c, const char *s, size_t n, Buf *out)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        switch (c->state) {
        case 1:                                 /* after ESC */
            c->state = ch == '[' ? 2 : ch == ']' ? 3 : strchr("()*+#%", ch) && ch ? 5 : 0;
            continue;
        case 2:                                 /* CSI: up to its final byte */
            if (ch >= 0x40 && ch <= 0x7e)
                c->state = 0;
            continue;
        case 3:                                 /* OSC: up to BEL or ESC \ */
            if (ch == '\a')
                c->state = 0;
            else if (ch == 0x1b)
                c->state = 4;
            continue;
        case 4:
            c->state = ch == '\\' ? 0 : 3;
            continue;
        case 5:                                 /* ESC ( B and the like */
            c->state = 0;
            continue;
        }
        if (ch == 0x1b) {
            c->state = 1;
        } else if (ch == '\n') {
            if (!c->lines++ && hosts_is_connecting(c->line.s, c->line.len)) {
                c->line.len = 0;
                c->cr = 0;
                continue;
            }
            buf_add(out, c->line.s ? c->line.s : "", c->line.len);
            buf_adds(out, "\n");
            c->line.len = 0;
            c->cr = 0;
        } else if (ch == '\r') {
            c->cr = 1;
        } else if (ch == '\b') {
            while (c->line.len && ((unsigned char)c->line.s[c->line.len - 1] & 0xc0) == 0x80)
                c->line.len--;
            if (c->line.len)
                c->line.len--;
        } else if (ch < 0x20 && ch != '\t') {
            continue;                           /* bells and the like */
        } else {
            if (c->cr) {                        /* back at the start: rewritten */
                c->line.len = 0;
                c->cr = 0;
            }
            buf_add(&c->line, (const char *)&s[i], 1);
        }
    }
}

void logclean_end(LogClean *c, Buf *out)
{
    if (c->line.len) {
        buf_add(out, c->line.s, c->line.len);
        buf_adds(out, "\n");
    }
    buf_free(&c->line);
    c->state = c->cr = 0;
    c->lines = 0;
}

int hosts_run(char *const argv[], Buf *out)
{
    int fd[2];
    if (pipe(fd) != 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fd[0]);
        close(fd[1]);
        return -1;
    }
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0);
        dup2(out ? fd[1] : null, 1);
        dup2(null, 2);
        close(fd[0]);
        close(fd[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(fd[1]);
    char tmp[4096];
    ssize_t r;
    while ((r = read(fd[0], tmp, sizeof tmp)) > 0)
        if (out)
            buf_add(out, tmp, (size_t)r);
    close(fd[0]);
    int st;
    if (waitpid(pid, &st, 0) < 0)
        return -1;
    if (out && !out->s)
        buf_add(out, "", 0);
    int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    Buf cmd = {0};
    for (int i = 0; argv[i]; i++) {
        buf_adds(&cmd, i ? " " : "");
        buf_adds(&cmd, argv[i]);
    }
    cn_log("ran: %s -> %d", cmd.s, rc);
    buf_free(&cmd);
    return rc;
}

void hosts_shell_quote(Buf *b, const char *s)
{
    buf_adds(b, "'");
    for (; *s; s++)
        if (*s == '\'')
            buf_adds(b, "'\\''");
        else
            buf_add(b, s, 1);
    buf_adds(b, "'");
}

/* --------------------------------------------------------------- redact */

static const struct {
    const char *re;
    int icase;
} REDACT_DEFAULTS[] = {
    /* a label, then : or =, then the value (to the end of the word) */
    { "((pass(word|wd|phrase)?|pwd|secret|token|api[_-]?key|access[_-]?key|"
      "private[_-]?key|client[_-]?secret|auth)[\"']?[[:space:]]*[:=][[:space:]]*[\"']?)"
      "[^[:space:]\"',;]+", 1 },
    { "(authorization:[[:space:]]*(bearer|basic|token)[[:space:]]+)[^[:space:]]+", 1 },
    { "A[KS]IA[0-9A-Z]{16}", 0 },                            /* AWS access key ids */
    { "gh[pousr]_[A-Za-z0-9]{36,}", 0 },                    /* GitHub tokens */
    { "glpat-[A-Za-z0-9_-]{20,}", 0 },                      /* GitLab tokens */
    { "xox[abpr]-[A-Za-z0-9-]{10,}", 0 },                   /* Slack tokens */
    { "eyJ[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}", 0 },  /* JWTs */
    { "([a-z][a-z0-9+.-]*://[^/:@[:space:]]+:)[^/@[:space:]]+(@)", 1 },   /* user:pw@ */
};

int redactor_init(Redactor *r, int defaults, const char *patterns, char *err, size_t errlen)
{
    memset(r, 0, sizeof *r);
    r->keys = defaults;
    size_t nd = defaults ? sizeof REDACT_DEFAULTS / sizeof REDACT_DEFAULTS[0] : 0, nu = 0;
    for (const char *p = patterns; p && *p; p++)
        nu += *p == '\n';
    r->re = xmalloc((nd + nu + 2) * sizeof *r->re);
    for (size_t i = 0; i < nd; i++) {
        if (regcomp(&r->re[r->n], REDACT_DEFAULTS[i].re,
                    REG_EXTENDED | (REDACT_DEFAULTS[i].icase ? REG_ICASE : 0)) != 0) {
            snprintf(err, errlen, "a built-in ssh_redact pattern did not compile");
            redactor_free(r);
            return -1;
        }
        r->n++;
    }
    for (const char *p = patterns; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char *pat = xstrndup(p, len);
        int backref = 0;
        for (size_t k = 0; k + 1 < len; k++)
            if (pat[k] == '\\' && isdigit((unsigned char)pat[k + 1]))
                backref = 1;
        if (len && (backref || regcomp(&r->re[r->n], pat, REG_EXTENDED) != 0)) {
            snprintf(err, errlen, "ssh_redact: '%s' is not a valid pattern%s", pat,
                     backref ? " (back-references like \\1 are not allowed)" : "");
            free(pat);
            redactor_free(r);
            return -1;
        }
        if (len)
            r->n++;
        free(pat);
        p = e ? e + 1 : p + len;
    }
    return 0;
}

void redactor_free(Redactor *r)
{
    for (size_t i = 0; i < r->n; i++)
        regfree(&r->re[i]);
    free(r->re);
    memset(r, 0, sizeof *r);
}

/* One line (no newline) into out, with secrets hidden. */
static void redact_line(Redactor *r, const char *s, size_t n, Buf *out)
{
    char *line = xstrndup(s, n);            /* regexec needs it to end */
    if (r->keys && strstr(line, "-----BEGIN ") && strstr(line, "PRIVATE KEY-----"))
        r->in_key = 1;
    if (r->in_key) {
        buf_adds(out, "[redacted]");
        if (strstr(line, "-----END ") && strstr(line, "PRIVATE KEY-----"))
            r->in_key = 0;
        free(line);
        return;
    }
    for (size_t i = 0; i < r->n; i++) {     /* each pattern over the line so far */
        Buf b = {0};
        const char *p = line;
        regmatch_t m[3];
        int flags = 0;
        while (*p && regexec(&r->re[i], p, 3, m, flags) == 0) {
            if (m[0].rm_eo == m[0].rm_so) { /* matched nothing: step on */
                buf_add(&b, p, 1);
                p++;
                flags = REG_NOTBOL;
                continue;
            }
            buf_add(&b, p, (size_t)m[0].rm_so);
            if (m[1].rm_so >= 0)
                buf_add(&b, p + m[1].rm_so, (size_t)(m[1].rm_eo - m[1].rm_so));
            buf_adds(&b, "[redacted]");
            if (r->re[i].re_nsub >= 2 && m[2].rm_so >= 0 &&
                m[2].rm_so >= (m[1].rm_so >= 0 ? m[1].rm_eo : m[0].rm_so))
                buf_add(&b, p + m[2].rm_so, (size_t)(m[2].rm_eo - m[2].rm_so));
            p += m[0].rm_eo;
            flags = REG_NOTBOL;
        }
        buf_adds(&b, p);
        free(line);
        line = b.s ? buf_take(&b) : xstrdup("");
    }
    buf_adds(out, line);
    free(line);
}

char *redact(Redactor *r, const char *text, size_t len, size_t *out_len)
{
    Buf out = {0};
    const char *p = text, *end = text + len;
    while (p < end) {
        const char *e = memchr(p, '\n', (size_t)(end - p));
        size_t n = e ? (size_t)(e - p) : (size_t)(end - p);
        redact_line(r, p, n, &out);
        if (e)
            buf_adds(&out, "\n");
        p += n + (e != NULL);
    }
    if (out_len)
        *out_len = out.len;
    return out.s ? buf_take(&out) : xstrdup("");
}
