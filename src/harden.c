/*
 * The hardening checks (harden.h says how). Each is something an attacker
 * uses or an investigation misses, not every line of a benchmark: what a
 * distribution ships as its safe default does not fail here.
 */
#define _XOPEN_SOURCE 700
#include "harden.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { C_ROOT_LOGIN, C_EMPTY_LOGIN, C_NO_PASSWORD, C_ROOT_TWINS, C_FIREWALL, C_MODES, C_ADMIN_PORTS,
       C_PASSWORDS, C_SSH_CRYPTO, C_WEAK_KEYS, C_MAC, C_CRYPTO_POLICY, C_OLD_HASHES, C_WRITABLE,
       C_STICKY, C_KERNEL, C_CLEAR_TEXT, C_LOGS, C_TIME, C_WIDE, C_X11, C_REDIRECTS, C_AGING, C_SUDO, C_AUDIT,
       C_NO_OWNER, C_COUNT };

const HdCheck HD_CHECKS[] = {
    [C_ROOT_LOGIN] = { "ssh-root-login", HD_HIGH, 1, "Stop root logging in over ssh with a password" },
    [C_EMPTY_LOGIN] = { "ssh-empty-password", HD_HIGH, 1,
                        "Stop ssh letting in accounts that have no password" },
    [C_NO_PASSWORD] = { "no-password", HD_HIGH, 1, "Give every account a password, or lock it" },
    [C_ROOT_TWINS] = { "root-twins", HD_HIGH, 0, "Remove the extra accounts with user ID 0" },
    [C_FIREWALL] = { "firewall", HD_HIGH, 1, "Turn on a firewall" },
    [C_MODES] = { "key-files", HD_HIGH, 1, "Put the permissions of key system files right" },
    [C_ADMIN_PORTS] = { "open-databases", HD_HIGH, 0,
                        "Keep databases and admin ports off the network" },
    [C_PASSWORDS] = { "ssh-passwords", HD_MEDIUM, 1, "Let people in over ssh by key only" },
    [C_SSH_CRYPTO] = { "ssh-weak-crypto", HD_MEDIUM, 1, "Turn off weak algorithms in the ssh server" },
    [C_WEAK_KEYS] = { "ssh-weak-keys", HD_MEDIUM, 1, "Replace the weak keys that may log in" },
    [C_MAC] = { "mandatory-access", HD_MEDIUM, 0, "Turn SELinux or AppArmor on, and keep it on" },
    [C_CRYPTO_POLICY] = { "crypto-policy", HD_MEDIUM, 0,
                          "Take the system's crypto policy back to its default" },
    [C_OLD_HASHES] = { "old-hashes", HD_MEDIUM, 1, "Renew the passwords kept in an old, weak form" },
    [C_WRITABLE] = { "world-writable", HD_MEDIUM, 1, "Stop everyone being able to change these files" },
    [C_STICKY] = { "shared-folders", HD_MEDIUM, 1,
                   "Stop people deleting each other's files in shared folders" },
    [C_KERNEL] = { "kernel", HD_MEDIUM, 0, "Turn the kernel's own protections back on" },
    [C_CLEAR_TEXT] = { "clear-text", HD_MEDIUM, 0,
                       "Turn off services that send passwords in the clear" },
    [C_LOGS] = { "logs-kept", HD_MEDIUM, 0, "Keep the logs across a reboot" },
    [C_TIME] = { "clock", HD_MEDIUM, 0, "Keep the clock in step" },
    [C_WIDE] = { "firewall-range", HD_LOW, 1, "Close the wide range of ports the firewall lets in" },
    [C_X11] = { "ssh-x11", HD_LOW, 1, "Turn off X11 forwarding, if nobody uses it" },
    [C_REDIRECTS] = { "redirects", HD_LOW, 0, "Ignore network redirects and source routes" },
    [C_AGING] = { "password-age", HD_LOW, 1, "Give passwords an end date, if your policy asks for one" },
    [C_SUDO] = { "sudo-no-password", HD_LOW, 1, "Look over the sudo rules that ask for no password" },
    [C_AUDIT] = { "audit", HD_LOW, 0, "Turn on auditing" },
    [C_NO_OWNER] = { "no-owner", HD_LOW, 1, "Give the files whose owner is gone a new one" },
    [C_COUNT] = { NULL, 0, 0, NULL },
};

const char *hd_level(int level)
{
    return level == HD_HIGH ? "high" : level == HD_MEDIUM ? "medium" : "low";
}

int hd_check(const char *id, size_t n)
{
    for (int k = 0; k < C_COUNT; k++)
        if (strlen(HD_CHECKS[k].id) == n && !memcmp(HD_CHECKS[k].id, id, n))
            return k;
    return -1;
}

