/*
 * Engagements and the loot store.
 *
 * cnotes engagement new NAME [--dir DIR]   make an engagement vault
 * cnotes engagement                        where this engagement stands
 *
 * cnotes loot                              the stored credentials (values hidden)
 * cnotes loot add ACCOUNT [--where W] [--type T] [--value V | --stdin]
 * cnotes loot show ACCOUNT                 its value, to the clipboard for 30s
 * cnotes loot rm ACCOUNT
 *
 * Where credentials are kept is always said: the `credentials` setting,
 * local:PATH (an age file in the engagement) or host:NOTE (the age file on
 * a host you control, fetched over its ssh session). The values are kept
 * verbatim, encrypted with age against your identity (age_identity, or
 * ~/.config/cnotes/age-identity.txt, made on first use). cnotes keeps no
 * key and writes no plaintext to a file that outlives the command.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "clip.h"
#include "evidence.h"
#include "secrets.h"
#include "hosts.h"
#include "ops.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int have(const char *prog)
{
    return cn_on_path(prog);
}

static char *home_path(const char *rest)
{
    const char *h = getenv("HOME");
    Buf b = {0};
    buf_adds(&b, h ? h : "");
    buf_adds(&b, rest);
    return buf_take(&b);
}

/* The identity file: the setting, else ~/.config/cnotes/age-identity.txt. */
static char *identity_path(const Settings *s)
{
    if (s->age_identity[0]) {
        if (s->age_identity[0] == '~' && s->age_identity[1] == '/')
            return home_path(s->age_identity + 1);
        return xstrdup(s->age_identity);
    }
    const char *x = getenv("XDG_CONFIG_HOME");
    if (x && *x) {
        Buf b = {0};
        buf_adds(&b, x);
        buf_adds(&b, "/cnotes/age-identity.txt");
        return buf_take(&b);
    }
    return home_path("/.config/cnotes/age-identity.txt");
}

/* Makes the identity if it is not there (age-keygen). 0, or -1 said. */
static int ensure_identity(const char *path, char *err, size_t en)
{
    struct stat st;
    if (stat(path, &st) == 0)
        return 0;
    if (!have("age-keygen")) {
        snprintf(err, en, "no age identity at %s, and age-keygen is not installed to make one "
                 "(install age)", path);
        return -1;
    }
    cn_mkdir_parents(path);
    char *argv[] = { "age-keygen", "-o", (char *)path, NULL };
    Buf out = {0};
    int rc = hosts_run_all(argv, &out);
    buf_free(&out);
    if (rc != 0) {
        snprintf(err, en, "could not make an age identity at %s", path);
        return -1;
    }
    chmod(path, 0600);
    fprintf(stderr, "cnotes: made a new age identity at %s (keep it: the loot is encrypted to "
            "it)\n", path);
    return 0;
}

/* A temp file (0600) under the vault's state, so it is not in the vault and
 * is on the same filesystem. Caller unlinks. NULL on failure. */
static char *temp_file(const char *root)
{
    char *dir = cn_state_path(root, "tmp");
    if (!dir)
        return NULL;
    Buf b = {0};
    buf_adds(&b, dir);
    free(dir);
    buf_adds(&b, "/loot.XXXXXX");
    char *t = buf_take(&b);
    cn_mkdir_parents(t);                     /* makes the tmp directory (t's parent) */
    int fd = mkstemp(t);
    if (fd < 0) {
        free(t);
        return NULL;
    }
    fchmod(fd, 0600);
    close(fd);
    return t;
}

/* --- where the store lives -------------------------------------------- */

typedef struct {
    int host;               /* host:NOTE, else local:PATH */
    char rel[512];          /* local: vault-relative path; host: the file name there */
    char note[200];         /* host: the host note's name */
    char where[300];        /* for the header line */
} Loot;

