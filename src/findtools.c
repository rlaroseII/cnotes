/*
 * Findings from what the tools say (findtools.h).
 */
#define _XOPEN_SOURCE 700
#include "findtools.h"

#include "cvss.h"
#include "harden.h"
#include "hosts.h"
#include "json.h"
#include "nmapxml.h"
#include "xml.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* --- cnotes harden --------------------------------------------------------- */

/* What each check's failing is called in a report, and why it matters. */
static const struct {
    const char *id, *title, *about;
} HARDEN[] = {
    { "ssh-root-login", "Root can log in over ssh with a password",
      "Every machine has an account called root, so whoever reaches the ssh port needs to guess only its password, as "
      "often as they like. One hit gives them the whole machine, and the log says it was root, not who it was." },
    { "ssh-empty-password", "ssh lets in accounts that have no password",
      "An account without a password is open to anybody who knows or guesses its name. With `PermitEmptyPasswords` on, "
      "that is so from the network too, not only at the machine." },
    { "no-password", "Accounts without a password",
      "Anybody who is at the machine, or on it already as somebody else, can become such an account by naming it: "
      "nothing is asked." },
    { "root-twins", "More than one account with root's user ID",
      "User ID 0 is root, whatever the account is called. A second one is a way in that lists of administrators leave "
      "out, which is why attackers make them." },
    { "firewall", "No firewall is on",
      "Everything that listens on the machine can be reached by everyone who can reach the machine: also what was "
      "installed by accident, and what listens only since the last update." },
    { "key-files", "Key system files open to the wrong accounts",
      "These files hold the accounts, the password hashes or the rules for who becomes root. An account that can change "
      "them can make itself root; one that can read the hashes can try passwords against them elsewhere, unseen." },
    { "open-databases", "Databases and admin ports that the network can reach",
      "These services are meant for one application or one administrator, and several ask for no password as installed. "
      "Whoever reaches them reaches the data itself, past every check the application makes." },
    { "ssh-passwords", "ssh accepts passwords",
      "A password can be guessed, known from another site's leak, or typed into a false login page. An ssh key is too "
      "long to guess and never leaves its owner's machine." },
    { "ssh-weak-crypto", "The ssh server accepts weak algorithms",
      "These algorithms have known weaknesses. Present clients do not need them; an old one still gets a connection "
      "built on them, which is easier to read or alter than it need be." },
    { "ssh-weak-keys", "Weak ssh keys can log in",
      "Keys this short, or of this kind, are no longer thought safe against a well-equipped attacker, who then logs in "
      "as their owner without touching the owner's machine." },
    { "mandatory-access", "SELinux or AppArmor is off",
      "Both hold each service to what it needs. Without them, a hole in one service gives everything that service's "
      "account can reach, and a hole in one that runs as root gives the machine." },
    { "crypto-policy", "The system's crypto policy is weakened",
      "The policy decides which TLS, ssh and Kerberos algorithms the machine's programs accept. Weakened for one that "
      "needed it, it lets all of them accept algorithms with known weaknesses." },
    { "old-hashes", "Passwords kept in an old, weak form",
      "If the file with the password hashes is ever read, the old forms give up their passwords far faster than the "
      "present ones, and people use the same password elsewhere." },
    { "world-writable", "System files that every account can change",
      "Any account, a service's included, can change what these files say or do. Whoever uses them next, often root, "
      "does what they say." },
    { "shared-folders", "Shared folders where people can replace each other's files",
      "Without the sticky bit, anybody may delete or replace any file in the folder, so a program that trusts a file it "
      "put there can be handed another one." },
    { "kernel", "Kernel protections are turned off",
      "These settings make a hole in a program harder to use: memory addresses that cannot be predicted, links in shared "
      "folders that are not followed, kernel messages kept from ordinary accounts. Each one that is off is a step an "
      "attacker is spared." },
    { "clear-text", "Services that send passwords in the clear",
      "telnet, ftp and the r-services send the name and the password, and all that follows, as readable text; tftp asks "
      "for neither. Anybody on the path between, the same network included, can read them and use them." },
    { "logs-kept", "Logs are lost at every restart",
      "After a break-in the log is what says how and when. Kept only in memory, it is gone with the first restart, an "
      "attacker's included." },
    { "clock", "The clock is not kept in step",
      "Certificates, Kerberos tickets and one-time codes fail when the clock is off, and the log lines of two machines "
      "cannot be put in order, which is what an investigation starts with." },
    { "firewall-range", "The firewall lets in a wide range of ports",
      "The range is open to whatever comes to listen in it: a test server, a debug port, an attacker's own. Nobody sees "
      "the difference, since the firewall was told to let it in." },
    { "ssh-x11", "ssh forwards X11",
      "With X11 forwarding on, a server that has been broken into can reach back to the screen of whoever connects with "
      "it, to read keys and windows." },
    { "redirects", "The machine obeys network redirects",
      "A redirect tells a machine to send its traffic another way. Anybody on the same network can send one, and so put "
      "themselves in the path." },
    { "password-age", "Passwords without an end date",
      "A password that leaked years ago still works. Present advice (NIST SP 800-63B) is to change a password when there "
      "is a sign that it leaked, not on a timer, so this matters where a policy or an audit asks for an end date." },
    { "sudo-no-password", "sudo asks for no password",
      "Whoever gets into such an account, by a stolen key or a screen left unlocked, is root at once, with nothing more "
      "to know." },
    { "audit", "Auditing is off",
      "The audit log records who changed accounts, rules and key files. Without it, what happened has to be put together "
      "from logs that say less." },
    { "no-owner", "Files whose owner is gone",
      "The files belong to a user number nobody has now. The next account made may be given that number, and the files "
      "with it." },
};

int fd_harden_words(const char *id, const char **title, const char **about)
{
    for (size_t k = 0; k < sizeof HARDEN / sizeof HARDEN[0]; k++)
        if (!strcmp(HARDEN[k].id, id)) {
            *title = HARDEN[k].title;
            *about = HARDEN[k].about;
            return 1;
        }
    return 0;
}

static FdPlace *place_on(FdFound *f, const FdHost *h, const char *where, int state, const char *seen, const char *what)
{
    FdPlace *x = fd_place(&f->places, h->name, where, state, seen, what);
    x->link = h->link ? xstrdup(h->link) : NULL;
    return x;
}

static FdFound *harden_found(FdFounds *out, int check, const char *tool)
{
    char *key = fd_key("harden", HD_CHECKS[check].id);
    const char *title = HD_CHECKS[check].todo, *about = "";
    fd_harden_words(HD_CHECKS[check].id, &title, &about);
    int l = HD_CHECKS[check].level;
    FdFound *f = fd_found(out, key, title, l == HD_HIGH ? FD_HIGH : l == HD_MEDIUM ? FD_MEDIUM : FD_LOW, tool);
    free(key);
    if (!f->about)
        f->about = xstrdup(about);
    return f;
}

/* "Checked 2026-12-24 14:05" at the start of a part. */
static void checked(const char *part, char out[20])
{
    const char *p = strstr(part, "Checked 2");
    fd_when(p ? p + 8 : "", out);
}

/* The names in `backticks` on this line: marked in `is` as `val`. */
static void names_on(const char *p, size_t l, int *is, int val)
{
    for (const char *q = p, *e = p + l; (q = memchr(q, '`', (size_t)(e - q)));) {
        const char *z = memchr(q + 1, '`', (size_t)(e - q - 1));
        if (!z)
            return;
        int k = hd_check(q + 1, (size_t)(z - q - 1));
        if (k >= 0)
            is[k] = val;
        q = z + 1;
        if (q >= e)
            return;
    }
}