/* KEY<tab>VALUE lines, then $OK if it could read what it reads. */
#define P "exec 2>/dev/null; p() { printf '%s\\t%s\\n' \"$1\" \"$2\"; }; "
const IrPiece HD_PIECES[] = {
    { "system", "which system it is", 0,
      P "( . /etc/os-release; p id \"$ID\"; p like \"$ID_LIKE\" ); "
      "grep -qi microsoft /proc/version && p guest wsl; "
      "g=$(systemd-detect-virt -c) && [ \"$g\" != none ] && p guest \"$g\"; "
      "[ -d /run/systemd/system ] && p systemd yes; echo \"$OK\"" },
    { "sshd", "the ssh server's settings", 1,
      P "s=$(command -v sshd) || { p there no; echo \"$OK\"; exit 0; }; p there yes; "
      "for u in sshd ssh sshd.socket ssh.socket; do "
      "[ \"$(systemctl is-active $u)\" = active ] && p running yes; done; "
      "ps -e -o comm= | grep -qx sshd && p running yes; "
      "grep -qiE '^[[:space:]]*Include[[:space:]].*/sshd_config\\.d/' /etc/ssh/sshd_config && p dropin yes; "
      "o=$($s -T) && { printf '%s\\n' \"$o\" | awk 'NF {k = $1; sub(/^[^ ]+ ?/, \"\"); print k \"\\t\" $0}'; "
      "p settings read; }; echo \"$OK\"" },
    { "firewall", "what filters what comes in", 1,
      P "if firewall-cmd --state >/dev/null; then p firewalld running; "
      "for z in $(firewall-cmd --get-default-zone) $(firewall-cmd --get-active-zones | "
      "awk '/^[^ \\t]/ {print $1}'); do "
      "t=$(firewall-cmd --zone=$z --list-all | awk '$1 == \"target:\" {print $2}'); "
      "p \"zone $z\" \"$t\"; for s in $(firewall-cmd --zone=$z --list-ports); do case $s in *-*) "
      "a=${s%%-*}; b=${s#*-}; [ $((${b%%/*} - a)) -ge 1000 ] && p \"wide $z\" \"$s\" ;; esac; done; done; fi; "
      "if [ \"$(id -u)\" = 0 ]; then p all read; "
      "ufw status | grep -qx 'Status: active' && p ufw active; "
      "nft list ruleset | awk '/hook input/ {i = 1; if (/policy drop/) f = 1} "
      "/^[ \\t]*}/ {i = 0} i && /(^|[ \\t])(drop|reject)/ {f = 1} END {if (f) print \"nftables\\tfilters\"}'; "
      "for t in iptables ip6tables; do $t -S INPUT | grep -qE '^-P INPUT DROP|-j (DROP|REJECT)' && "
      "p $t filters; done; fi; echo \"$OK\"" },
    { "access", "SELinux, AppArmor, the crypto policy", 0,
      P "command -v getenforce >/dev/null && p selinux \"$(getenforce)\"; "
      "p selinux-config \"$(sed -n 's/^[[:space:]]*SELINUX=[[:space:]]*\\([a-z]*\\).*/\\1/p' "
      "/etc/selinux/config | tail -n 1)\"; "
      "grep -qw 'selinux=0' /proc/cmdline && p selinux-boot off; "
      "p apparmor \"$(cat /sys/module/apparmor/parameters/enabled)\"; "
      "command -v update-crypto-policies >/dev/null && p crypto \"$(update-crypto-policies --show)\"; "
      "echo \"$OK\"" },
    /* Of a password only what kind of hash it is ever leaves this piece. */
    { "accounts", "accounts and how their passwords are kept", 1,
      P "awk -F: '$3 == 0 && $1 != \"root\" {print \"twin \" $1 \"\\t\"}' /etc/passwd; "
      "if [ -r /etc/shadow ]; then p shadow read; "
      "while IFS=: read -r u h last min max rest; do case \"$h\" in '') p \"empty $u\" ''; continue ;; "
      "'!'*|'*'*) continue ;; '$1$'*) p \"old $u\" MD5 ;; '$'*|_*) ;; "
      "*) [ ${#h} = 13 ] && p \"old $u\" DES || continue ;; esac; "
      "case \"$max\" in ''|-1) p \"endless $u\" never ;; *[!0-9]*) ;; "
      "*) [ \"$max\" -gt 365 ] && p \"endless $u\" \"$max days\" ;; esac; done < /etc/shadow; fi; "
      "echo \"$OK\"" },
    { "sudo", "sudo rules that ask for no password", 1,
      P "[ -r /etc/sudoers ] || exit 0; "
      "grep -rhsE '^[^#]*NOPASSWD' /etc/sudoers /etc/sudoers.d | sed 's/[[:space:]][[:space:]]*/ /g; s/$/\\t/'; "
      "echo \"$OK\"" },
    { "keys", "weak keys that may log in", 1,
      P "[ \"$(id -u)\" = 0 ] && command -v ssh-keygen >/dev/null || exit 0; "
      "cut -d: -f6 /etc/passwd | sort -u | while read -r h; do "
      "for f in \"$h/.ssh/authorized_keys\" \"$h/.ssh/authorized_keys2\"; do [ -f \"$f\" ] || continue; "
      "ssh-keygen -lf \"$f\" | awk -v f=\"$f\" '{t = $NF; if (t == \"(DSA)\" || (t == \"(RSA)\" && $1 < 2048)) "
      "print f \" \" $2 \"\\t\" $1 \" bits \" t}'; done; done; echo \"$OK\"" },
    { "modes", "permissions of key system files", 1,
      P "for f in /etc/shadow /etc/gshadow /etc/sudoers /etc/ssh/ssh_host_*_key; do [ -f $f ] && "
      "p \"secret $f\" \"$(stat -c '%a %U %G' $f)\"; done; "
      "for f in /etc/passwd /etc/group /etc/crontab /etc/ssh/sshd_config /etc/fstab /etc /usr /usr/bin "
      "/usr/sbin /root /etc/cron.d /etc/sudoers.d /var/log; do [ -e $f ] && "
      "p \"open $f\" \"$(stat -L -c '%a %U %G' $f)\"; done; echo \"$OK\"" },
    { "files", "files anyone may change, or whose owner is gone", 1,
      P "{ echo /; awk '$3 ~ /^(ext[234]|xfs|btrfs|f2fs|zfs|tmpfs|overlay)$/ && ($3 != \"overlay\" || $2 == \"/\") "
      "&& $2 !~ /^\\/(proc|sys|dev|run)(\\/|$)/ {print $2}' /proc/mounts; } | sort -u | while read -r m; do "
      "find \"$(printf \"$m\")\" -xdev \\( -path /proc -o -path /sys -o -path /dev -o -path /run -o -path /var/lib/docker -o "
      "-path /var/lib/containers \\) -prune -o \\( \\( -type f -perm -0002 -printf 'w %p\\0' \\) , "
      "\\( -type d -perm -0002 ! -perm -1000 -printf 'd %p\\0' \\) , "
      "\\( \\( -nouser -o -nogroup \\) -printf 'u %p\\0' \\) \\); done | tr '\\n\\t\\000' '??\\n' | sort -u | "
      "awk '{k = $1; if (++n[k] <= 20) print $0 \"\\t\"} END {for (k in n) print \"count \" k \"\\t\" n[k]}'; "
      "echo \"$OK\"" },
    { "kernel", "kernel settings", 0,
      P "for k in kernel/randomize_va_space fs/protected_symlinks fs/protected_hardlinks "
      "net/ipv4/tcp_syncookies net/ipv4/conf/all/accept_source_route; do "
      "[ -r /proc/sys/$k ] && p $k \"$(cat /proc/sys/$k)\"; done; "
      "for f in /proc/sys/net/ipv4/conf/*/accept_redirects /proc/sys/net/ipv6/conf/*/accept_redirects; do "
      "case $f in */lo/*) continue ;; esac; [ \"$(cat $f)\" = 1 ] && p \"redirects ${f#/proc/sys/}\" on; done; "
      "echo \"$OK\"" },
    { "upkeep", "the clock, the logs, auditing", 0,
      P "[ -d /run/systemd/system ] || exit 0; a() { [ \"$(systemctl is-active $1)\" = active ]; }; "
      "for u in chronyd chrony systemd-timesyncd ntpd ntp ntpsec openntpd; do a $u && p clock $u; done; "
      "p synced \"$(timedatectl show -p NTPSynchronized --value)\"; "
      "for u in rsyslog syslog-ng; do a $u && p logs $u; done; [ -d /var/log/journal ] && p logs journal; "
      "a auditd && p audit running; echo \"$OK\"" },
    { "ports", "what listens on the network", 0,
      P "command -v ss >/dev/null || exit 0; ss -tulpn | awk 'NR > 1 {a = $5; q = a; sub(/.*:/, \"\", q); "
      "sub(/:[^:]*$/, \"\", a); if (a ~ /^127\\./ || a == \"[::1]\" || a ~ /^\\[::ffff:127\\./) next; w = \"\"; "
      "if (match($0, /\\(\"[^\"]*\"/)) w = substr($0, RSTART + 2, RLENGTH - 3); "
      "print $1 \" \" q \"\\t\" a \" \" w}' | sort -u; echo \"$OK\"" },
    { "lynis", "Lynis's own report", 1,
      P "command -v lynis >/dev/null && p there yes; f=/var/log/lynis-report.dat; [ -e $f ] && p there yes; "
      "[ -r $f ] && { p report read; grep -aE '^(report_datetime_start|hardening_index|warning\\[\\]|"
      "suggestion\\[\\])=' $f | head -n 400 | sed 's/\\t/ /g; s/=/\\t/'; }; echo \"$OK\"" },
    { "id", "who asked", 0, IR_ID },
    { NULL, NULL, 0, NULL },
};
#undef P