static int loot_where(const Ctx *c, const Vault *v, Loot *l, char *err, size_t en)
{
    const char *spec = c->set->credentials;
    memset(l, 0, sizeof *l);
    if (!spec[0]) {
        snprintf(err, en, "no credential store set. Put one in the engagement's .cnotes/config:\n"
                 "  credentials = local:loot.age        (an age file in this engagement)\n"
                 "  credentials = host:vault-server     (the age file on a host you control)\n"
                 "cnotes keeps the values encrypted to your age identity, never in the vault.");
        return -1;
    }
    if (!strncmp(spec, "local:", 6)) {
        snprintf(l->rel, sizeof l->rel, "%s", spec + 6);
        snprintf(l->where, sizeof l->where, "local, %.200s/%.80s", v->root, l->rel);
    } else if (!strncmp(spec, "host:", 5)) {
        l->host = 1;
        snprintf(l->note, sizeof l->note, "%s", spec + 5);
        snprintf(l->rel, sizeof l->rel, "cnotes-loot-%s.age",
                 c->set->engagement[0] ? c->set->engagement : "vault");
        snprintf(l->where, sizeof l->where, "on host %.100s (%.80s), fetched over ssh", l->note, l->rel);
    } else {
        snprintf(err, en, "credentials must be local:PATH or host:NOTE (not '%s')", spec);
        return -1;
    }
    (void)v;
    return 0;
}

/* host: fetch the age file to `tmp` (empty if it is not there yet) via the
 * note's ssh session. 0, or -1 said. */
static int host_fetch(const Ctx *c, const Vault *v, const Loot *l, const char *tmp, char *err,
                      size_t en)
{
    long idx = hosts_find(v, c->set->ssh_folder, l->note);
    if (idx < 0) {
        snprintf(err, en, "credentials name host %s, but there is no host note by that name", l->note);
        return -1;
    }
    HostSession hs;
    if (hosts_session(&v->notes[idx], v->notes[idx].title, &hs, err, en) != 0 || !hs.host[0])
        return -1;
    StrVec args = {0};
    hosts_session_args(&hs, &args);         /* ssh's -p/-i/-J then target */
    Buf remote = {0};
    buf_adds(&remote, "if [ -f ~/.cnotes-loot/");
    buf_adds(&remote, l->rel);
    buf_adds(&remote, " ]; then cat ~/.cnotes-loot/");
    buf_adds(&remote, l->rel);
    buf_adds(&remote, "; fi");
    StrVec argv = {0};
    sv_push(&argv, xstrdup("ssh"));
    for (size_t i = 0; i < args.len; i++)
        sv_push(&argv, xstrdup(args.items[i]));
    sv_push(&argv, xstrdup(remote.s));
    sv_push(&argv, NULL);
    buf_free(&remote);
    sv_free(&args);
    Buf out = {0};
    int rc = hosts_run((char *const *)argv.items, &out);
    sv_free(&argv);
    if (rc != 0) {
        buf_free(&out);
        snprintf(err, en, "could not reach host %s to fetch the loot store", l->note);
        return -1;
    }
    write_file_atomic(tmp, out.s ? out.s : "", out.len);    /* empty: a new store */
    buf_free(&out);
    return 0;
}

/* host: push the encrypted store file back. 0, or -1 said. */
static int host_push(const Ctx *c, const Vault *v, const Loot *l, const char *cipher, char *err,
                     size_t en)
{
    long idx = hosts_find(v, c->set->ssh_folder, l->note);
    if (idx < 0)
        return -1;
    HostSession hs;
    if (hosts_session(&v->notes[idx], v->notes[idx].title, &hs, err, en) != 0)
        return -1;
    StrVec args = {0};
    hosts_session_args(&hs, &args);
    size_t ndata;
    char *data = read_file_len(cipher, &ndata);
    if (!data)
        return -1;
    Buf remote = {0};
    buf_adds(&remote, "mkdir -p ~/.cnotes-loot && chmod 700 ~/.cnotes-loot && cat > ~/.cnotes-loot/");
    buf_adds(&remote, l->rel);
    buf_adds(&remote, " && chmod 600 ~/.cnotes-loot/");
    buf_adds(&remote, l->rel);
    StrVec argv = {0};
    sv_push(&argv, xstrdup("ssh"));
    for (size_t i = 0; i < args.len; i++)
        sv_push(&argv, xstrdup(args.items[i]));
    sv_push(&argv, xstrdup(remote.s));
    sv_push(&argv, NULL);
    buf_free(&remote);
    sv_free(&args);
    Buf out = {0};
    int rc = hosts_run_in((char *const *)argv.items, data, ndata, &out);
    free(data);
    sv_free(&argv);
    buf_free(&out);
    if (rc != 0) {
        snprintf(err, en, "could not push the loot store to host %s", l->note);
        return -1;
    }
    return 0;
}

