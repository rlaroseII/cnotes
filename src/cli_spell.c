/*
 * cnotes spell NOTE: the words of a note the spelling checker does not know,
 * with suggestions, by hunspell or aspell (whichever is installed; cnotes
 * has no dictionary of its own). Words that are right go in the vault's
 * .spelling file (cnotes spell --add WORD), one per line.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "hosts.h"
#include "json.h"
#include "spell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define IGNORE_FILE ".spelling"

/* en_US from LANG=en_US.UTF-8; en_US when it says nothing useful */
static void lang_of(const Settings *s, char *out, size_t n)
{
    const char *l = s->spell_lang[0] ? s->spell_lang : getenv("LC_ALL");
    if (!l || !*l || !strcmp(l, "C") || !strcmp(l, "POSIX"))
        l = getenv("LANG");
    if (!l || !*l || !strcmp(l, "C") || !strcmp(l, "POSIX") || !strncmp(l, "C.", 2))
        l = "en_US";
    snprintf(out, n, "%.*s", (int)strcspn(l, ".@"), l);
}

static int lang_ok(const char *l)
{
    if (!*l || strlen(l) > 30)
        return 0;
    for (const char *p = l; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '_' || *p == '-'))
            return 0;
    return 1;
}

/* Runs the checker on `text` (via a temporary file, so neither side waits
 * on a full pipe); its answer, or NULL. */
static char *check_text(const char *prog, const char *lang, const char *text, char *err,
                        size_t errlen)
{

    const char *td = getenv("TMPDIR");
    char path[600];
    snprintf(path, sizeof path, "%s/cnotes-spell-XXXXXX", td && *td ? td : "/tmp");
    int fd = mkstemp(path);

    if (fd < 0) {
        snprintf(err, errlen, "no temporary file: %s", strerror(errno));
        return NULL;
    }
    unlink(path);                           /* (gone when closed) */
    size_t len = strlen(text);
    for (size_t done = 0; done < len; ) {
        ssize_t w = write(fd, text + done, len - done);
        if (w <= 0) {
            close(fd);
            snprintf(err, errlen, "cannot write a temporary file");
            return NULL;
        }
        done += (size_t)w;
    }
    lseek(fd, 0, SEEK_SET);
    char dict[64];
    snprintf(dict, sizeof dict, !strcmp(prog, "aspell") ? "--lang=%s" : "%s", lang);
    static char dash_a[] = "-a", dash_d[] = "-d";   /* (a compound literal in an if
                                                       would end with it) */
    char progbuf[16];
    snprintf(progbuf, sizeof progbuf, "%s", prog);
    char *argv[6];
    int k = 0;
    argv[k++] = progbuf;
    argv[k++] = dash_a;
    if (!strcmp(prog, "hunspell"))
        argv[k++] = dash_d;
    argv[k++] = dict;
    argv[k] = NULL;
    int p[2];
    if (pipe(p) != 0) {
        close(fd);
        snprintf(err, errlen, "no pipe");
        return NULL;
    }
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_WRONLY);
        dup2(fd, 0);
        dup2(p[1], 1);
        if (nul >= 0)
            dup2(nul, 2);
        close(p[0]);
        execvp(prog, argv);
        _exit(127);
    }
    close(p[1]);
    close(fd);
    Buf out = {0};
    char buf[4096];
    for (;;) {
        ssize_t r = read(p[0], buf, sizeof buf);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        buf_add(&out, buf, (size_t)r);
    }
    close(p[0]);
    int st = 0;
    while (pid > 0 && waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    if (pid < 0 || !WIFEXITED(st) || WEXITSTATUS(st) != 0 || !out.s ||
        strncmp(out.s, "@(#)", 4) != 0) {
        snprintf(err, errlen, "%s has no %s dictionary (install one, as hunspell-%s, or set "
                 "spell_lang)", prog, lang, lang);
        buf_free(&out);
        return NULL;
    }
    return buf_take(&out);
}

static char *ignore_path(const Ctx *c)
{
    Buf b = {0};
    buf_adds(&b, c->root);
    buf_adds(&b, "/" IGNORE_FILE);
    return buf_take(&b);
}