/* --- the facts ----------------------------------------------------------- */

/* The next KEY<tab>VALUE line of a piece, as its own strings. 0 at the end. */
typedef struct {
    const char *at;
    char *line;
    const char *key, *val;
} Fact;

static int fact_next(Fact *f)
{
    while (f->at && *f->at) {
        size_t n = strcspn(f->at, "\n");
        free(f->line);
        f->line = xstrndup(f->at, n);
        f->at += n + (f->at[n] == '\n');
        char *tab = strchr(f->line, '\t');
        if (tab && tab > f->line) {
            *tab = '\0';
            f->key = f->line;
            f->val = tab + 1;
            return 1;
        }
    }
    free(f->line);
    f->line = NULL;
    return 0;
}

/* The piece's text if it was read there (it ends with =ok), or NULL. */
static const char *piece(const IrParts *p, const char *name)
{
    const IrPart *t = ir_part(p, name);
    if (!t || !t->whole)
        return NULL;
    size_t n = strlen(t->data);
    while (n && t->data[n - 1] == '\n')
        n--;
    if (n < 3 || memcmp(t->data + n - 3, "=ok", 3) != 0 || (n > 3 && t->data[n - 4] != '\n'))
        return NULL;
    return t->data;
}

/* The first value of `key` there, "" if there is none. */
static void fact(const char *text, const char *key, char *out, size_t n)
{
    Fact f = { text, NULL, NULL, NULL };
    out[0] = '\0';
    while (fact_next(&f))
        if (!strcmp(f.key, key)) {
            snprintf(out, n, "%s", f.val);
            free(f.line);
            return;
        }
}

static int has(const char *text, const char *key, const char *val)
{
    char v[200];
    fact(text, key, v, sizeof v);
    return val ? !strcmp(v, val) : v[0] != '\0';
}

/* --- the judging --------------------------------------------------------- */

typedef struct {
    HdReport *r;
    const IrParts *p;
    int rpm, deb, guest;    /* what kind of system; a container or WSL */
    char guest_name[60];
} Judge;

static void q(Buf *b, const char *s)
{
    ir_quote(b, s, strlen(s));
}

static void set(Judge *j, int check, int state, const char *what)
{
    HdResult *x = &j->r->r[check];
    x->state = state;
    buf_adds(&x->what, what);
}

/* One more thing found, after what is there; `n` counts them. */
static void more(Buf *b, int *n, const char *s)
{
    if ((*n)++ < 10) {
        buf_adds(b, b->len ? ", " : "");
        q(b, s);
    }
}

static void rest(Buf *b, int n)
{
    if (n > 10) {
        char t[40];
        snprintf(t, sizeof t, " and %d more", n - 10);
        buf_adds(b, t);
    }
}

static void fix(Judge *j, int check, const char *text)
{
    buf_adds(&j->r->r[check].fix, text);
}

/* Where an ssh setting goes, and how the server takes it up. */
static void fix_sshd(Judge *j, int check, const char *sshd, const char *before, const char *lines)
{
    fix(j, check, before);
    fix(j, check, "put ");
    fix(j, check, lines);
    fix(j, check, has(sshd, "dropin", "yes")
                  ? " in `/etc/ssh/sshd_config.d/00-hardening.conf` (the first value sshd reads counts)"
                  : " at the top of `/etc/ssh/sshd_config` (the first value sshd reads counts)");
    fix(j, check, j->deb ? ", then `sudo sshd -t && sudo systemctl reload ssh`"
                         : ", then `sudo sshd -t && sudo systemctl reload sshd`");
}

/* Is `word` one of the comma-separated `list`? With `part`, inside one. */
static int listed(const char *list, const char *word, int part, Buf *found, int *n)
{
    int hit = 0;
    for (const char *s = list; *s;) {
        size_t l = strcspn(s, ",");
        char *one = xstrndup(s, l);
        if (part ? strstr(one, word) != NULL : !strcmp(one, word)) {
            more(found, n, one);
            hit = 1;
        }
        free(one);
        s += l + (s[l] == ',');
    }
    return hit;
}

static void judge_sshd(Judge *j)
{
    static const int all[] = { C_ROOT_LOGIN, C_EMPTY_LOGIN, C_PASSWORDS, C_SSH_CRYPTO, C_X11 };
    const char *s = piece(j->p, "sshd");
    if (!s)
        return;
    if (has(s, "there", "no") || !has(s, "running", "yes")) {
        for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
            set(j, all[i], HD_NA, has(s, "there", "no") ? "no ssh server here" : "the ssh server is not running");
        return;
    }
    if (!has(s, "settings", "read"))        /* (sshd -T needs root) */
        return;
    char root[40], pass[20], kbd[20], pam[20], methods[300], v[4000];
    fact(s, "permitrootlogin", root, sizeof root);
    fact(s, "passwordauthentication", pass, sizeof pass);
    fact(s, "kbdinteractiveauthentication", kbd, sizeof kbd);
    if (!kbd[0])
        fact(s, "challengeresponseauthentication", kbd, sizeof kbd);
    fact(s, "usepam", pam, sizeof pam);
    fact(s, "authenticationmethods", methods, sizeof methods);
    int by_pass = !strcmp(pass, "yes"), by_kbd = !strcmp(kbd, "yes") && strcmp(pam, "no") != 0;
    int key_needed = methods[0] != '\0' && strcmp(methods, "any") != 0;
    for (const char *m = methods; key_needed && *m;) {     /* a key in each way in */
        size_t l = strcspn(m, " ");
        char *one = xstrndup(m, l);
        key_needed = strstr(one, "publickey") != NULL;
        free(one);
        m += l + strspn(m + l, " ");
    }
    int passwords = (by_pass || by_kbd) && !key_needed;
    if (!root[0] || !pass[0])
        return;
    if (!strcmp(root, "yes") && passwords) {
        set(j, C_ROOT_LOGIN, HD_FAIL, "`PermitRootLogin yes`, and passwords are taken");
        fix_sshd(j, C_ROOT_LOGIN, s, "", "`PermitRootLogin prohibit-password`");
    } else {
        set(j, C_ROOT_LOGIN, HD_PASS, "");
    }
    if (passwords) {
        set(j, C_PASSWORDS, HD_FAIL, by_pass && by_kbd ? "`PasswordAuthentication yes` and "
                                                         "`KbdInteractiveAuthentication yes`"
                                   : by_pass ? "`PasswordAuthentication yes`"
                                             : "`KbdInteractiveAuthentication yes`");
        fix_sshd(j, C_PASSWORDS, s, "first see that your key logs in, and keep this session open. Then ",
                 "`PasswordAuthentication no` and `KbdInteractiveAuthentication no`");
    } else {
        set(j, C_PASSWORDS, HD_PASS, "");
    }
    if (has(s, "permitemptypasswords", "yes")) {
        set(j, C_EMPTY_LOGIN, HD_FAIL, "`PermitEmptyPasswords yes`");
        fix_sshd(j, C_EMPTY_LOGIN, s, "", "`PermitEmptyPasswords no`");
    } else {
        set(j, C_EMPTY_LOGIN, HD_PASS, "");
    }
    if (has(s, "x11forwarding", "yes")) {
        set(j, C_X11, HD_FAIL, "`X11Forwarding yes`");
        fix_sshd(j, C_X11, s, "", "`X11Forwarding no`");
    } else {
        set(j, C_X11, HD_PASS, "");
    }
    Buf weak = {0};
    int n = 0;
    fact(s, "ciphers", v, sizeof v);
    listed(v, "-cbc", 1, &weak, &n);
    listed(v, "arcfour", 1, &weak, &n);
    fact(s, "macs", v, sizeof v);
    listed(v, "md5", 1, &weak, &n);
    fact(s, "kexalgorithms", v, sizeof v);
    listed(v, "-sha1", 1, &weak, &n);
    fact(s, "pubkeyacceptedalgorithms", v, sizeof v);
    if (!v[0])
        fact(s, "pubkeyacceptedkeytypes", v, sizeof v);
    listed(v, "ssh-dss", 0, &weak, &n);
    listed(v, "ssh-rsa", 0, &weak, &n);
    rest(&weak, n);
    set(j, C_SSH_CRYPTO, n ? HD_FAIL : HD_PASS, n ? weak.s : "");
    if (n)
        fix(j, C_SSH_CRYPTO, j->rpm
            ? "see what brings them in: `update-crypto-policies --show` (then `sudo update-crypto-policies "
              "--set DEFAULT`), or a `Ciphers`, `MACs`, `KexAlgorithms` or `PubkeyAcceptedAlgorithms` line in "
              "`/etc/ssh/sshd_config` or `sshd_config.d/`. Old clients may need an update first"
            : "take them out of the `Ciphers`, `MACs`, `KexAlgorithms` or `PubkeyAcceptedAlgorithms` line in "
              "`/etc/ssh/sshd_config` or `sshd_config.d/`: ssh does not have them on by itself. Old clients "
              "may need an update first");
    buf_free(&weak);
}