/* --- encrypt and decrypt ---------------------------------------------- */

/* The store's plaintext (the ".age" ciphertext decrypted), "" if there is
 * none yet. NULL with a message on a real failure. Caller frees. */
static char *store_read(const Ctx *c, const Vault *v, const Loot *l, char *err, size_t en)
{
    char *cipher_abs;
    char *fetched = NULL;
    if (l->host) {
        fetched = temp_file(c->root);
        if (!fetched || host_fetch(c, v, l, fetched, err, en) != 0) {
            free(fetched);
            return NULL;
        }
        struct stat st;
        if (stat(fetched, &st) != 0 || st.st_size == 0) {
            unlink(fetched);
            free(fetched);
            return xstrdup("");
        }
        cipher_abs = fetched;
    } else {
        Buf b = {0};
        buf_adds(&b, c->root);
        buf_adds(&b, "/");
        buf_adds(&b, l->rel);
        cipher_abs = buf_take(&b);
        struct stat st;
        if (stat(cipher_abs, &st) != 0) {
            free(cipher_abs);
            return xstrdup("");             /* no store yet */
        }
    }
    char *id = identity_path(c->set);
    if (ensure_identity(id, err, en) != 0) {
        free(id);
        if (fetched)
            unlink(fetched);
        free(cipher_abs);
        return NULL;
    }
    if (!have("age")) {
        snprintf(err, en, "age is not installed (install age; cnotes keeps the loot encrypted "
                 "with it)");
        free(id);
        free(cipher_abs);
        return NULL;
    }
    char *plain = temp_file(c->root);
    char *argv[] = { "age", "-d", "-i", id, "-o", plain, cipher_abs, NULL };
    Buf out = {0};
    int rc = hosts_run_all(argv, &out);
    if (fetched)
        unlink(fetched);
    free(cipher_abs);
    char *result = NULL;
    if (rc != 0) {
        snprintf(err, en, "age could not decrypt the loot store (is %s the right identity?): %s",
                 id, out.s ? out.s : "");
    } else {
        size_t n;
        result = read_file_len(plain, &n);
        if (!result)
            result = xstrdup("");
    }
    if (plain) {
        char zero[1] = { 0 };
        int fd = open(plain, O_WRONLY | O_TRUNC);
        if (fd >= 0) {
            (void)!write(fd, zero, 0);
            close(fd);
        }
        unlink(plain);
        free(plain);
    }
    free(id);
    buf_free(&out);
    return result;
}

/* Encrypt `plain` as the store. 0, or -1 said. */
static int store_write(const Ctx *c, const Vault *v, const Loot *l, const char *plain, char *err,
                       size_t en)
{
    char *id = identity_path(c->set);
    if (ensure_identity(id, err, en) != 0 || !have("age")) {
        if (have("age"))
            ;
        else
            snprintf(err, en, "age is not installed");
        free(id);
        return -1;
    }
    char *recip = NULL;
    char *ka[] = { "age-keygen", "-y", id, NULL };
    Buf ro = {0};
    if (hosts_run(ka, &ro) == 0 && ro.s) {
        recip = xstrndup(ro.s, strcspn(ro.s, "\r\n"));
    }
    buf_free(&ro);
    if (!recip || !recip[0]) {
        snprintf(err, en, "could not read the recipient from the age identity %s", id);
        free(recip);
        free(id);
        return -1;
    }
    char *ptmp = temp_file(c->root), *ctmp = temp_file(c->root);
    int rc = -1;
    if (ptmp && ctmp && write_file_atomic(ptmp, plain, strlen(plain)) == 0) {
        char *argv[] = { "age", "-r", recip, "-o", ctmp, ptmp, NULL };
        Buf out = {0};
        int r = hosts_run_all(argv, &out);
        if (r != 0) {
            snprintf(err, en, "age could not encrypt the loot store: %s", out.s ? out.s : "");
        } else if (l->host) {
            rc = host_push(c, v, l, ctmp, err, en);
        } else {
            Buf dst = {0};
            buf_adds(&dst, c->root);
            buf_adds(&dst, "/");
            buf_adds(&dst, l->rel);
            cn_mkdir_parents(dst.s);
            size_t cn;
            char *cdata = read_file_len(ctmp, &cn);
            rc = cdata && write_file_atomic(dst.s, cdata, cn) == 0 ? 0 : -1;
            if (rc != 0)
                snprintf(err, en, "could not write %s", dst.s);
            free(cdata);
            buf_free(&dst);
        }
        buf_free(&out);
    }
    if (ptmp) {
        int fd = open(ptmp, O_WRONLY | O_TRUNC);
        if (fd >= 0)
            close(fd);
        unlink(ptmp);
    }
    if (ctmp)
        unlink(ctmp);
    free(ptmp);
    free(ctmp);
    free(recip);
    free(id);
    return rc;
}