static int starts(const char *p, size_t l, const char *with)
{
    size_t n = strlen(with);
    return l >= n && !strncmp(p, with, n);
}

void fd_from_harden(const char *part, const FdHost *h, FdFounds *out)
{
    enum { GONE, OPEN, UNKNOWN, ACCEPTED };
    int is[HD_MAX] = { 0 }, now = -1;
    char seen[20];
    checked(part, seen);
    if (!seen[0])
        return;
    char *found[HD_MAX] = { NULL }, *fix[HD_MAX] = { NULL };
    for (const char *p = part; *p;) {
        size_t l = strcspn(p, "\n");
        if (starts(p, l, "### ")) {
            break;                          /* (Lynis's own) */
        } else if (starts(p, l, "- [")) {
            const char *id = NULL, *z = NULL;       /* "(`id`, high)" */
            for (const char *q = p; q + 2 < p + l && !id; q++)
                if (q[0] == '(' && q[1] == '`')
                    id = q + 2;
            z = id ? memchr(id, '`', (size_t)(p + l - id)) : NULL;
            now = z ? hd_check(id, (size_t)(z - id)) : -1;
            const char *fixed = strstr(p, ": fixed 2");
            if (now >= 0)
                is[now] = p[3] != ' ' && fixed && fixed < p + l ? GONE : UNKNOWN;
        } else if (now >= 0 && starts(p, l, "  - Found: ")) {
            free(found[now]);
            found[now] = xstrndup(p + 11, l - 11);
            is[now] = OPEN;
        } else if (now >= 0 && starts(p, l, "  - Fix: ")) {
            free(fix[now]);
            fix[now] = xstrndup(p + 9, l - 9);
        } else if (starts(p, l, "- Accepted here")) {
            names_on(p, l, is, ACCEPTED);
        } else if (starts(p, l, "- Not known")) {
            names_on(p, l, is, UNKNOWN);
        }
        p += l + (p[l] == '\n');
    }
    for (int k = 0; HD_CHECKS[k].id; k++) {
        if (is[k] != UNKNOWN) {
            FdFound *f = harden_found(out, k, "cnotes harden");
            FdPlace *x = place_on(f, h, "", is[k] == OPEN ? FD_OPEN : is[k] == ACCEPTED ? FD_ACCEPTED : FD_FIXED, seen,
                                  found[k] ? found[k] : "");
            if (is[k] == OPEN && fix[k])
                x->fix = xstrdup(fix[k]);
        }
        free(found[k]);
        free(fix[k]);
    }
}

/* --- cnotes patches -------------------------------------------------------- */

static void minute(long long t, char out[20])
{
    time_t tt = (time_t)t;
    struct tm tmv;
    out[0] = '\0';
    if (t > 0 && localtime_r(&tt, &tmv))
        strftime(out, 20, "%Y-%m-%d %H:%M", &tmv);
}

void fd_from_patches(const Patches *p, const FdHost *h, FdFounds *out)
{
    char seen[20];
    minute(p->at, seen);
    if (!seen[0] || (!p->known && !p->len))
        return;                             /* nobody knows */
    static const int LEVEL[PT_LEVELS] = { [PT_CRITICAL] = FD_CRITICAL, [PT_IMPORTANT] = FD_HIGH,
        [PT_MODERATE] = FD_MEDIUM, [PT_LOW] = FD_LOW, [PT_UNRATED] = FD_UNRATED };
    FdFound *f = fd_found(out, "patches/missing", "Security updates are missing", FD_UNRATED, "cnotes patches");
    if (!f->about)
        f->about = xstrdup("Each of these updates closes a hole that is public by now: its advisory says what it is, "
                           "and often there is code to use it, too. Until the update is in, the machine has the hole.");
    if (!p->len) {
        if (p->known && !pt_unsure(p))
            place_on(f, h, "", FD_FIXED, seen, "");
        return;
    }
    minute(p->known ? p->at : p->seen, seen);
    Buf b = {0};
    char w[600];
    pt_words(p, w, sizeof w);
    buf_adds(&b, w);
    buf_adds(&b, ": ");
    for (size_t i = 0; i < p->len; i++) {
        const PtUpdate *u = &p->items[i];
        if (LEVEL[u->level] < f->level)     /* (the worst of all the hosts') */
            f->level = LEVEL[u->level];
        if (i == 8) {
            snprintf(w, sizeof w, " and %zu more", p->len - i);
            buf_adds(&b, w);
        }
        if (i >= 8)
            continue;
        buf_adds(&b, i ? ", " : "");
        char *c = fd_code(u->source, 80);
        buf_adds(&b, c);
        free(c);
        if (u->cves.len) {
            snprintf(w, sizeof w, u->cves.len > 1 ? " (%s and %zu more)" : " (%s)", u->cves.items[0], u->cves.len - 1);
            buf_adds(&b, w);
        }
    }
    FdPlace *x = place_on(f, h, "", FD_OPEN, seen, b.s);
    buf_free(&b);
    Buf fx = {0};
    buf_adds(&fx, "`");
    buf_adds(&fx, pt_install(p));
    buf_adds(&fx, "`, then a restart if it says so");
    x->fix = buf_take(&fx);
}

/* --- cnotes ir and drift --------------------------------------------------- */

static void looks(const char *text, const char *kind, const char *tool, const char *title, const char *about,
                  const char *fix, const FdHost *h, FdFounds *out)
{
    const char *best = NULL;
    char when[20] = "";
    size_t kl = strlen(kind);
    for (const char *p = text; *p;) {       /* "## 2026-12-23 22:23 drift", the newest */
        size_t l = strcspn(p, "\n");
        if (l == 3 + 16 + 1 + kl && !strncmp(p, "## 2", 4) && !strncmp(p + 20, kind, kl) &&
            strncmp(p + 3, when, 16) >= 0) {
            snprintf(when, sizeof when, "%.16s", p + 3);
            best = p + l;
        }
        p += l + (p[l] == '\n');
    }
    if (!best)
        return;
    char *key = fd_key(tool, h->name);
    Buf t = {0};
    buf_adds(&t, title);
    buf_adds(&t, h->name);
    char prog[40];
    snprintf(prog, sizeof prog, "cnotes %.20s", tool);
    FdFound *f = fd_found(out, key, t.s, FD_UNRATED, prog);
    buf_free(&t);
    free(key);
    if (!f->about) {
        f->about = xstrdup(about);
        f->fix = xstrdup(fix);
    }
    for (const char *p = best + (*best == '\n'); *p && strncmp(p, "## ", 3) && strncmp(p, "<!-- cnotes:", 12);) {
        size_t l = strcspn(p, "\n");
        if (starts(p, l, "- [ ] ")) {
            char *w = xstrndup(p + 6, l - 6);
            place_on(f, h, "", FD_OPEN, when, w);
            free(w);
        }
        p += l + (p[l] == '\n');
    }
}

void fd_from_looks(const char *text, const FdHost *h, FdFounds *out)
{
    looks(text, "evidence collected", "ir", "Traces to explain on ",
          "A break-in often leaves such things behind, and ordinary work does too. Each line is a fact, not a verdict: "
          "somebody who knows the machine has to say which it is.",
          "Find out what each one is. What nobody can explain makes this an incident: keep the machine as it is, and "
          "collect what it can still tell before anything is cleaned up.", h, out);
    looks(text, "drift", "drift", "Changes nobody has explained on ",
          "The machine is not as it was when it was last known to be good, and no update accounts for the difference.",
          "Find out who made each change, and why. One that nobody can explain is to be treated as an incident.", h, out);
}

/* --- nmap: the services ---------------------------------------------------- */