static void judge_firewall(Judge *j)
{
    const char *s = piece(j->p, "firewall");
    if (j->guest) {
        set(j, C_FIREWALL, HD_NA, "the host's firewall is what counts here");
        set(j, C_WIDE, HD_NA, "the host's firewall is what counts here");
        return;
    }
    if (!s)
        return;
    if (has(s, "firewalld", "running")) {
        Fact f = { s, NULL, NULL, NULL };
        Buf wide = {0};
        int n = 0;
        while (fact_next(&f))
            if (!strncmp(f.key, "wide ", 5)) {
                char one[200];
                snprintf(one, sizeof one, "%.90s in zone %.90s", f.val, f.key + 5);
                if (!wide.len || !strstr(wide.s, one))      /* (the default zone is active, too) */
                    more(&wide, &n, one);
            }
        set(j, C_WIDE, n ? HD_FAIL : HD_PASS, n ? wide.s : "");
        if (n)
            fix(j, C_WIDE, "`sudo firewall-cmd --set-default-zone=public` lets in only what is named (Fedora "
                "Workstation's own zone has this range open). Then open what you do serve: `sudo firewall-cmd "
                "--permanent --add-port=8080/tcp`, and `--reload`");
        buf_free(&wide);
    } else {
        set(j, C_WIDE, HD_NA, "firewalld is not in use");
    }
    if (has(s, "firewalld", "running")) {
        Fact f = { s, NULL, NULL, NULL };
        Buf open = {0};
        int n = 0;
        while (fact_next(&f))
            if (!strncmp(f.key, "zone ", 5) && !strcmp(f.val, "ACCEPT"))
                more(&open, &n, f.key + 5);
        if (n) {
            set(j, C_FIREWALL, HD_FAIL, "firewalld runs, but lets everything in through zone ");
            buf_adds(&j->r->r[C_FIREWALL].what, open.s);
            fix(j, C_FIREWALL, "put that network in a zone that filters: `sudo firewall-cmd "
                "--set-default-zone=public` (and `--change-interface` for an interface set apart), after a "
                "look at `firewall-cmd --zone=public --list-all` for what you need let in");
        } else {
            set(j, C_FIREWALL, HD_PASS, "");
        }
        buf_free(&open);
        return;
    }
    if (has(s, "ufw", NULL) || has(s, "nftables", NULL) || has(s, "iptables", NULL)) {
        set(j, C_FIREWALL, HD_PASS, "");
        return;
    }
    if (!has(s, "all", "read"))
        return;
    set(j, C_FIREWALL, HD_FAIL, "nothing filters what comes in: not firewalld, ufw, nftables or iptables");
    char port[20] = "22";
    const char *sshd = piece(j->p, "sshd");
    if (sshd)
        fact(sshd, "port", port, sizeof port);
    if (!port[0] || strspn(port, "0123456789") != strlen(port))
        snprintf(port, sizeof port, "22");
    char t[500];
    if (j->deb)
        snprintf(t, sizeof t, "let ssh in first, or you lock yourself out: `sudo ufw allow %s/tcp`, then `sudo ufw "
                 "enable` (`sudo apt install ufw` if it is not there)", port);
    else if (!strcmp(port, "22"))
        snprintf(t, sizeof t, "`sudo systemctl enable --now firewalld` (`sudo dnf install firewalld` if it is not "
                 "there). Its public zone lets ssh in on port 22; anything else you serve needs `sudo "
                 "firewall-cmd --permanent --add-service=NAME` and `--reload`");
    else
        snprintf(t, sizeof t, "ssh is on port %s, so let that in first, or you lock yourself out: `sudo "
                 "firewall-offline-cmd --add-port=%s/tcp`, then `sudo systemctl enable --now firewalld` (`sudo dnf "
                 "install firewalld` if it is not there)", port, port);
    fix(j, C_FIREWALL, t);
}