/* --- the store's lines ------------------------------------------------- */

/* A line's field: account \t source \t type \t validated \t value (value
 * last, to end of line). */
static void field(const char *line, int which, char *out, size_t n, const char **value)
{
    *value = NULL;
    const char *p = line;
    for (int i = 0; i < which && p; i++) {
        const char *tab = strchr(p, '\t');
        p = tab ? tab + 1 : NULL;
    }
    if (!p) {
        out[0] = '\0';
        return;
    }
    const char *e = strchr(p, '\t');
    if (which == 4 || !e) {                 /* the value, to the end */
        snprintf(out, n, "%s", p);
        *value = p;
    } else {
        snprintf(out, n, "%.*s", (int)(e - p), p);
    }
}

/* --- engagement -------------------------------------------------------- */

int engage_name_ok(const char *s)
{
    if (!*s || strlen(s) > 80 || *s == '.' || *s == '-')
        return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
              *s == '-' || *s == '_' || *s == '.'))
            return 0;
    return 1;
}

int engage_write(const char *dir, const char *rel, const char *text)
{
    Buf p = {0};
    buf_adds(&p, dir);
    buf_adds(&p, "/");
    buf_adds(&p, rel);
    cn_mkdir_parents(p.s);
    int rc = write_file_atomic(p.s, text, strlen(text));
    buf_free(&p);
    return rc;
}

static int engagement_new(const Ctx *c, const char *name, const char *dir)
{
    (void)c;
    if (!engage_name_ok(name)) {
        fprintf(stderr, "cnotes: an engagement's name is letters, digits, - _ . (e.g. "
                "acme-2027-01)\n");
        return 2;
    }
    Buf root = {0};
    buf_adds(&root, dir && dir[0] ? dir : ".");
    buf_adds(&root, "/");
    buf_adds(&root, name);
    struct stat st;
    if (stat(root.s, &st) == 0) {
        fprintf(stderr, "cnotes: %s already exists\n", root.s);
        buf_free(&root);
        return 1;
    }
    cn_mkdir_parents(root.s);
    if (mkdir(root.s, 0700) != 0 && errno != EEXIST) {
        fprintf(stderr, "cnotes: cannot make %s: %s\n", root.s, strerror(errno));
        buf_free(&root);
        return 1;
    }
    char today[16];
    time_t now = cn_now();
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(today, sizeof today, "%Y-%m-%d", &tmv);
    int bad = 0;
    Buf cfg = {0};
    buf_adds(&cfg, "# This vault is a cnotes engagement.\n");
    buf_adds(&cfg, "engagement = ");
    buf_adds(&cfg, name);
    buf_adds(&cfg, "\ncredentials = local:loot.age\n");
    bad |= engage_write(root.s, ".cnotes/config", cfg.s);
    buf_free(&cfg);
    Buf scope = {0};
    buf_adds(&scope, "---\nengagement: ");
    buf_adds(&scope, name);
    buf_adds(&scope, "\nstarted: ");
    buf_adds(&scope, today);
    buf_adds(&scope, "\n---\n# Scope\n\n## In scope\n\n- \n\n## Out of scope\n\n- \n\n"
                     "## Contacts\n\n- \n");
    bad |= engage_write(root.s, "scope.md", scope.s);
    buf_free(&scope);
    bad |= engage_write(root.s, "roe.md",
                    "# Rules of engagement\n\n- Window: \n- Allowed: \n- Not allowed: \n"
                    "- Report to: \n- Emergency contact: \n");
    bad |= engage_write(root.s, "loot.md",
                    "# Loot\n\nCredentials and hashes are kept **encrypted** by `cnotes loot`, "
                    "not here. This note is the index: what was found, where, and whether it "
                    "still works. `cnotes loot` lists them (values hidden); `cnotes loot show "
                    "ACCOUNT` puts one on the clipboard.\n");
    bad |= engage_write(root.s, "findings/README.md",
                    "# Findings\n\nOne note per finding. `cnotes finding collect` makes them from what the tools "
                    "found, `cnotes finding new TITLE` one of your own; `cnotes findings` lists them, "
                    "`cnotes finding report` puts them in one report.\n");
    bad |= engage_write(root.s, "hosts/README.md",
                    "# Hosts\n\nOne note per host, filed by address by the scanners.\n");
    bad |= engage_write(root.s, "evidence/README.md",
                    "# Evidence\n\nTool output, kept whole. The activity log (log.md) names "
                    "each file by its SHA-256.\n");
    Buf readme = {0};
    buf_adds(&readme, "---\nengagement: ");
    buf_adds(&readme, name);
    buf_adds(&readme, "\n---\n# ");
    buf_adds(&readme, name);
    buf_adds(&readme, "\n\nAn engagement. [[scope]], [[roe]], [[loot]].\n\n"
                      "Credentials: local, loot.age (set in .cnotes/config).\n\n"
                      "Scan with `cnotes nmap`; `cnotes import` files the other tools' "
                      "output. `cnotes finding collect` makes a note of each thing they found, "
                      "`cnotes finding report` the report.\n");
    bad |= engage_write(root.s, "README.md", readme.s);
    buf_free(&readme);
    if (bad) {
        fprintf(stderr, "cnotes: some files could not be written in %s\n", root.s);
        buf_free(&root);
        return 1;
    }
    printf("made the engagement %s in %s\n", name, root.s);
    printf("  cnotes --vault %s nmap top 10.0.0.0/24\n", root.s);
    printf("  (or cd %s && cnotes)\n", root.s);
    printf("Credentials: local, %s/loot.age (change it in %s/.cnotes/config)\n", root.s, root.s);
    buf_free(&root);
    return 0;
}