static const struct {
    const char *port, *name;                /* nmap's name for the service */
    const char *check, *what;
} SERVICES[] = {
    { "21/tcp", "ftp", "clear-text", "ftp" }, { "23/tcp", "telnet", "clear-text", "telnet" },
    { "512/tcp", "exec", "clear-text", "rexec" }, { "513/tcp", "login", "clear-text", "rlogin" },
    { "514/tcp", "shell", "clear-text", "rsh" }, { "69/udp", "tftp", "clear-text", "tftp" },
    { "1433/tcp", "ms-sql-s", "open-databases", "SQL Server" }, { "1521/tcp", "oracle-tns", "open-databases", "Oracle" },
    { "2375/tcp", "docker", "open-databases", "Docker's API without TLS" },
    { "2379/tcp", "etcd-client", "open-databases", "etcd" }, { "3306/tcp", "mysql", "open-databases", "MySQL" },
    { "5432/tcp", "postgresql", "open-databases", "PostgreSQL" }, { "5984/tcp", "couchdb", "open-databases", "CouchDB" },
    { "6379/tcp", "redis", "open-databases", "Redis" }, { "9042/tcp", "cassandra-native", "open-databases", "Cassandra" },
    { "9200/tcp", "wap-wsp", "open-databases", "Elasticsearch" }, { "11211/tcp", "memcache", "open-databases", "memcached" },
    { "11211/udp", "memcache", "open-databases", "memcached" }, { "27017/tcp", "mongodb", "open-databases", "MongoDB" },
};
#define NSERVICES (sizeof SERVICES / sizeof SERVICES[0])

/* Cell k (from 0) of a table's row, trimmed, into out. */
static void row_cell(const char *p, size_t l, int k, char *out, size_t n)
{
    const char *e = p + l, *q = p + 1;
    for (; k > 0 && q < e; q++)
        if (*q == '|' && q[-1] != '\\')
            k--;
    const char *z = q;
    while (z < e && !(*z == '|' && z[-1] != '\\'))
        z++;
    while (q < z && *q == ' ')
        q++;
    while (z > q && z[-1] == ' ')
        z--;
    snprintf(out, n, "%.*s", k > 0 ? 0 : (int)(z - q > 300 ? 300 : z - q), q);
}

void fd_from_services(const char *part, const FdHost *h, FdFounds *out)
{
    int known[NSERVICES] = { 0 };
    char newest[20] = "";
    for (int pass = 0; pass < 2; pass++) {
        for (const char *p = part; *p;) {
            size_t l = strcspn(p, "\n");
            if (*p == '|' && l > 3 && isdigit((unsigned char)p[2])) {
                char port[24], state[24], name[80], version[320], seen[40];
                row_cell(p, l, 0, port, sizeof port);
                row_cell(p, l, 1, state, sizeof state);
                row_cell(p, l, 2, name, sizeof name);
                row_cell(p, l, 3, version, sizeof version);
                row_cell(p, l, 5, seen, sizeof seen);
                if (!pass) {
                    char at[20];
                    fd_when(seen, at);
                    if (strcmp(at, newest) > 0)
                        snprintf(newest, sizeof newest, "%s", at);
                } else if (!strcmp(state, "open")) {
                    int tls = strstr(name, "(ssl)") != NULL;
                    char bare[80];
                    snprintf(bare, sizeof bare, "%.*s", (int)strcspn(name, " ?"), name);
                    for (size_t k = 0; k < NSERVICES; k++) {
                        int here = !strcmp(port, SERVICES[k].port);
                        /* (by its name on another port; what else sits on this port is not it) */
                        if ((!here && strcmp(bare, SERVICES[k].name)) || strcmp(strchr(port, '/') ? strchr(port, '/') : "",
                                                                               strchr(SERVICES[k].port, '/')))
                            continue;
                        if (here && version[0] && bare[0] && strcmp(bare, SERVICES[k].name) &&
                            strcmp(SERVICES[k].name, "wap-wsp") && strcmp(SERVICES[k].name, "docker") &&
                            strcmp(SERVICES[k].name, "etcd-client"))
                            continue;       /* probed, and something else */
                        if (tls && !strcmp(SERVICES[k].check, "clear-text"))
                            continue;
                        known[k] |= here;
                        Buf w = {0};
                        buf_adds(&w, SERVICES[k].what);
                        if (version[0]) {
                            char *c = fd_code(version, 160);
                            buf_adds(&w, ": ");
                            buf_adds(&w, c);
                            free(c);
                        }
                        FdFound *f = harden_found(out, hd_check(SERVICES[k].check, strlen(SERVICES[k].check)),
                                                  "cnotes nmap");
                        place_on(f, h, port, FD_OPEN, seen, w.s)->fix =
                            xstrdup(!strcmp(SERVICES[k].check, "clear-text")
                                        ? "turn it off: ssh, sftp and scp do the same work encrypted"
                                        : "have it listen on 127.0.0.1 if only that machine uses it, else let the "
                                          "firewall pass only the addresses that need it");
                        buf_free(&w);
                        break;
                    }
                }
            }
            p += l + (p[l] == '\n');
        }
        if (!newest[0])
            return;                         /* no port seen yet */
    }
    for (size_t k = 0; k < NSERVICES; k++)  /* the others are not there now */
        if (!known[k])
            place_on(harden_found(out, hd_check(SERVICES[k].check, strlen(SERVICES[k].check)), "cnotes nmap"), h,
                     SERVICES[k].port, FD_FIXED, newest, "");
}

/* --- the scanners' files: what they share ----------------------------------- */

/* May these words hold a password or the like? */
static int secretish(const char *s)
{
    static const char *const W[] = { "passw", "passphrase", "credential", "secret", "token", "community", "private key",
        "api key", "api_key", "apikey", "hash:", "ntlm", "username", "default account", "default login", "pw '",
        "logged in", "log in with", "cookie:", "authorization", NULL };
    for (int k = 0; W[k]; k++)
        if (str_istr(s, W[k]))
            return 1;
    return 0;
}

/* `s` for "What was found": some words on one line, unless they may hold a
 * secret. Caller frees. */
static char *said(const char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    if (!*s)
        return xstrdup("");
    if (secretish(s))
        return xstrdup("the scanner's file has it: it may hold a secret, so it is not copied here");
    return fd_words_line(s, 240);
}

/* Lines a scanner broke to fit a page, joined again: a line goes on in the
 * next unless that one is empty, a list's item or indented more. */
static char *unwrap(const char *s)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    size_t was = 0;
    for (const char *p = s; *p;) {
        size_t l = strcspn(p, "\n"), in = strspn(p, " \t");
        const char *q = p + in;
        size_t n = l > in ? l - in : 0;
        while (n && isspace((unsigned char)q[n - 1]))
            n--;
        int item = n > 1 && ((strchr("-*+", *q) && q[1] == ' ') ||
                             (isdigit((unsigned char)*q) && n > 2 && strchr(".)", q[strspn(q, "0123456789")]) &&
                              q[strspn(q, "0123456789")]));
        int joined = b.len && b.s[b.len - 1] != '\n' && n && !item && in <= was + 2;
        if (joined)
            buf_adds(&b, " ");
        else if (b.len)
            buf_adds(&b, "\n");
        buf_add(&b, q, n);
        if (!n)
            buf_adds(&b, "\n");             /* an empty line: nothing goes on */
        else if (!joined)
            was = in + (item ? 2 : 0);
        p += l + (p[l] == '\n');
    }
    return buf_take(&b);
}