static void judge_access(Judge *j)
{
    const char *s = piece(j->p, "access");
    if (!s)
        return;
    char now[30], conf[30];
    fact(s, "selinux", now, sizeof now);
    fact(s, "selinux-config", conf, sizeof conf);
    if (j->guest) {
        set(j, C_MAC, HD_NA, "the host's kernel decides that here");
    } else if (j->rpm || now[0]) {
        if (!now[0])
            ;                               /* (no getenforce: not known) */
        else if (!strcmp(now, "Enforcing") && (!conf[0] || !strcmp(conf, "enforcing")))
            set(j, C_MAC, HD_PASS, "");
        else if (!strcmp(now, "Enforcing")) {
            set(j, C_MAC, HD_FAIL, "SELinux is enforcing now, but will not be after a reboot: `SELINUX=");
            buf_adds(&j->r->r[C_MAC].what, !strcmp(conf, "permissive") ? "permissive`" : "disabled`");
            fix(j, C_MAC, "put `SELINUX=enforcing` in `/etc/selinux/config`");
        } else if (!strcmp(now, "Permissive")) {
            set(j, C_MAC, HD_FAIL, "SELinux only warns: `Permissive`");
            fix(j, C_MAC, "see what it would have stopped (`sudo ausearch -m AVC -ts boot`), then `sudo setenforce 1`, "
                          "and `SELINUX=enforcing` in `/etc/selinux/config` to keep it");
        } else {
            set(j, C_MAC, HD_FAIL, "SELinux is off");
            fix(j, C_MAC, "in this order, or it may not boot: `SELINUX=permissive` in `/etc/selinux/config`; ");
            if (has(s, "selinux-boot", "off"))
                fix(j, C_MAC, "`sudo grubby --update-kernel ALL --remove-args selinux`; ");
            fix(j, C_MAC, "`sudo fixfiles -F onboot`; reboot, which labels every file and takes a while; then "
                          "`SELINUX=enforcing` and reboot once more");
        }
    } else if (has(s, "apparmor", "Y")) {
        set(j, C_MAC, HD_PASS, "");
    } else if (j->deb) {
        set(j, C_MAC, HD_FAIL, "AppArmor is off");
        fix(j, C_MAC, "`sudo apt install apparmor apparmor-utils`, take `apparmor=0` off the kernel's command line if "
                      "it is there (`/etc/default/grub`, then `sudo update-grub`), and reboot");
    } else {
        set(j, C_MAC, HD_NA, "this system uses neither");
    }
    char pol[80];
    fact(s, "crypto", pol, sizeof pol);
    if (!pol[0]) {
        set(j, C_CRYPTO_POLICY, HD_NA, "this system has no such policy");
    } else if (strstr(pol, "LEGACY") || strstr(pol, ":SHA1") || strstr(pol, "AD-SUPPORT-LEGACY")) {
        set(j, C_CRYPTO_POLICY, HD_FAIL, "");
        q(&j->r->r[C_CRYPTO_POLICY].what, pol);
        buf_adds(&j->r->r[C_CRYPTO_POLICY].what, " lets old, weak encryption be used");
        fix(j, C_CRYPTO_POLICY, "`sudo update-crypto-policies --set DEFAULT`, then reboot. Something old that needs it "
                                "will stop connecting: find out what first");
    } else {
        set(j, C_CRYPTO_POLICY, HD_PASS, "");
    }
}

static void judge_accounts(Judge *j)
{
    const char *s = piece(j->p, "accounts");
    if (!s)
        return;
    Buf twin = {0}, empty = {0}, old = {0}, endless = {0};
    int nt = 0, ne = 0, no = 0, nl = 0;
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f)) {
        if (!strncmp(f.key, "twin ", 5))
            more(&twin, &nt, f.key + 5);
        else if (!strncmp(f.key, "empty ", 6))
            more(&empty, &ne, f.key + 6);
        else if (!strncmp(f.key, "old ", 4))
            more(&old, &no, f.key + 4);
        else if (!strncmp(f.key, "endless ", 8))
            more(&endless, &nl, f.key + 8);
    }
    rest(&twin, nt);
    rest(&empty, ne);
    rest(&old, no);
    rest(&endless, nl);
    set(j, C_ROOT_TWINS, nt ? HD_FAIL : HD_PASS, nt ? twin.s : "");
    if (nt)
        fix(j, C_ROOT_TWINS, "if you did not make them, stop here and look into it (`cnotes ir`). Else take "
                             "its line out with `sudo vipw` and `sudo vipw -s`, and give people sudo instead");
    if (has(s, "shadow", "read")) {
        set(j, C_NO_PASSWORD, ne ? HD_FAIL : HD_PASS, ne ? empty.s : "");
        if (ne)
            fix(j, C_NO_PASSWORD, "`sudo passwd -l NAME` locks it; `sudo passwd NAME` gives it one");
        set(j, C_OLD_HASHES, no ? HD_FAIL : HD_PASS, no ? old.s : "");
        if (no)
            fix(j, C_OLD_HASHES, "a new password is kept in the system's present form: `sudo passwd NAME`, or `sudo "
                                 "chage -d 0 NAME` to ask for one at the next login");
        set(j, C_AGING, nl ? HD_FAIL : HD_PASS, nl ? endless.s : "");
        if (nl)
            fix(j, C_AGING, "`sudo chage -M 365 NAME`, and `PASS_MAX_DAYS 365` in `/etc/login.defs` for new accounts. "
                            "NIST advises against changing passwords on a timer; many audits still ask for it");
    }
    buf_free(&twin);
    buf_free(&empty);
    buf_free(&old);
    buf_free(&endless);
}

/* A check that fails for each fact of a piece. */
static void judge_each(Judge *j, const char *name, int check, const char *how, int with_val)
{
    const char *s = piece(j->p, name);
    if (!s)
        return;
    Buf b = {0};
    int n = 0;
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f)) {
        Buf one = {0};
        buf_adds(&one, f.key);
        if (with_val && f.val[0]) {
            buf_adds(&one, ": ");
            buf_adds(&one, f.val);
        }
        more(&b, &n, one.s);
        buf_free(&one);
    }
    rest(&b, n);
    set(j, check, n ? HD_FAIL : HD_PASS, n ? b.s : "");
    if (n)
        fix(j, check, how);
    buf_free(&b);
}

static void judge_modes(Judge *j)
{
    const char *s = piece(j->p, "modes");
    if (!s)
        return;
    Buf b = {0}, cmd = {0};
    int n = 0, any = 0;
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f)) {
        int secret = !strncmp(f.key, "secret ", 7);
        const char *path = strchr(f.key, ' ');
        char owner[80], group[80];
        unsigned mode;
        if (!path || sscanf(f.val, "%o %79s %79s", &mode, owner, group) != 3)
            continue;
        path++;
        any = 1;
        int own_group = !strcmp(group, "root") || !strcmp(group, "shadow") || !strcmp(group, "ssh_keys");
        int bad = secret ? (mode & 0027) != 0 || ((mode & 0040) && !own_group)
                         : (mode & 0002) != 0 || ((mode & 0020) && strcmp(group, "root") != 0 &&
                                                  strcmp(group, "syslog") != 0);
        int owned = !strcmp(owner, "root");
        if (!bad && owned)
            continue;
        Buf one = {0};
        buf_adds(&one, path);
        buf_adds(&one, ": ");
        buf_adds(&one, f.val);
        more(&b, &n, one.s);
        buf_free(&one);
        if (n <= 6 && strspn(path, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._-") ==
                      strlen(path)) {
            buf_adds(&cmd, cmd.len ? ", `sudo " : "`sudo ");
            buf_adds(&cmd, !owned ? "chown root " : secret ? "chmod g-wx,o-rwx " : "chmod go-w ");
            buf_adds(&cmd, path);
            buf_adds(&cmd, "`");
        }
    }
    if (!any)
        return;
    rest(&b, n);
    set(j, C_MODES, n ? HD_FAIL : HD_PASS, n ? b.s : "");
    if (n) {
        fix(j, C_MODES, cmd.len ? cmd.s : "take away what others may do there");
        fix(j, C_MODES, ". Find out why, too: no package leaves them so");
    }
    buf_free(&b);
    buf_free(&cmd);
}