static int count_notes(const Vault *v, const char *folder)
{
    int n = 0;
    size_t fl = strlen(folder);
    for (size_t i = 0; i < v->count; i++)
        if (!strncmp(v->notes[i].rel, folder, fl) && v->notes[i].rel[fl] == '/' && !str_ieq(v->notes[i].title, "README"))
            n++;
    return n;
}

int cmd_engagement(const Ctx *c, const Vault *v)
{
    if (c->argc >= 1 && !strcmp(c->argv[0], "new")) {
        const char *dir = NULL, *name = NULL;
        for (int i = 1; i < c->argc; i++) {
            if (!strcmp(c->argv[i], "--dir") && i + 1 < c->argc)
                dir = c->argv[++i];
            else if (c->argv[i][0] != '-' && !name)
                name = c->argv[i];
            else {
                fprintf(stderr, "usage: cnotes engagement new NAME [--dir DIR]\n");
                return 2;
            }
        }
        if (!name) {
            fprintf(stderr, "usage: cnotes engagement new NAME [--dir DIR]\n");
            return 2;
        }
        return engagement_new(c, name, dir);
    }
    if (c->argc) {
        fprintf(stderr, "usage: cnotes engagement new NAME [--dir DIR]\n"
                "       cnotes engagement            where this engagement stands\n");
        return 2;
    }
    const Settings *s = c->set;
    if (!s->engagement[0]) {
        printf("This vault is not an engagement (no engagement set in .cnotes/config).\n"
               "cnotes engagement new NAME makes one.\n");
        return 0;
    }
    printf("Engagement: %s\n", s->engagement);
    char err[300];
    Loot l;
    if (loot_where(c, v, &l, err, sizeof err) == 0)
        printf("Credentials: %s\n", l.where);
    else
        printf("Credentials: not set (cnotes loot says how)\n");
    size_t open, all = findings_count(v, &open);
    printf("Hosts: %d    Findings: %zu", count_notes(v, s->ssh_folder[0] ? s->ssh_folder : "hosts"), all);
    if (all)
        printf(", %zu open", open);
    printf("\n");
    char *scope = NULL;
    Buf sp = {0};
    buf_adds(&sp, c->root);
    buf_adds(&sp, "/scope.md");
    scope = read_file(sp.s);
    buf_free(&sp);
    if (scope && strstr(scope, "## In scope")) {
        printf("\nScope (scope.md):\n");
        const char *p = strstr(scope, "## In scope");
        for (int shown = 0; p && *p && shown < 12; ) {
            const char *e = strchr(p, '\n');
            printf("  %.*s\n", (int)(e ? e - p : (long)strlen(p)), p);
            p = e ? e + 1 : NULL;
            shown++;
        }
    }
    free(scope);
    return 0;
}