/* `s` joined and made words, as a found's text (kept if it has one). */
static void words_into(char **to, const char *s)
{
    if (*to || !s || !*s)
        return;
    char *u = unwrap(s);
    *to = fd_words(u);
    free(u);
    if (!**to) {
        free(*to);
        *to = NULL;
    }
}

static void ref_add(FdFound *f, const char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    if (!*s || f->refs.len >= 30)
        return;
    char *w = strstr(s, "://") && !strpbrk(s, " <>\n") ? xstrdup(s) : fd_words_line(s, 400);
    for (char *p = w; *p; p++)
        if ((unsigned char)*p < 0x20)
            *p = ' ';
    if (sv_has_i(&f->refs, w))
        free(w);
    else
        sv_push(&f->refs, w);
}

/* Each line of `s` a reference. */
static void refs_add(FdFound *f, const char *s)
{
    for (const char *p = s ? s : ""; *p;) {
        size_t l = strcspn(p, "\n");
        char *one = xstrndup(p, l);
        ref_add(f, one);
        free(one);
        p += l + (p[l] == '\n');
    }
}

static void vector_into(FdFound *f, const char *v)
{
    CvssScore sc;
    char err[200];
    if (!f->cvss[0] && v && *v && strlen(v) < sizeof f->cvss && cvss_score(v, &sc, err, sizeof err) == 0)
        snprintf(f->cvss, sizeof f->cvss, "%s", v);
}

static void from_file(FdFound *f, const char *file)
{
    if (file && *file && !sv_has_i(&f->files, file))
        sv_push(&f->files, xstrdup(file));
}

/* "https://user:pass@host/x" without who and what with. Caller frees. */
static char *no_userinfo(const char *url)
{
    const char *s = strstr(url, "://");
    if (!s)
        return xstrdup(url);
    s += 3;
    size_t host = strcspn(s, "/?#");
    const char *at = NULL;
    for (size_t i = 0; i < host; i++)
        if (s[i] == '@')
            at = s + i;
    if (!at)
        return xstrdup(url);
    Buf b = {0};
    buf_add(&b, url, (size_t)(s - url));
    buf_adds(&b, at + 1);
    return buf_take(&b);
}

/* The host in "https://host:443/x", "host:443" or "host". */
static void host_of(const char *s, char *out, size_t n)
{
    char *clean = no_userinfo(s);
    const char *h = strstr(clean, "://"), *e;
    h = h ? h + 3 : clean;
    if (*h == '[' && (e = strchr(h, ']'))) {    /* [2001:db8::1]:443 */
        h++;
        snprintf(out, n, "%.*s", (int)(e - h), h);
    } else {
        size_t l = strcspn(h, "/?#"), colons = 0;
        for (size_t i = 0; i < l; i++)
            colons += h[i] == ':';
        if (colons == 1)
            l = strcspn(h, ":");
        snprintf(out, n, "%.*s", (int)(l > 250 ? 250 : l), h);
    }
    free(clean);
}

/* "2026-12-24T14:05:11.123-05:00" and "Thu Dec 24 14:05:11 2026" (a zone
 * may stand before the year), as "2026-12-24 14:05" here; else `other`. */
static void when_of(const char *s, const char *other, char out[20])
{
    static const char *const MONTHS = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int y, mo, d, h, mi, sec, n = 0;
    snprintf(out, 20, "%.16s", other);
    if (!s)
        return;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &sec, &n) >= 5 && n) {
        const char *z = s + n;
        z += strspn(z, ".0123456789");
        int oh = 0, om = 0, neg = *z == '-';
        if (*z != 'Z' && *z != 'z' && !((*z == '+' || *z == '-') && sscanf(z + 1, "%2d:%2d", &oh, &om) >= 1)) {
            snprintf(out, 20, "%.10s %.5s", s, s + 11);
            return;
        }
        struct tm tmv = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = sec };
        /* days since 1970 by the calendar (no timegm in POSIX) */
        long long yy = y - (mo <= 2), era = (yy >= 0 ? yy : yy - 399) / 400, yoe = yy - era * 400;
        long long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        long long t = (era * 146097 + doe - 719468) * 86400 + tmv.tm_hour * 3600LL + tmv.tm_min * 60 + tmv.tm_sec;
        minute(t - (neg ? -1 : 1) * (oh * 3600LL + om * 60), out);
        return;
    }
    char mon[4] = "";
    if (sscanf(s, "%*3s %3s %2d %2d:%2d:%2d%n", mon, &d, &h, &mi, &sec, &n) >= 4 && n) {
        const char *m = strlen(mon) == 3 ? strstr(MONTHS, mon) : NULL;
        const char *yr = s + strlen(s);
        while (yr > s && !isdigit((unsigned char)yr[-1]))
            yr--;
        while (yr > s && isdigit((unsigned char)yr[-1]))
            yr--;
        y = atoi(yr);
        if (m && y > 1990 && y < 3000)
            snprintf(out, 20, "%04u-%02u-%02u %02u:%02u", (unsigned)y % 10000, (unsigned)(m - MONTHS) / 3 % 12 + 1,
                     (unsigned)d % 100, (unsigned)h % 100, (unsigned)mi % 100);
    }
}

/* --- HTML (Burp's texts) --------------------------------------------------- */

static char *html_text(const char *html)
{
    Buf b = {0};
    const char *end = html + strlen(html);
    buf_add(&b, "", 0);
    for (const char *p = html; p < end;) {
        if (*p != '<') {
            size_t l = strcspn(p, "<");
            char *t = xml_text(p, p + l);
            for (char *q = t; *q; q++) {
                if (*q == '\n' || *q == '\t')
                    *q = ' ';
                if (*q == ' ' && (!b.len || b.s[b.len - 1] == ' ' || b.s[b.len - 1] == '\n'))
                    continue;
                buf_add(&b, q, 1);
            }
            free(t);
            p += l;
            continue;
        }
        const char *n = p + 1 + (p[1] == '/'), *gt = memchr(p, '>', (size_t)(end - p));
        size_t nl = strcspn(n, " \t\r\n/>");
        if (str_ieq_n(n, nl, "li") && p[1] != '/')
            buf_adds(&b, "\n- ");
        else if (str_ieq_n(n, nl, "br"))
            buf_adds(&b, "\n");
        else if (str_ieq_n(n, nl, "p") || str_ieq_n(n, nl, "ul") || str_ieq_n(n, nl, "ol") || str_ieq_n(n, nl, "div") ||
                 str_ieq_n(n, nl, "pre") || (nl == 2 && (*n == 'h' || *n == 'H') && isdigit((unsigned char)n[1])))
            buf_adds(&b, "\n\n");
        p = gt ? gt + 1 : end;
    }
    return buf_take(&b);
}

char *fd_html_words(const char *html)
{
    char *raw = html_text(html), *out = fd_words(raw);
    free(raw);
    return out;
}

/* The links of a page: "words: address", one a line. */
static char *html_links(const char *html)
{
    Buf b = {0};
    const char *end = html + strlen(html);
    XmlTag t;
    buf_add(&b, "", 0);
    for (const char *p = html; xml_next(p, end, &t); p = t.after) {
        if (t.close || !xml_is(&t, "a"))
            continue;
        char *href = xml_attr(&t, "href"), *words = xml_body(t.after, end, "a", NULL);
        if (href && strstr(href, "://")) {
            if (*words && strcmp(words, href)) {
                buf_adds(&b, words);
                buf_adds(&b, ": ");
            }
            buf_adds(&b, href);
            buf_adds(&b, "\n");
        }
        free(href);
        free(words);
    }
    return buf_take(&b);
}

/* --- nuclei ---------------------------------------------------------------- */