static void judge_files(Judge *j)
{
    static const struct { char k; int check; const char *how; } each[] = {
        { 'w', C_WRITABLE, "`sudo chmod o-w FILE`. If a program needs it so, give it the file's group instead" },
        { 'd', C_STICKY, "`sudo chmod +t FOLDER` keeps it shared, but each file its owner's to delete; `sudo chmod o-w "
                         "FOLDER` if it need not be shared" },
        { 'u', C_NO_OWNER, "`sudo chown NAME:GROUP FILE`, or delete it. The next account made could get that old number, "
                           "and the files with it" },
    };
    const char *s = piece(j->p, "files");
    if (!s)
        return;
    for (size_t e = 0; e < sizeof each / sizeof each[0]; e++) {
        Buf b = {0};
        int n = 0, all = 0;
        Fact f = { s, NULL, NULL, NULL };
        char count[10];
        snprintf(count, sizeof count, "count %c", each[e].k);
        while (fact_next(&f)) {
            if (!strcmp(f.key, count))
                all = atoi(f.val);
            else if (f.key[0] == each[e].k && f.key[1] == ' ')
                more(&b, &n, f.key + 2);
        }
        rest(&b, all > n ? all : n);
        set(j, each[e].check, n ? HD_FAIL : HD_PASS, n ? b.s : "");
        if (n)
            fix(j, each[e].check, each[e].how);
        buf_free(&b);
    }
}

static void judge_kernel(Judge *j)
{
    static const struct { const char *key, *want; int check; } each[] = {
        { "kernel/randomize_va_space", "2", C_KERNEL },
        { "fs/protected_symlinks", "1", C_KERNEL },
        { "fs/protected_hardlinks", "1", C_KERNEL },
        { "net/ipv4/tcp_syncookies", "1", C_KERNEL },
        { "net/ipv4/conf/all/accept_source_route", "0", C_REDIRECTS },
    };
    if (j->guest) {
        set(j, C_KERNEL, HD_NA, "the host's kernel decides that here");
        set(j, C_REDIRECTS, HD_NA, "the host's kernel decides that here");
        return;
    }
    const char *s = piece(j->p, "kernel");
    if (!s)
        return;
    Buf b[2] = {{0}, {0}}, line[2] = {{0}, {0}};
    int n[2] = { 0, 0 }, seen[2] = { 0, 0 };
    for (size_t e = 0; e < sizeof each / sizeof each[0]; e++) {
        int w = each[e].check == C_REDIRECTS;
        char v[20], name[80];
        fact(s, each[e].key, v, sizeof v);
        if (!v[0])
            continue;
        seen[w] = 1;
        if (!strcmp(v, each[e].want) || (!strcmp(each[e].key, "net/ipv4/tcp_syncookies") && !strcmp(v, "2")))
            continue;
        snprintf(name, sizeof name, "%s", each[e].key);
        for (char *c = name; *c; c++)
            if (*c == '/')
                *c = '.';
        char t[120];
        snprintf(t, sizeof t, "%s = %s", name, v);
        more(&b[w], &n[w], t);
        snprintf(t, sizeof t, "%s`%s = %s`", line[w].len ? ", " : "", name, each[e].want);
        buf_adds(&line[w], t);
    }
    int red4 = 0, red6 = 0;
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f)) {
        red4 |= !strncmp(f.key, "redirects net/ipv4/", 19);
        red6 |= !strncmp(f.key, "redirects net/ipv6/", 19);
    }
    if (red4) {
        more(&b[1], &n[1], "net.ipv4.conf.*.accept_redirects = 1");
        buf_adds(&line[1], line[1].len ? ", " : "");
        buf_adds(&line[1], "`net.ipv4.conf.*.accept_redirects = 0`");
    }
    if (red6) {
        more(&b[1], &n[1], "net.ipv6.conf.*.accept_redirects = 1");
        buf_adds(&line[1], line[1].len ? ", " : "");
        buf_adds(&line[1], "`net.ipv6.conf.*.accept_redirects = 0`");
    }
    for (int w = 0; w < 2; w++) {
        int check = w ? C_REDIRECTS : C_KERNEL;
        if (seen[w] || n[w])
            set(j, check, n[w] ? HD_FAIL : HD_PASS, n[w] ? b[w].s : "");
        if (n[w]) {
            fix(j, check, "put ");
            fix(j, check, line[w].s);
            fix(j, check, " in `/etc/sysctl.d/90-hardening.conf`, a line each, then `sudo systemctl restart "
                          "systemd-sysctl`");
        }
        buf_free(&b[w]);
        buf_free(&line[w]);
    }
}

static void judge_upkeep(Judge *j)
{
    if (j->guest) {
        set(j, C_TIME, HD_NA, "the host keeps the clock here");
        set(j, C_AUDIT, HD_NA, "the host's kernel does that here");
    }
    const char *s = piece(j->p, "upkeep");
    if (!s) {                               /* (no systemd: a container keeps no logs of its own) */
        if (j->guest)
            set(j, C_LOGS, HD_NA, "the host keeps the logs here");
        return;
    }
    if (!j->guest) {
        if (has(s, "clock", NULL) || has(s, "synced", "yes")) {
            set(j, C_TIME, HD_PASS, "");
        } else {
            set(j, C_TIME, HD_FAIL, "nothing sets the clock, so the times in its logs drift from everyone else's");
            fix(j, C_TIME, j->deb ? "`sudo apt install systemd-timesyncd`, then `sudo timedatectl set-ntp true`"
                                  : "`sudo dnf install chrony`, then `sudo systemctl enable --now chronyd`");
        }
        if (has(s, "audit", "running")) {
            set(j, C_AUDIT, HD_PASS, "");
        } else if (j->rpm) {
            set(j, C_AUDIT, HD_FAIL, "auditd is not running: SELinux denials and logins are not kept in the audit log");
            fix(j, C_AUDIT, "`sudo dnf install audit`, then `sudo systemctl enable --now auditd`");
        } else {
            set(j, C_AUDIT, HD_NA, "this system does not have it on by itself");
        }
    }
    if (has(s, "logs", NULL)) {
        set(j, C_LOGS, HD_PASS, "");
    } else {
        set(j, C_LOGS, HD_FAIL, "only the journal in memory: after a reboot there is nothing to look into");
        fix(j, C_LOGS, "`sudo mkdir -p /var/log/journal`, `sudo systemd-tmpfiles --create --prefix /var/log/journal`, "
                       "then `sudo journalctl --flush`");
    }
}