/* --- loot -------------------------------------------------------------- */

static void loot_header(const Loot *l)
{
    printf("Credentials: %s\n", l->where);
}

int cmd_loot(const Ctx *c, const Vault *v)
{
    char err[400];
    Loot l;
    if (loot_where(c, v, &l, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    const char *sub = c->argc ? c->argv[0] : "list";
    if (strcmp(sub, "list") && strcmp(sub, "add") && strcmp(sub, "show") && strcmp(sub, "rm")) {
        fprintf(stderr, "usage: cnotes loot [list] | add ACCOUNT [--where W] [--type T] "
                "[--value V|--stdin] | show ACCOUNT | rm ACCOUNT\n");
        return 2;
    }
    char *plain = store_read(c, v, &l, err, sizeof err);
    if (!plain) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    int rc = 0;
    if (!strcmp(sub, "list")) {
        loot_header(&l);
        int n = 0;
        printf("%-24s %-20s %-12s %-12s %s\n", "ACCOUNT", "WHERE", "TYPE", "VALIDATED", "VALUE");
        for (const char *p = plain; *p; ) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            if (len && *p != '#') {
                char *line = xstrndup(p, len);
                char a[80], w[80], t[40], val[40];
                const char *vp;
                field(line, 0, a, sizeof a, &vp);
                field(line, 1, w, sizeof w, &vp);
                field(line, 2, t, sizeof t, &vp);
                field(line, 3, val, sizeof val, &vp);
                if (a[0]) {
                    printf("%-24s %-20s %-12s %-12s %s\n", a, w, t, val, "••••••••");
                    n++;
                }
                free(line);
            }
            p = e ? e + 1 : p + len;
        }
        if (!n)
            printf("(nothing yet: cnotes loot add ACCOUNT --value ... --where \"10.0.0.5 SMB\")\n");
        printf("\nShow one on the clipboard: cnotes loot show ACCOUNT\n");
    } else if (!strcmp(sub, "show")) {
        if (c->argc < 2) {
            fprintf(stderr, "cnotes loot show ACCOUNT\n");
            rc = 2;
            goto done;
        }
        char *found = NULL;
        for (const char *p = plain; *p && !found; ) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            char *line = xstrndup(p, len);
            char a[80];
            const char *vp;
            field(line, 0, a, sizeof a, &vp);
            if (!strcmp(a, c->argv[1])) {
                field(line, 4, a, 1, &vp);
                found = xstrdup(vp ? vp : "");
            }
            free(line);
            p = e ? e + 1 : p + len;
        }
        if (!found) {
            fprintf(stderr, "cnotes: no loot for '%s' (cnotes loot lists them)\n", c->argv[1]);
            rc = 1;
        } else {
            const char *via = NULL;
            if (cn_clip_hold(c->set, found, 30, &via) == 0)
                printf("the value for %s is on the clipboard (%s) for 30 seconds\n", c->argv[1], via);
            else {
                fprintf(stderr, "cnotes: no clipboard program took it (wl-copy, xclip or xsel)\n");
                rc = 1;
            }
            secret_wipe(found, strlen(found));
            free(found);
        }
    } else {                                /* add or rm: change the store */
        Buf out = {0};
        int changed = 0, existed = 0;
        const char *acct = c->argc >= 2 ? c->argv[1] : NULL;
        if (!acct) {
            fprintf(stderr, "cnotes loot %s ACCOUNT\n", sub);
            rc = 2;
            goto done;
        }
        if (strchr(acct, '\t') || strchr(acct, '\n')) {
            fprintf(stderr, "cnotes: an account name has no tab or newline\n");
            rc = 2;
            goto done;
        }
        for (const char *p = plain; *p; ) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            char *line = xstrndup(p, len);
            char a[80];
            const char *vp;
            field(line, 0, a, sizeof a, &vp);
            if (len && *p != '#' && !strcmp(a, acct)) {
                existed = 1;                /* drop the old (add replaces; rm removes) */
            } else if (len && *p != '#') {  /* (the header is rewritten below) */
                buf_add(&out, p, len);
                buf_adds(&out, "\n");
            }
            free(line);
            p = e ? e + 1 : p + len;
        }
        if (!strcmp(sub, "add")) {
            const char *where = "", *type = "cleartext", *value = NULL;
            char *from_stdin = NULL;
            for (int i = 2; i < c->argc; i++) {
                if (!strcmp(c->argv[i], "--where") && i + 1 < c->argc)
                    where = c->argv[++i];
                else if (!strcmp(c->argv[i], "--type") && i + 1 < c->argc)
                    type = c->argv[++i];
                else if (!strcmp(c->argv[i], "--value") && i + 1 < c->argc)
                    value = c->argv[++i];
                else if (!strcmp(c->argv[i], "--stdin")) {
                    Buf in = {0};
                    char ch[4096];
                    size_t got;
                    while ((got = fread(ch, 1, sizeof ch, stdin)) > 0)
                        buf_add(&in, ch, got);
                    while (in.len && (in.s[in.len - 1] == '\n' || in.s[in.len - 1] == '\r'))
                        in.s[--in.len] = '\0';
                    from_stdin = in.s ? buf_take(&in) : xstrdup("");
                } else {
                    fprintf(stderr, "cnotes: loot add: '%s'?\n", c->argv[i]);
                    free(from_stdin);
                    buf_free(&out);
                    rc = 2;
                    goto done;
                }
            }
            if (!value && !from_stdin) {
                fprintf(stderr, "cnotes loot add ACCOUNT --value V   (or --stdin to type it)\n");
                buf_free(&out);
                rc = 2;
                goto done;
            }
            const char *val = value ? value : from_stdin;
            char today[16];
            time_t now = cn_now();
            struct tm tmv;
            localtime_r(&now, &tmv);
            strftime(today, sizeof today, "%Y-%m-%d", &tmv);
            char clean_w[200], clean_t[60];
            snprintf(clean_w, sizeof clean_w, "%s", where);
            snprintf(clean_t, sizeof clean_t, "%s", type);
            for (char *x = clean_w; *x; x++)
                if (*x == '\t' || *x == '\n')
                    *x = ' ';
            for (char *x = clean_t; *x; x++)
                if (*x == '\t' || *x == '\n')
                    *x = ' ';
            Buf line = {0};
            buf_adds(&line, acct);
            buf_adds(&line, "\t");
            buf_adds(&line, clean_w);
            buf_adds(&line, "\t");
            buf_adds(&line, clean_t);
            buf_adds(&line, "\t");
            buf_adds(&line, today);
            buf_adds(&line, "\t");
            for (const char *x = val; *x; x++)      /* value: one line */
                if (*x != '\n' && *x != '\r')
                    buf_add(&line, x, 1);
            buf_adds(&line, "\n");
            buf_adds(&out, line.s);
            secret_wipe(line.s, line.len);
            buf_free(&line);
            if (from_stdin) {
                secret_wipe(from_stdin, strlen(from_stdin));
                free(from_stdin);
            }
            changed = 1;
        } else {                            /* rm */
            if (!existed) {
                fprintf(stderr, "cnotes: no loot for '%s'\n", acct);
                buf_free(&out);
                rc = 1;
                goto done;
            }
            changed = 1;
        }
        if (changed) {
            Buf full = {0};
            buf_adds(&full, "# cnotes loot (encrypted; account<TAB>where<TAB>type<TAB>validated<TAB>value)\n");
            buf_adds(&full, out.s ? out.s : "");
            if (store_write(c, v, &l, full.s, err, sizeof err) != 0) {
                fprintf(stderr, "cnotes: %s\n", err);
                rc = 1;
            } else {
                loot_header(&l);
                printf("%s %s\n", !strcmp(sub, "add") ? (existed ? "updated" : "stored") : "removed",
                       acct);
                ev_log_note(c->root, !strcmp(sub, "add")
                            ? "loot added (value not logged)" : "loot removed");
            }
            secret_wipe(full.s, full.len);
            buf_free(&full);
        }
        secret_wipe(out.s ? out.s : "", out.len);
        buf_free(&out);
    }
done:
    secret_wipe(plain, strlen(plain));
    free(plain);
    return rc;
}