static const char *ostr(const JsonValue *o, const char *key)
{
    const JsonValue *v = o && o->type == JSON_OBJECT ? json_object_get(o, key) : NULL;
    return v && (v->type == JSON_STRING || v->type == JSON_NUMBER) ? v->str : NULL;
}

/* A string, or a list of them, each a reference. */
static void json_refs(FdFound *f, const JsonValue *o, const char *key)
{
    const JsonValue *v = o && o->type == JSON_OBJECT ? json_object_get(o, key) : NULL;
    if (v && v->type == JSON_STRING)
        refs_add(f, v->str);
    for (size_t i = 0; v && v->type == JSON_ARRAY && i < v->len; i++)
        if (v->items[i].type == JSON_STRING)
            ref_add(f, v->items[i].str);
}

static int nuclei_one(const JsonValue *o, const char *when, const char *file, FdFounds *out)
{
    const char *id = ostr(o, "template-id"), *at = ostr(o, "matched-at"), *host = ostr(o, "ip");
    const JsonValue *info = json_object_get(o, "info");
    if (!id || !info || info->type != JSON_OBJECT)
        return 0;
    const char *sev = ostr(info, "severity"), *name = ostr(info, "name"), *m = ostr(o, "matcher-name");
    int level = sev ? fd_level_parse(sev) : -1;
    level = level < 0 ? FD_UNRATED : level;
    host = host ? host : ostr(o, "host");
    host = host ? host : at;
    if (!host)
        return 0;
    if (level == FD_INFO)
        return 1;
    char h[256], seen[20], *key = fd_key("nuclei", id);
    host_of(host, h, sizeof h);
    when_of(ostr(o, "timestamp"), when, seen);
    FdFound *f = fd_found(out, key, name && *name ? name : id, level, "nuclei");
    free(key);
    words_into(&f->about, ostr(info, "description"));
    words_into(&f->about, ostr(info, "impact"));
    words_into(&f->fix, ostr(info, "remediation"));
    const JsonValue *cl = json_object_get(info, "classification");
    vector_into(f, ostr(cl, "cvss-metrics"));
    json_refs(f, cl, "cve-id");
    json_refs(f, cl, "cwe-id");
    json_refs(f, info, "reference");
    from_file(f, file);
    char *url = no_userinfo(at ? at : "");
    const char *where = url;
    if (!strstr(url, "://")) {              /* host:port: the port alone */
        const char *colon = strrchr(url, ':');
        where = colon && colon[1] && strspn(colon + 1, "0123456789") == strlen(colon + 1) ? colon + 1
              : !strcmp(url, h) ? "" : url;
    }
    char *w = said(m ? m : "");
    fd_place(&f->places, h, where, FD_OPEN, seen, w);
    free(w);
    free(url);
    return 1;
}

static int from_nuclei(const char *text, const char *when, const char *file, FdFounds *out)
{
    int n = 0, any = 0;
    JsonValue v;
    const char *first = text + strspn(text, " \t\r\n");
    if (*first == '[' && json_parse(text, &v) == 0) {       /* -json-export: one list */
        for (size_t i = 0; i < v.len; i++)
            if (v.items[i].type == JSON_OBJECT)
                n += nuclei_one(&v.items[i], when, file, out);
        json_value_free(&v);
        return n || !first[1 + strspn(first + 1, " \t\r\n")] || first[1] == ']' ? n : -1;
    }
    for (const char *p = text; *p;) {
        size_t l = strcspn(p, "\n");
        if (l > 1) {
            char *line = xstrndup(p, l);
            any = 1;
            if (json_parse(line, &v) == 0) {
                if (v.type == JSON_OBJECT)
                    n += nuclei_one(&v, when, file, out);
                json_value_free(&v);
            }
            free(line);
        }
        p += l + (p[l] == '\n');
    }
    return n || !any ? n : -1;
}

/* --- Nessus ---------------------------------------------------------------- */

static int from_nessus(const char *text, size_t n, const char *when, const char *file, FdFounds *out)
{
    const char *end = text + n;
    int count = 0, report = 0;
    char name[256] = "", ip[128] = "", seen[20];
    snprintf(seen, sizeof seen, "%.16s", when);
    XmlTag t;
    for (const char *p = text; xml_next(p, end, &t); p = t.after) {
        if (xml_is(&t, "NessusClientData_v2") || xml_is(&t, "Report"))
            report = 1;
        if (xml_is(&t, "ReportHost")) {
            name[0] = ip[0] = '\0';
            snprintf(seen, sizeof seen, "%.16s", when);
            if (!t.close)
                xml_attr_into(&t, "name", name, sizeof name);
            continue;
        }
        if (t.close)
            continue;
        if (xml_is(&t, "tag")) {
            char what[60];
            xml_attr_into(&t, "name", what, sizeof what);
            if (!strcmp(what, "host-ip") || !strcmp(what, "HOST_END")) {
                char *x = xml_body(t.after, end, "tag", NULL);
                if (what[0] == 'h')
                    snprintf(ip, sizeof ip, "%s", x);
                else
                    when_of(x, when, seen);
                free(x);
            }
            continue;
        }
        if (!xml_is(&t, "ReportItem") || (!ip[0] && !name[0]))
            continue;
        long sev = xml_attr_long(&t, "severity", 0);
        count++;
        if (sev < 1)
            continue;                       /* (what is only told, not found) */
        char id[40], port[16], proto[12], svc[60];
        xml_attr_into(&t, "pluginID", id, sizeof id);
        xml_attr_into(&t, "port", port, sizeof port);
        xml_attr_into(&t, "protocol", proto, sizeof proto);
        xml_attr_into(&t, "svc_name", svc, sizeof svc);
        char *plugin = xml_attr(&t, "pluginName");
        const char *pn = plugin ? plugin : "";
        char *key = fd_key("nessus", id[0] ? id : pn);
        FdFound *f = fd_found(out, key, *pn ? pn : key, sev > 3 ? FD_CRITICAL : sev == 3 ? FD_HIGH : sev == 2 ? FD_MEDIUM
                                                                                              : FD_LOW, "Nessus");
        free(key);
        free(plugin);
        from_file(f, file);
        Buf about = {0};
        char *output = NULL;
        int fresh = !f->about;
        for (const char *q = t.after; !t.self && xml_next(q, end, &t) && !(t.close && xml_is(&t, "ReportItem"));) {
            static const char *const W[] = { "synopsis", "description", "solution", "see_also", "cve", "cwe",
                                             "cvss3_vector", "cvss4_vector", "plugin_output" };
            size_t k = 0;
            while (k < sizeof W / sizeof W[0] && (t.close || t.self || !xml_is(&t, W[k])))
                k++;
            if (xml_is(&t, "ReportHost") || xml_is(&t, "ReportItem")) {
                t.after = t.name - 1 - t.close;     /* (cut short: it is read next) */
                break;
            }
            if (k == sizeof W / sizeof W[0] || (!fresh && k < 8)) {
                q = t.after;
                continue;
            }
            char *x = xml_body(t.after, end, W[k], &q);
            switch (k) {
            case 0: case 1:
                buf_adds(&about, about.len ? "\n\n" : "");
                buf_adds(&about, x);
                break;
            case 2: words_into(&f->fix, strcmp(x, "n/a") ? x : ""); break;
            case 3: refs_add(f, x); break;
            case 4: ref_add(f, x); break;
            case 5: {
                char cwe[40];
                snprintf(cwe, sizeof cwe, "CWE-%.20s", x + strspn(x, " \n"));
                ref_add(f, cwe);
                break;
            }
            case 6: case 7: vector_into(f, x); break;
            default:
                free(output);
                output = x;
                x = NULL;
            }
            free(x);
        }
        words_into(&f->about, about.s ? about.s : "");
        buf_free(&about);
        char where[60] = "";
        if (port[0] && strcmp(port, "0"))
            snprintf(where, sizeof where, "%s/%s", port, proto[0] ? proto : "tcp");
        char *w = said(output ? output : "");
        fd_place(&f->places, ip[0] ? ip : name, where, FD_OPEN, seen, w);
        free(w);
        free(output);
    }
    return count || report ? count : -1;
}