static void judge_ports(Judge *j)
{
    static const struct { const char *port, *name; int check; } known[] = {
        { "tcp 21", "ftp", C_CLEAR_TEXT }, { "tcp 23", "telnet", C_CLEAR_TEXT },
        { "tcp 512", "rexec", C_CLEAR_TEXT }, { "tcp 513", "rlogin", C_CLEAR_TEXT },
        { "tcp 514", "rsh", C_CLEAR_TEXT }, { "udp 69", "tftp", C_CLEAR_TEXT },
        { "tcp 1433", "SQL Server", C_ADMIN_PORTS }, { "tcp 1521", "Oracle", C_ADMIN_PORTS },
        { "tcp 2375", "Docker, with no login", C_ADMIN_PORTS }, { "tcp 3306", "MySQL", C_ADMIN_PORTS },
        { "tcp 5432", "PostgreSQL", C_ADMIN_PORTS }, { "tcp 5984", "CouchDB", C_ADMIN_PORTS },
        { "tcp 6379", "Redis", C_ADMIN_PORTS }, { "tcp 9200", "Elasticsearch", C_ADMIN_PORTS },
        { "tcp 11211", "memcached", C_ADMIN_PORTS }, { "udp 11211", "memcached", C_ADMIN_PORTS },
        { "tcp 27017", "MongoDB", C_ADMIN_PORTS },
    };
    const char *s = piece(j->p, "ports");
    if (!s)
        return;
    Buf b[2] = {{0}, {0}};
    int n[2] = { 0, 0 };
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f))
        for (size_t k = 0; k < sizeof known / sizeof known[0]; k++)
            if (!strcmp(f.key, known[k].port)) {
                int w = known[k].check == C_ADMIN_PORTS;
                /* 514/tcp is a log server's, too */
                if (!strcmp(f.key, "tcp 514") && (strstr(f.val, "syslog") || strstr(f.val, "systemd-journal")))
                    continue;
                char one[300];
                snprintf(one, sizeof one, "%s on %.120s, %.80s", known[k].name, f.val, f.key);
                more(&b[w], &n[w], one);
            }
    for (int w = 0; w < 2; w++) {
        int check = w ? C_ADMIN_PORTS : C_CLEAR_TEXT;
        rest(&b[w], n[w]);
        set(j, check, n[w] ? HD_FAIL : HD_PASS, n[w] ? b[w].s : "");
        buf_free(&b[w]);
    }
    if (n[1])
        fix(j, C_ADMIN_PORTS, "if only this machine uses it, have it listen on 127.0.0.1 (its own settings: "
                              "`bind-address`, `listen_addresses`, `bind`). Else let in only the machines that need it, "
                              "in the firewall, and see that it asks for a login");
    if (n[0])
        fix(j, C_CLEAR_TEXT, "ssh, sftp and scp do the same work encrypted: `sudo systemctl disable --now NAME`");
}

/* WARNING-ID|message|details|solution| */
static void lynis_line(StrVec *to, const char *v)
{
    char id[40];
    size_t l = strcspn(v, "|");
    if (!v[l] || l == 0 || l >= sizeof id || to->len >= 100)
        return;
    snprintf(id, sizeof id, "%.*s", (int)l, v);
    if (strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(id))
        return;
    const char *m = v + l + 1;
    size_t ml = strcspn(m, "|");
    Buf b = {0};
    ir_quote(&b, m, ml);
    const char *d = m[ml] ? m + ml + 1 : "";
    size_t dl = strcspn(d, "|");
    if (dl && !(dl == 1 && *d == '-')) {
        buf_adds(&b, ": ");
        ir_quote(&b, d, dl);
    }
    buf_adds(&b, " (");
    buf_adds(&b, id);
    buf_adds(&b, ")");
    sv_push(to, buf_take(&b));
}

static void judge_lynis(Judge *j)
{
    const char *s = piece(j->p, "lynis");
    if (!s || !has(s, "there", "yes"))
        return;
    HdReport *r = j->r;
    r->lynis = has(s, "report", "read") ? 2 : 1;
    fact(s, "report_datetime_start", r->lynis_when, sizeof r->lynis_when);
    fact(s, "hardening_index", r->lynis_index, sizeof r->lynis_index);
    if (strspn(r->lynis_when, "0123456789-: ") != strlen(r->lynis_when))
        r->lynis_when[0] = '\0';
    if (strspn(r->lynis_index, "0123456789") != strlen(r->lynis_index))
        r->lynis_index[0] = '\0';
    Fact f = { s, NULL, NULL, NULL };
    while (fact_next(&f)) {
        if (!strcmp(f.key, "warning[]"))
            lynis_line(&r->warnings, f.val);
        else if (!strcmp(f.key, "suggestion[]"))
            lynis_line(&r->suggestions, f.val);
    }
}

void hd_judge(const IrParts *p, const StrVec *accept, HdReport *r)
{
    memset(r, 0, sizeof *r);
    r->as_root = ir_as_root(p);
    ir_broken(p, r->broken, sizeof r->broken);
    Judge j;
    memset(&j, 0, sizeof j);
    j.r = r;
    j.p = p;
    const char *sys = piece(p, "system");
    if (sys) {
        char id[60], like[120];
        fact(sys, "id", id, sizeof id);
        fact(sys, "like", like, sizeof like);
        fact(sys, "guest", j.guest_name, sizeof j.guest_name);
        j.guest = j.guest_name[0] != '\0';
        j.rpm = strstr(like, "rhel") || strstr(like, "fedora") || strstr(like, "suse") ||
                !strcmp(id, "fedora") || !strcmp(id, "rhel") || !strcmp(id, "centos");
        j.deb = !j.rpm && (strstr(like, "debian") || !strcmp(id, "debian") || !strcmp(id, "ubuntu"));
    }
    if (!r->broken[0]) {
        judge_sshd(&j);
        judge_firewall(&j);
        judge_access(&j);
        judge_accounts(&j);
        judge_each(&j, "sudo", C_SUDO, "whoever gets into that account has root. Take `NOPASSWD:` out with `sudo visudo` "
                   "where a person uses it. cnotes's own `--sudo` needs such a rule: keep it to one account that logs in "
                   "by key only", 0);
        judge_each(&j, "keys", C_WEAK_KEYS, "have its owner make a new one (`ssh-keygen -t ed25519`), then take the old "
                   "line out of that file", 1);
        judge_modes(&j);
        judge_files(&j);
        judge_kernel(&j);
        judge_upkeep(&j);
        judge_ports(&j);
        judge_lynis(&j);
    }
    for (int k = 0; k < C_COUNT; k++) {
        HdResult *x = &r->r[k];
        if (x->state == HD_PASS && HD_CHECKS[k].root && !r->as_root)
            x->state = HD_UNKNOWN;          /* (it saw nothing wrong, but not all) */
        r->pass += x->state == HD_PASS;
        r->unknown += x->state == HD_UNKNOWN;
        if (x->state == HD_FAIL) {
            if (accept && sv_has_i(accept, HD_CHECKS[k].id))
                r->accepted++;
            else
                r->fail++;
        }
    }
}

void hd_free(HdReport *r)
{
    for (int k = 0; k < HD_MAX; k++) {
        buf_free(&r->r[k].what);
        buf_free(&r->r[k].fix);
    }
    sv_free(&r->warnings);
    sv_free(&r->suggestions);
    memset(r, 0, sizeof *r);
}

#define SUGGEST_MAX 10      /* of Lynis's suggestions, in the note */

/* --- the note's part ----------------------------------------------------- */

/* The task line of `check` in the old part: 1 open, 2 ticked, 0 not there;
 * for a ticked one, what comes after its "(`id`, level)" into `after`. */
static int old_task(const char *part, int check, char *after, size_t n)
{
    char mark[80];
    snprintf(mark, sizeof mark, "(`%s`, ", HD_CHECKS[check].id);
    if (after)
        after[0] = '\0';
    for (const char *p = part ? part : ""; *p;) {
        size_t l = strcspn(p, "\n");
        if (l > 6 && !strncmp(p, "- [", 3) && p[4] == ']') {
            char *line = xstrndup(p, l), *at = strstr(line, mark);
            if (at) {
                int ticked = line[3] == 'x' || line[3] == 'X';
                char *e = strchr(at, ')');
                if (after && e)
                    snprintf(after, n, "%s", e + 1);
                free(line);
                return ticked ? 2 : 1;
            }
            free(line);
        }
        p += l + (p[l] == '\n');
    }
    return 0;
}