int cmd_spell(const Ctx *c, const Vault *v)
{
    if (c->add) {                           /* --add WORD...: right as they are */
        if (!c->argc) {
            fprintf(stderr, "usage: cnotes spell --add WORD...\n");
            return 2;
        }
        char *path = ignore_path(c);
        char *had = read_file(path);
        Buf b = {0};
        buf_adds(&b, had ? had : "");
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        int added = 0;
        for (int i = 0; i < c->argc; i++) {
            const char *w = c->argv[i];
            if (!*w || strpbrk(w, " \t\n\r")) {
                fprintf(stderr, "cnotes: '%s' is not one word\n", w);
                continue;
            }
            SpellMisses probe = {0};
            Buf q = {0};
            buf_adds(&q, "& ");
            buf_adds(&q, w);
            buf_adds(&q, " 0 1: \n");
            spell_parse(q.s, b.s, 0, &probe);   /* (already in the list?) */
            if (probe.len) {
                buf_adds(&b, w);
                buf_adds(&b, "\n");
                added++;
            }
            spell_free(&probe);
            buf_free(&q);
        }
        int bad = added && write_file_atomic(path, b.s, b.len) != 0;
        if (bad)
            fprintf(stderr, "cnotes: cannot write %s\n", path);
        else
            printf("%d word%s added to %s (spell leaves them alone now)\n", added,
                   added == 1 ? "" : "s", IGNORE_FILE);
        free(had);
        free(path);
        buf_free(&b);
        return bad ? 1 : 0;
    }
    if (c->argc != 1) {
        fprintf(stderr, "usage: cnotes spell NOTE        the words its checker does not know\n"
                        "       cnotes spell --add WORD  one that is right (in %s)\n",
                IGNORE_FILE);
        return 2;
    }
    long idx = vault_find_rel(v, c->argv[0]);
    if (idx < 0)
        idx = vault_resolve(v, c->argv[0]);
    if (idx < 0) {
        fprintf(stderr, "cnotes: no note '%s'\n", c->argv[0]);
        return 2;
    }
    const Note *n = &v->notes[idx];
    const char *prog = hosts_installed("hunspell") ? "hunspell" :
                       hosts_installed("aspell") ? "aspell" : NULL;
    if (!prog) {
        fprintf(stderr, "cnotes: spell needs hunspell or aspell (sudo dnf install hunspell "
                "hunspell-en-US, or apt install hunspell hunspell-en-us)\n");
        return 1;
    }
    char lang[40], err[300];
    lang_of(c->set, lang, sizeof lang);
    if (!lang_ok(lang)) {
        fprintf(stderr, "cnotes: spell_lang '%s' is not a language's name (en_US)\n", lang);
        return 2;
    }
    Buf masked = {0};
    spell_mask(n->text, &masked);
    char *answer = check_text(prog, lang, masked.s ? masked.s : "", err, sizeof err);
    buf_free(&masked);
    if (!answer) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    char *ipath = ignore_path(c);
    char *ignore = read_file(ipath);
    free(ipath);
    SpellMisses m = {0};
    spell_parse(answer, ignore, 5, &m);
    free(answer);
    free(ignore);
    if (c->json) {
        printf("[");
        for (size_t i = 0; i < m.len; i++) {
            printf("%s{\"line\":%zu,\"col\":%zu,\"word\":", i ? "," : "", m.items[i].line,
                   m.items[i].col);
            json_put_str(stdout, m.items[i].word);
            printf(",\"suggest\":");
            json_put_str(stdout, m.items[i].suggest);
            printf("}");
        }
        printf("]\n");
    } else if (!m.len) {
        printf("%s: no words %s does not know (%s)\n", n->title, prog, lang);
    } else {
        for (size_t i = 0; i < m.len; i++)
            printf("%4zu:%-3zu %-20s %s\n", m.items[i].line, m.items[i].col, m.items[i].word,
                   m.items[i].suggest[0] ? m.items[i].suggest : "(no suggestion)");
        printf("%zu word%s %s does not know in %s (%s); one that is right: cnotes spell --add "
               "WORD\n", m.len, m.len == 1 ? "" : "s", prog, n->title, lang);
    }
    spell_free(&m);
    return 0;
}