/* --- Burp ------------------------------------------------------------------ */

static int from_burp(const char *text, size_t n, const char *when, const char *file, FdFounds *out)
{
    enum { TYPE, NAME, HOST, PATH, SEVERITY, BACKGROUND, REMEDY, REFERENCES, CLASSES, DETAIL, PARTS };
    static const char *const W[PARTS] = { "type", "name", "host", "path", "severity", "issueBackground",
        "remediationBackground", "references", "vulnerabilityClassifications", "issueDetail" };
    const char *end = text + n;
    int count = 0, issues = 0;
    char seen[20], ip[128] = "";
    char *x[PARTS] = { NULL };
    snprintf(seen, sizeof seen, "%.16s", when);
    XmlTag t;
    for (const char *p = text; xml_next(p, end, &t);) {
        p = t.after;
        if (xml_is(&t, "issues") && !t.close) {
            issues = 1;
            char *at = xml_attr(&t, "exportTime");
            when_of(at, when, seen);
            free(at);
            continue;
        }
        if (xml_is(&t, "issue")) {
            if (t.close && x[NAME] && x[HOST]) {
                count++;
                int level = x[SEVERITY] ? fd_level_parse(x[SEVERITY]) : FD_UNRATED;
                if (level >= 0 && level != FD_INFO && *x[NAME]) {     /* (-1: "False positive") */
                    char h[256], *key = fd_key("burp", x[TYPE] && *x[TYPE] ? x[TYPE] : x[NAME]);
                    host_of(ip[0] ? ip : x[HOST], h, sizeof h);
                    FdFound *f = fd_found(out, key, x[NAME], level, "Burp");
                    free(key);
                    from_file(f, file);
                    if (!f->about && x[BACKGROUND])
                        f->about = fd_html_words(x[BACKGROUND]);
                    if (!f->fix && x[REMEDY])
                        f->fix = fd_html_words(x[REMEDY]);
                    for (int k = REFERENCES; k <= CLASSES && !f->places.len; k++) {
                        char *l = html_links(x[k] ? x[k] : "");
                        refs_add(f, l);
                        free(l);
                    }
                    Buf url = {0};
                    buf_adds(&url, x[HOST]);
                    buf_adds(&url, x[PATH] ? x[PATH] : "");
                    char *clean = no_userinfo(url.s), *d = html_text(x[DETAIL] ? x[DETAIL] : ""), *one = said(d);
                    fd_place(&f->places, h, clean, FD_OPEN, seen, one);
                    free(one);
                    free(d);
                    free(clean);
                    buf_free(&url);
                }
            }
            ip[0] = '\0';
            for (int k = 0; k < PARTS; k++) {
                free(x[k]);
                x[k] = NULL;
            }
            continue;
        }
        if (t.close)
            continue;
        for (int k = 0; k < PARTS; k++)
            if (xml_is(&t, W[k])) {
                if (k == HOST)
                    xml_attr_into(&t, "ip", ip, sizeof ip);
                free(x[k]);
                x[k] = xml_body(t.after, end, W[k], &p);
                break;
            }
    }
    for (int k = 0; k < PARTS; k++)
        free(x[k]);
    return count || issues ? count : -1;
}

/* --- nikto ----------------------------------------------------------------- */

static int from_nikto(const char *text, const char *when, const char *file, FdFounds *out)
{
    JsonValue root;
    if (json_parse(text, &root) != 0)
        return -1;
    int n = 0, any = 0;
    size_t hosts = root.type == JSON_ARRAY ? root.len : 1;
    for (size_t i = 0; i < hosts; i++) {
        const JsonValue *h = root.type == JSON_ARRAY ? &root.items[i] : &root;
        const JsonValue *v = h->type == JSON_OBJECT ? json_object_get(h, "vulnerabilities") : NULL;
        const char *ip = ostr(h, "ip"), *port = ostr(h, "port");
        ip = ip ? ip : ostr(h, "host");
        any |= v != NULL;
        for (size_t k = 0; ip && v && v->type == JSON_ARRAY && k < v->len; k++) {
            const JsonValue *o = &v->items[k];
            const char *id = ostr(o, "id"), *msg = ostr(o, "msg"), *url = ostr(o, "url");
            if (!msg || !*msg)
                continue;
            size_t ul = url ? strlen(url) : 0;      /* "/admin/: This might be ..." */
            if (ul && !strncmp(msg, url, ul) && !strncmp(msg + ul, ": ", 2) && msg[ul + 2])
                msg += ul + 2;
            n++;
            char *key = fd_key("nikto", id && *id ? id : msg), title[160];
            /* its first sentence; it has no other name */
            size_t l = 0;
            while (msg[l] && l < 110 && !(msg[l] == '.' && (msg[l + 1] == ' ' || !msg[l + 1])) && msg[l] != '\n')
                l++;
            while (l && ((unsigned char)msg[l] & 0xC0) == 0x80)
                l--;
            if (secretish(msg))
                snprintf(title, sizeof title, "nikto's test %s: an account or a secret", id ? id : "");
            else
                snprintf(title, sizeof title, "%.*s", (int)l, msg);
            FdFound *f = fd_found(out, key, title, FD_UNRATED, "nikto");
            free(key);
            from_file(f, file);
            if (!secretish(msg))
                words_into(&f->about, msg);
            refs_add(f, ostr(o, "references"));
            Buf w = {0};
            if (port) {
                buf_adds(&w, port);
                buf_adds(&w, url ? " " : "");
            }
            buf_adds(&w, url ? url : "");
            char *s = said(msg);
            fd_place(&f->places, ip, w.s, FD_OPEN, when, s);
            free(s);
            buf_free(&w);
        }
    }
    json_value_free(&root);
    return any ? n : -1;
}

/* --- testssl --------------------------------------------------------------- */