int hd_was_open(const char *part, int check)
{
    char after[300];
    int was = old_task(part, check, after, sizeof after);
    return was == 1 || (was == 2 && !strstr(after, "fixed 2"));
}

void hd_counts(const HdReport *r, char *out, size_t n)
{
    char t[2][60] = { "", "" };
    if (r->accepted)
        snprintf(t[0], sizeof t[0], ", %d accepted", r->accepted);
    if (r->unknown)
        snprintf(t[1], sizeof t[1], ", %d not known", r->unknown);
    snprintf(out, n, "%d as %s should be, %d to fix%s%s", r->pass, r->pass == 1 ? "it" : "they", r->fail,
             t[0], t[1]);
}

static void task(Buf *b, int check, const char *box, const char *after)
{
    buf_adds(b, box);
    buf_adds(b, HD_CHECKS[check].todo);
    buf_adds(b, " (`");
    buf_adds(b, HD_CHECKS[check].id);
    buf_adds(b, "`, ");
    buf_adds(b, hd_level(HD_CHECKS[check].level));
    buf_adds(b, ")");
    buf_adds(b, after);
    buf_adds(b, "\n");
}

static void names_of(const HdReport *r, int state, const StrVec *accept, const char *before, Buf *b)
{
    int n = 0;
    for (int k = 0; k < C_COUNT; k++) {
        if (r->r[k].state != state || (accept && !sv_has_i(accept, HD_CHECKS[k].id)))
            continue;
        buf_adds(b, n++ ? ", `" : before);
        if (n == 1)
            buf_adds(b, "`");
        buf_adds(b, HD_CHECKS[k].id);
        buf_adds(b, "`");
    }
    if (n)
        buf_adds(b, ".\n");
}

/* The checks that do not apply, those with one reason together. */
static void not_here(const HdReport *r, Buf *b)
{
    int n = 0;
    for (int k = 0; k < C_COUNT; k++) {
        const char *why = r->r[k].what.s ? r->r[k].what.s : "";
        int told = 0;
        for (int i = 0; i < k && !told; i++)
            told = r->r[i].state == HD_NA && !strcmp(r->r[i].what.s ? r->r[i].what.s : "", why);
        if (r->r[k].state != HD_NA || told)
            continue;
        buf_adds(b, n++ ? "; " : "Does not apply: ");
        int m = 0;
        for (int i = k; i < C_COUNT; i++)
            if (r->r[i].state == HD_NA && !strcmp(r->r[i].what.s ? r->r[i].what.s : "", why)) {
                buf_adds(b, m++ ? ", `" : "`");
                buf_adds(b, HD_CHECKS[i].id);
                buf_adds(b, "`");
            }
        buf_adds(b, " (");
        buf_adds(b, why);
        buf_adds(b, ")");
    }
    if (n)
        buf_adds(b, ".\n");
}

void hd_part(const HdReport *r, const char *old, const StrVec *accept, const char *when, Buf *out)
{
    char counts[200], after[300];
    hd_counts(r, counts, sizeof counts);
    buf_adds(out, "Checked ");
    buf_adds(out, when);
    buf_adds(out, r->as_root ? ": " : ", without root: ");
    buf_adds(out, counts);
    buf_adds(out, ". `cnotes harden` writes this part again each time, so your own words go outside it.\n");
    int open = 0;
    for (int k = 0; k < C_COUNT; k++) {
        const HdResult *x = &r->r[k];
        int was = old_task(old, k, after, sizeof after);
        if (x->state == HD_UNKNOWN && was == 1) {       /* it was open, and nobody knows better */
            buf_adds(out, open++ ? "" : "\n");
            task(out, k, "- [ ] ", ": it could not be checked this time");
            continue;
        }
        if (x->state != HD_FAIL || (accept && sv_has_i(accept, HD_CHECKS[k].id)))
            continue;
        buf_adds(out, open++ ? "" : "\n");
        /* ("fixed" is cnotes's own word: a tick without it was someone's) */
        task(out, k, "- [ ] ", was != 2 ? "" : strstr(after, "fixed 2") ? ": it is back"
                                                                       : ": it was ticked, but it is still so");
        buf_adds(out, "  - Found: ");
        buf_adds(out, x->what.s ? x->what.s : "");
        buf_adds(out, "\n  - Fix: ");
        buf_adds(out, x->fix.s ? x->fix.s : "");
        buf_adds(out, "\n");
    }
    int done = 0;
    for (int k = 0; k < C_COUNT; k++) {
        int was = old_task(old, k, after, sizeof after);
        if (!was || r->r[k].state != HD_PASS)
            continue;
        buf_adds(out, done++ ? "" : "\n");
        if (was == 1 || !strstr(after, "fixed 2")) {
            snprintf(after, sizeof after, ": fixed %.10s", when);
        }
        task(out, k, "- [x] ", after);
    }
    Buf b = {0};
    if (accept)
        names_of(r, HD_FAIL, accept, "Accepted here, so not to be fixed: ", &b);
    names_of(r, HD_UNKNOWN, NULL, r->as_root ? "Not known, since it could not be read: "
                                             : "Not known without root (`--sudo`): ", &b);
    not_here(r, &b);
    if (b.len) {
        buf_adds(out, "\n");
        for (const char *p = b.s; *p;) {
            size_t l = strcspn(p, "\n");
            buf_adds(out, "- ");
            buf_add(out, p, l);
            buf_adds(out, "\n");
            p += l + (p[l] == '\n');
        }
    }
    buf_free(&b);
    if (r->lynis == 1)
        buf_adds(out, "\nLynis is there but has no report cnotes can read: `sudo lynis audit system` makes one.\n");
    if (r->lynis < 2)
        return;
    buf_adds(out, "\n### Lynis\n\nIts last run there");
    if (r->lynis_when[0]) {
        buf_adds(out, ", ");
        buf_adds(out, r->lynis_when);
    }
    if (r->lynis_index[0]) {
        buf_adds(out, ": hardening index ");
        buf_adds(out, r->lynis_index);
    }
    char t[120];
    snprintf(t, sizeof t, ", %zu warning%s, %zu suggestion%s.\n", r->warnings.len, r->warnings.len == 1 ? "" : "s",
             r->suggestions.len, r->suggestions.len == 1 ? "" : "s");
    buf_adds(out, t);
    for (size_t i = 0; i < r->warnings.len; i++) {
        buf_adds(out, i ? "- [ ] " : "\n- [ ] ");
        buf_adds(out, r->warnings.items[i]);
        buf_adds(out, "\n");
    }
    for (size_t i = 0; i < r->suggestions.len && i < SUGGEST_MAX; i++) {
        buf_adds(out, i ? "- " : "\nIt suggests (`lynis show details ID` says more):\n\n- ");
        buf_adds(out, r->suggestions.items[i]);
        buf_adds(out, "\n");
    }
    if (r->suggestions.len > SUGGEST_MAX) {
        snprintf(t, sizeof t, "- and %zu more, in `/var/log/lynis-report.dat` there\n",
                 r->suggestions.len - SUGGEST_MAX);
        buf_adds(out, t);
    }
}