static const struct {
    const char *id;                         /* or the start of it, with a "*" */
    const char *title, *about, *fix;
} TLS[] = {
#define OLD_TLS "Turn it off in the server's TLS settings, and offer TLS 1.2 and 1.3 only."
#define PATCHED "Update the TLS library, restart what uses it, and test again."
#define CIPHERS "Take these ciphers out of the server's list: the \"intermediate\" set of Mozilla's TLS guidelines is a good one."
    { "SSLv2", "The server offers SSL 2", "SSL 2 can be read and altered by whoever is on the path; it has been "
      "forbidden since 2011 (RFC 6176).", OLD_TLS },
    { "SSLv3", "The server offers SSL 3", "Part of an SSL 3 connection can be read by whoever is on the path "
      "(POODLE); it has been forbidden since 2015 (RFC 7568).", OLD_TLS },
    { "TLS1", "The server offers TLS 1.0", "TLS 1.0 rests on hashes and ciphers that are weak today. It was retired in "
      "2021 (RFC 8996), and present browsers no longer speak it.", OLD_TLS },
    { "TLS1_1", "The server offers TLS 1.1", "TLS 1.1 rests on hashes and ciphers that are weak today. It was retired "
      "in 2021 (RFC 8996), and present browsers no longer speak it.", OLD_TLS },
    { "heartbleed", "Heartbleed: the server's memory can be read", "By asking for more than was sent, anybody can read "
      "the server's memory a piece at a time: private keys, passwords and what others are sending.",
      PATCHED " Then get a new key and certificate, revoke the old one, and have the passwords changed: they may have "
      "been read." },
    { "CCS", "CCS injection: whoever is on the path can read the connection", "The TLS library accepts a message too "
      "early, and so a key that an attacker knows.", PATCHED },
    { "ticketbleed", "Ticketbleed: the server's memory can be read", "A short session ticket is answered with bytes of "
      "the device's memory.", PATCHED },
    { "ROBOT", "ROBOT: the server's private key can be used by others", "The server's answers tell whether a guess at "
      "an RSA-encrypted message was right, which is enough to read recorded connections.", CIPHERS },
    { "DROWN", "DROWN: SSL 2 breaks the newer versions too", "A server that offers SSL 2 with the same key, this one "
      "or another, lets connections made with TLS be read.", OLD_TLS },
    { "POODLE_SSL", "POODLE: part of a connection can be read", "Whoever is on the path can force SSL 3 and then read "
      "a cookie from it a byte at a time.", OLD_TLS },
    { "SWEET32", "SWEET32: ciphers with short blocks", "In a long connection, blocks of 64 bits (3DES) begin to repeat, "
      "and what repeats gives away what was sent.", CIPHERS },
    { "FREAK", "FREAK: the server accepts export keys", "Whoever is on the path can force a 512-bit key, which is "
      "broken in hours.", CIPHERS },
    { "LOGJAM*", "Logjam: weak Diffie-Hellman groups", "Keys agreed on in small or widely shared groups can be worked "
      "out by an attacker with the means for it.", "Turn off export ciphers, and use ECDHE or a group of 2048 bits or "
      "more." },
    { "BEAST*", "BEAST: TLS 1.0 with CBC ciphers", "In TLS 1.0 part of a connection can be read by whoever is on the "
      "path and can have the browser send chosen text.", OLD_TLS },
    { "LUCKY13", "Lucky 13: CBC ciphers", "The time the server takes to refuse a changed message says something about "
      "what is in it.", CIPHERS },
    { "RC4", "The server offers RC4", "RC4's output is not random enough: what is sent many times, a cookie, can be "
      "worked out. It has been forbidden in TLS since 2015 (RFC 7465).", CIPHERS },
    { "CRIME_TLS", "CRIME: TLS compression is on", "The size of a compressed message gives away what is in it.",
      "Turn TLS compression off." },
    { "BREACH", "BREACH: compressed pages can give away a secret", "Where a page repeats what the visitor sent and also "
      "holds a secret, the size of the compressed page gives the secret away. It is up to the application whether it "
      "has such a page.", "Leave compression off for pages that hold a secret and repeat input, or change the secret "
      "with every answer." },
    { "secure_renego", "Renegotiation is not secured", "Whoever is on the path can put a request of their own before a "
      "visitor's.", PATCHED },
    { "secure_client_renego", "Clients can ask for renegotiation", "Each one costs the server far more than the client, "
      "so one computer can keep it busy.", "Turn off renegotiation that a client asks for." },
    { "fallback_SCSV", "No protection against being forced down", "Without the fallback signal, whoever is on the path "
      "can have both ends settle for an older version than they share.", PATCHED },
    { "cipherlist_*", "The server offers weak ciphers", "These ciphers are weak or do nothing for secrecy; whoever is on "
      "the path may be able to have one chosen.", CIPHERS },
    { "FS*", "No forward secrecy", "If the server's key is ever stolen, all connections recorded until then can be "
      "read.", CIPHERS },
    { "HSTS*", "The site does not insist on https (HSTS)", "A visitor who types the name without https is first sent "
      "over plain http, where whoever is on the path can answer in the site's place.",
      "Send `Strict-Transport-Security: max-age=31536000`, once every page works over https." },
    { "cert_expirationStatus", "The certificate has expired or soon will", "Programs refuse an expired certificate, "
      "and people learn to click a warning away.", "Renew it, and have it renewed by itself from then on." },
    { "cert_notAfter", "The certificate has expired or soon will", "Programs refuse an expired certificate, and people "
      "learn to click a warning away.", "Renew it, and have it renewed by itself from then on." },
    { "cert_trust", "The certificate is not for this name", "Nobody can tell this server from an impostor, and people "
      "learn to click a warning away.", "Get a certificate with the names the server is reached by." },
    { "cert_chain_of_trust", "The certificate is not trusted", "It is signed by nobody a browser knows, or a "
      "certificate in between is missing, so nobody can tell this server from an impostor.",
      "Send the whole chain, from a certificate authority your clients know." },
    { "cert_keySize", "The certificate's key is short", "A key this short is no longer thought safe against a "
      "well-equipped attacker.", "Get a new certificate: RSA with 2048 bits or more, or ECDSA P-256." },
    { "cert_signatureAlgorithm", "The certificate is signed with a weak hash", "Another certificate with the same "
      "signature can be made, one that says something else.", "Get a new certificate, signed with SHA-256 or better." },
#undef OLD_TLS
#undef PATCHED
#undef CIPHERS
};

static int from_testssl(const char *text, const char *when, const char *file, FdFounds *out)
{
    JsonValue root;
    if (json_parse(text, &root) != 0)
        return -1;
    int n = 0;
    char seen[20];
    snprintf(seen, sizeof seen, "%.16s", when);
    const JsonValue *flat = root.type == JSON_ARRAY ? &root : NULL,
                    *scan = root.type == JSON_OBJECT ? json_object_get(&root, "scanResult") : NULL;
    int good = flat || (scan && scan->type == JSON_ARRAY);
    /* --jsonfile: one list. --jsonfile-pretty: scanResult[], each with lists by subject. */
    for (size_t a = 0; good && a < (flat ? 1 : scan->len); a++) {
        const JsonValue *host = flat ? NULL : &scan->items[a];
        size_t groups = flat ? 1 : host->type == JSON_OBJECT ? host->len + 1 : 0;
        for (size_t g = 0; g < groups; g++) {
            /* (a scanResult that is itself the list of findings, as older ones have it) */
            const JsonValue *list = flat ? flat : g < host->len ? &host->items[g] : scan;
            if (list->type != JSON_ARRAY || (list == scan && a))
                continue;
            for (size_t i = 0; i < list->len; i++) {
                const JsonValue *r = &list->items[i];
                const char *id = ostr(r, "id"), *sev = ostr(r, "severity"), *what = ostr(r, "finding"),
                           *ip = ostr(r, "ip"), *port = ostr(r, "port");
                if (!flat && list != scan) {
                    ip = ostr(host, "ip");
                    port = ostr(host, "port");
                }
                if (!id || !sev || !ip)
                    continue;
                n++;
                int level = fd_level_parse(sev);
                if (level < 0 || level >= FD_INFO || str_ieq(sev, "WARN") || str_ieq(sev, "WARNING"))
                    continue;               /* OK, INFO, and what it could not test */
                const char *slash = strrchr(ip, '/');       /* "name/1.2.3.4" */
                const char *title = NULL, *about = NULL, *fix = NULL;
                char tid[80], t2[140];
                snprintf(tid, sizeof tid, "%.*s", (int)(strcspn(id, " ") > 70 ? 70 : strcspn(id, " ")), id);
                for (size_t k = 0; k < sizeof TLS / sizeof TLS[0] && !title; k++) {
                    size_t l = strcspn(TLS[k].id, "*");
                    if (TLS[k].id[l] ? !strncmp(tid, TLS[k].id, l) : !strcmp(tid, TLS[k].id)) {
                        title = TLS[k].title;
                        about = TLS[k].about;
                        fix = TLS[k].fix;
                        if (TLS[k].id[l])   /* (all of its kind are one) */
                            snprintf(tid, sizeof tid, "%.*s", (int)l, TLS[k].id);
                    }
                }
                snprintf(t2, sizeof t2, "TLS: %s", tid);
                char *key = fd_key("testssl", tid);
                FdFound *f = fd_found(out, key, title ? title : t2, level, "testssl");
                free(key);
                if (level < f->level)
                    f->level = level;
                if (!f->about && about) {
                    f->about = xstrdup(about);
                    f->fix = xstrdup(fix);
                }
                from_file(f, file);
                json_refs(f, r, "cve");
                json_refs(f, r, "cwe");
                Buf w = {0};
                char *s = said(what ? what : "");
                if (strcmp(tid, id) && title) {     /* (which of them) */
                    char *c = fd_code(id, 80);
                    buf_adds(&w, c);
                    buf_adds(&w, ": ");
                    free(c);
                }
                buf_adds(&w, s);
                free(s);
                FdPlace *had = NULL;                /* several of a kind on a port: one row */
                const char *h = slash ? slash + 1 : ip;
                for (size_t k = 0; k < f->places.len && !had; k++)
                    if (!strcmp(f->places.items[k].host, h) && !strcmp(f->places.items[k].where, port ? port : "") &&
                        !strcmp(f->places.items[k].seen, seen))
                        had = &f->places.items[k];
                if (!had) {
                    fd_place(&f->places, h, port ? port : "", FD_OPEN, seen, w.s);
                } else if (!strstr(had->what, w.s) && strlen(had->what) < 400) {
                    Buf both = {0};
                    buf_adds(&both, had->what);
                    buf_adds(&both, "; ");
                    buf_adds(&both, w.s);
                    free(had->what);
                    had->what = buf_take(&both);
                }
                buf_free(&w);
            }
        }
    }
    json_value_free(&root);
    return good ? n : -1;
}

/* --- nmap's scripts --------------------------------------------------------- */

/* The words of nmap's vulns library: "VULNERABLE:", a title, "State:
 * VULNERABLE", IDs, a risk factor, what it is, references. */
static int nmap_script(const NmScript *s, const char *host, const char *port, const char *when, const char *file,
                       FdFounds *out)
{
    int n = 0;
    const char *line[400];
    size_t len[400], lines = 0;
    for (const char *p = s->output; *p && lines < 400;) {
        size_t l = strcspn(p, "\n"), in = strspn(p, " \t\r");
        in = in > l ? l : in;
        line[lines] = p + in;
        len[lines++] = l - in;
        p += l + (p[l] == '\n');
    }
    for (size_t i = 1; i < lines; i++) {
        if (!starts(line[i], len[i], "State: "))
            continue;
        const char *st = line[i] + 7;
        size_t sl = len[i] - 7;
        if (!starts(st, sl, "VULNERABLE") && !starts(st, sl, "LIKELY VULNERABLE"))
            continue;
        size_t t = i;
        while (t && !len[--t])
            ;
        int level = FD_UNRATED, refs = 0;
        char cve[24] = "";
        Buf about = {0}, more = {0};
        for (size_t k = i + 1; k < lines; k++) {
            const char *x = line[k];
            size_t l = len[k];
            if (starts(x, l, "State: "))
                break;
            if (starts(x, l, "IDs:")) {
                for (const char *c = x; (c = strstr(c, "CVE-")) && c < x + l; c += 4) {
                    char one[24];
                    snprintf(one, sizeof one, "%.*s", 4 + (int)strspn(c + 4, "0123456789-") > 20 ? 20
                             : 4 + (int)strspn(c + 4, "0123456789-"), c);
                    if (!cve[0])
                        snprintf(cve, sizeof cve, "%s", one);
                    buf_adds(&more, one);
                    buf_adds(&more, "\n");
                }
            } else if (starts(x, l, "Risk factor: ")) {
                char w[20];
                snprintf(w, sizeof w, "%.*s", (int)(strcspn(x + 13, " \n") > 19 ? 19 : strcspn(x + 13, " \n")), x + 13);
                int r = fd_level_parse(w);
                level = r >= 0 ? r : level;
            } else if (starts(x, l, "References:")) {
                refs = 1;
            } else if (refs && l > 8 && (starts(x, l, "http://") || starts(x, l, "https://"))) {
                buf_add(&more, x, l);
                buf_adds(&more, "\n");
            } else if (starts(x, l, "Disclosure date:") || starts(x, l, "Check results:") ||
                       starts(x, l, "Extra information:") || starts(x, l, "Exploit results:")) {
                refs = 2;                   /* (its description is over) */
            } else if (!refs) {
                buf_add(&about, x, l);
                buf_adds(&about, "\n");
            } else if (refs == 1 && l) {
                break;                      /* the next one's title */
            }
        }
        char *title = xstrndup(line[t], len[t]), *key = fd_key("nmap", cve[0] ? cve : s->id);
        FdFound *f = fd_found(out, key, title[0] && t != i ? title : s->id, level, "nmap");
        free(title);
        free(key);
        from_file(f, file);
        words_into(&f->about, about.s ? about.s : "");
        refs_add(f, more.s ? more.s : "");
        buf_free(&about);
        buf_free(&more);
        char what[200];
        snprintf(what, sizeof what, "`%.60s` says %.*s", s->id, (int)(sl > 60 ? 60 : sl), st);
        for (char *p = what; *p; p++)
            *p = *p == '\r' ? '\0' : *p;
        fd_place(&f->places, host, port, FD_OPEN, when, what);
        n++;
    }
    return n;
}

static int from_nmap(const char *text, size_t len, const char *when, const char *file, FdFounds *out)
{
    NmRun run;
    char err[200];
    if (nm_parse(text, len, &run, err, sizeof err) != 0)
        return -1;
    int n = 0;
    for (size_t i = 0; i < run.nhosts; i++) {
        const NmHost *h = &run.hosts[i];
        const char *addr = nm_addr(h);
        char seen[40];
        nm_when(h->start ? h->start : run.start, seen, sizeof seen);
        if (!addr[0])
            continue;
        for (size_t k = 0; k < h->scripts.len; k++)
            n += nmap_script(&h->scripts.items[k], addr, "", seen[0] ? seen : when, file, out);
        for (size_t p = 0; p < h->nports; p++) {
            char port[32];
            snprintf(port, sizeof port, "%d/%s", h->ports[p].portid, h->ports[p].proto);
            for (size_t k = 0; k < h->ports[p].scripts.len; k++)
                n += nmap_script(&h->ports[p].scripts.items[k], addr, port, seen[0] ? seen : when, file, out);
        }
    }
    nm_free(&run);
    return n;
}

/* --- all of them ----------------------------------------------------------- */

int fd_scan_known(const char *tool)
{
    static const char *const T[] = { "nuclei", "nessus", "burp", "nikto", "testssl", "nmap", NULL };
    for (int k = 0; T[k]; k++)
        if (!strcmp(tool, T[k]))
            return 1;
    return 0;
}

int fd_from_scan(const char *tool, const char *text, size_t n, const char *when, const char *file, FdFounds *out)
{
    return !strcmp(tool, "nuclei")  ? from_nuclei(text, when, file, out)
         : !strcmp(tool, "nessus")  ? from_nessus(text, n, when, file, out)
         : !strcmp(tool, "burp")    ? from_burp(text, n, when, file, out)
         : !strcmp(tool, "nikto")   ? from_nikto(text, when, file, out)
         : !strcmp(tool, "testssl") ? from_testssl(text, when, file, out)
         : !strcmp(tool, "nmap")    ? from_nmap(text, n, when, file, out)
                                    : -1;
}
