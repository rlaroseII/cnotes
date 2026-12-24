/*
 * A mutation fuzzer for the core (no ncurses): builds a small vault from
 * random changes to real notes and runs every parser and query over it,
 * under AddressSanitizer and UBSan, so any out-of-bounds read, leak or
 * undefined behaviour stops the run with a report.
 *
 *     make fuzz                      # 20000 rounds, seed from the clock
 *     ./fuzz ROUNDS SEED             # repeat a run exactly
 *
 * A crash prints the seed and round, and leaves the input that caused it in
 * fuzz-crash.md, so it can be replayed: ./fuzz 1 SEED (with that round).
 * Needs a writable /dev/shm or $TMPDIR.
 */
#include "config.h"
#include "datefmt.h"
#include "hosts.h"
#include "json.h"
#include "links.h"
#include "meta.h"
#include "inventory.h"
#include "netcalc.h"
#include "mdtable.h"
#include "worklog.h"
#include "xlsx.h"
#include "dbs.h"
#include "secrets.h"
#include "publish.h"
#include "printout.h"
#include "spell.h"
#include "course.h"
#include "help.h"
#include "attach.h"
#include "nettools.h"
#include "nmapxml.h"
#include "evidence.h"
#include "ir.h"
#include "baseline.h"
#include "harden.h"
#include "patches.h"
#include "cvss.h"
#include "findings.h"
#include "findtools.h"
#include "xml.h"
#include "ops.h"
#include "props.h"
#include "recur.h"
#include "search.h"
#include "tasks.h"
#include "util.h"
#include "vault.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Seeds: the shapes of text cnotes cares about. */
static const char *const SEEDS[] = {
    "---\ntitle: A\ntags: [x, y/z]\naliases:\n  - Alpha\nstatus: active\ndue: 2026-12-01\n"
    "done: true\ncount: 3\n---\n# A\n\nSee [[B]], [[B#Part]], [[B#^blk|alias]] and ![[B#Part]].\n"
    "- [ ] task \xF0\x9F\x93\x85 2026-12-01 [remind:: 09:30] \xF0\x9F\x94\x81 every week\n"
    "- [x] done \xE2\x9C\x85 2026-11-30\n#tag/nested text ^blk\n",
    "# B\n\n## Part\nSome text ^blk\n\n```sh\n$ uptime\n# comment\n[[NotALink]]\n```\n"
    "> quote [[A|the A]]\n1. **bold** *it* `code` ~~gone~~ ==mark==\n[x](A.md) ![[img.png]]\n",
    "---\nbroken: [unclosed\n  - item\n...\nno end\n\t\r\n[[\n]]\n[[|]]\n[[#]]\n[[#^]]\n"
    "![[]]\n#\n##\n- [\n- [ ]\n\xF0\x9F\x93\x85\n\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E [[\xE6\x97\xA5]]\n",
    "~~~\nunclosed fence [[A]]\n````\n``` \n- [ ] \xF0\x9F\x94\x81 every 2 days when done\n"
    "- [ ] [repeat:: every month on the 31st] [due:: 2026-01-31]\n",
    "# M\n[b](B.md) [b2](./B.md#Part) [up](../B.md) [top](/B.md#%5Eblk) [enc](B%20x%zz.md)\n"
    "[ang](<B.md#Part> \"title\") ![](B.md#Part)\n![e](<A.md>)\n[w](https://x.org/B.md) "
    "[a [n] b](B.md) - [x] (done) \\[no](B.md) [r][ref]\n[ref]: B.md\n",
    "---\nhost: admin@10.0.0.5\nuser: ann\nport: 2222\nidentity: ~/.ssh/k\n"
    "jump: gw,ops@b:2200\nlast_connected: 2026-12-01T10:00\n---\n# web01\n",
    /* the inventory's imports */
    "Host web01 web02\n  HostName 10.0.0.5\n  User admin\nHost *.lan\nHost db\n"
    "  ProxyJump gw\n  IdentityFile \"~/k k\"\nInclude x\nMatch all\n",
    "\xEF\xBB\xBF" "name,ip,model,warranty,tags,folder,protocol\n\"a, \"\"b\"\"\",10.0.0.1,\"x\ny\","
    "05/01/2027,\"core net\",hq/sub,ssh\n,1.2.3.4,,2027-02-30,,../up,rlogin\n",
    "[web]\nweb[01:03].lab ansible_user=d role=\"a b\"\n[r:vars]\nx=1\n[r]\n"
    "r[a:c] ansible_host=1.1.1.1 ansible_network_os=cisco.ios.ios\n",
    "<nmaprun><host><status state=\"up\"/><address addr=\"10.0.0.9\" addrtype=\"ipv4\"/>"
    "<hostnames><hostname name=\"n&amp;s.lan\"/></hostnames><ports><port protocol=\"tcp\" "
    "portid=\"5901\"><state state=\"open\"/></port></ports></host></nmaprun>",
    "Building configuration...\r\nCurrent configuration : 12 bytes\r\n!\r\nhostname r1\r\n"
    "interface Gi1\r\n ip address 10.0.0.1 255.0.0.0\r\nend\r\n\r\nr1#",
    "10.20.1.5 255.255.252.0", "2001:db8::1/48 64", "192.168.1.0/31", "0.0.0.0/0 /32",
    "| Key | Does |\n|---|:-:|\n| `j` | move \\| go |\n| [[A\\|b]] | a long cell that wraps |\n\n"
    "a | b\n--: | :--\n\xE6\x97\xA5\xE6\x9C\xAC | x\n```\n|a|b|\n|-|-|\n```\n",
    "# Day\n\n## Log\n- 2026-12-03 09:14 (20 min) one\n- 14:02 two\n* (1 h 30 min) x\n\n## Next\n"
    "Hi {{user}}, {{ ticket }} {{date}} {{time:HH}} {{title}}\n",
    "notAfter=Mar  5 12:00:00 2027 GMT\nsubject=CN = a\nissuer=CN = b\n"
    "-----BEGIN CERTIFICATE-----\nAA\n-----END CERTIFICATE-----\n",
    "---\ntitle: LVM\nsection: Storage\nhost: infra\nlab: s1\n---\n# LVM\n\nIntro.\n\n## Make it\n"
    "Run `pvcreate`.\n\n```check\npvs /dev/vdb\n```\n\n```solution host=server\npvcreate\n```\n"
    "\n## Reboot\nNow.\n\n~~~~check rebooted\nfindmnt /d\n~~~~\n```sh\nls\n```\n",
    "Intro\n```setup host=infra\nmkdir /x\n```\n## A\nB\n```check\ntrue\n```\n",
    "---\nexam: X\ncount: 2\nminutes: 5\nreboot: server\n---\nIntro\n## Q1\n```nginx\nlisten 80;\n```\n- [ ] a\n- [x] b\n> why\n"
    "## T\n```check host=infra\ntrue\n```\n```solution\ntrue\n```\n",
    "## Here\nA `local` one.\n````check local\ntest -e x\n```\n````\n```solution local\ntouch x\n```\n",
    /* (what security tools write, and cnotes's own parts for findings) */
    "{\"template-id\":\"a-b\",\"info\":{\"name\":\"N <x>\",\"severity\":\"high\",\"description\":\"d\\n\\n# e\",\"reference\":[\"https://a/b\"],"
    "\"classification\":{\"cve-id\":[\"CVE-2026-1\"],\"cvss-metrics\":\"CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H\"}},"
    "\"host\":\"https://u:p@h:443/x\",\"matched-at\":\"h:443\",\"timestamp\":\"2026-12-24T14:05:11.1-05:00\"}\n",
    "<NessusClientData_v2><Report><ReportHost name=\"h\"><HostProperties><tag name=\"host-ip\">10.0.0.5</tag><tag name=\"HOST_END\">"
    "Thu Dec 24 14:05:11 2026</tag></HostProperties><ReportItem port=\"22\" protocol=\"tcp\" severity=\"3\" pluginID=\"1\" "
    "pluginName=\"it's &lt; 1\"><description>a\nb\n\n  - c</description><cve>CVE-2026-1</cve><plugin_output>x: 1</plugin_output>"
    "</ReportItem></ReportHost></Report></NessusClientData_v2>",
    "<issues exportTime=\"Thu Dec 24 14:05:11 EST 2026\"><issue><type>1</type><name><![CDATA[N]]></name><host ip=\"10.0.0.5\">https://h</host>"
    "<path><![CDATA[/a?b]]></path><severity>High</severity><issueBackground><![CDATA[<p>a <b>b</b></p><ul><li>c</ul>]]></issueBackground>"
    "<references><![CDATA[<a href=\"https://r/\">R</a>]]></references><issueDetail>d</issueDetail></issue></issues>",
    "[{\"ip\":\"h/10.0.0.5\",\"port\":\"443\",\"id\":\"cipherlist_x\",\"severity\":\"LOW\",\"finding\":\"offered\",\"vulnerabilities\":"
    "[{\"id\":\"1\",\"url\":\"/\",\"msg\":\"/: a. b\"}]}]",
    "<nmaprun args=\"n\" start=\"1798113600\"><host><status state=\"up\"/><address addr=\"10.0.0.5\" addrtype=\"ipv4\"/><ports><port protocol=\"tcp\" "
    "portid=\"443\"><state state=\"open\"/><script id=\"s\" output=\"&#xa;  VULNERABLE:&#xa;  T&#xa;    State: VULNERABLE&#xa;    IDs:  CVE:CVE-2014-3566"
    "&#xa;    Risk factor: High&#xa;      w&#xa;    References:&#xa;      https://a/b&#xa;\"/></port></ports></host></nmaprun>",
    "Checked 2026-12-24 10:00: x\n\n- [ ] T (`firewall`, high)\n  - Found: a | b\n  - Fix: `c`\n- [x] U (`clock`, medium): fixed 2026-12-24\n"
    "- Accepted here, so not to be fixed: `audit`.\n- Not known: `logs-kept`.\n",
    "| Port | State | Service | Version | Reason | Seen |\n|---|---|---|---|---|---|\n| 23/tcp | open | telnet | x \\| y | syn-ack | 2026-12-24 10:00 |\n"
    "\n## 2026-12-24 10:00 drift\n\n- [ ] new `a`\n\n## 2026-12-24 11:00 evidence collected\n\n- [ ] b\n",
    "---\nfinding: F-001\nseverity: high\ncvss: CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N\nstatus: open\nkeys: [a/b, c/d]\n---\n# T\n\n"
    "## What it is\n\nw\n\n<!-- cnotes:where -->\n## Where\n\n| Host | Port or address | State | Last seen | What was found |\n|---|---|---|---|---|\n"
    "| [[l/web01\\|web01]] | `443` | fixed 2026-12-24 10:00 | 2026-12-23 10:00 | x |\n\nFrom:\n\n- `f`, SHA-256 `1`\n<!-- /cnotes:where -->\n\n## How to fix it\n\nf\n",
};
#define NSEEDS (sizeof SEEDS / sizeof SEEDS[0])

static const char *const QUERIES[] = {
    "a", "\"quoted text\"", "-not", "#tag", "tag:x", "path:B", "file:A", "line:(task due)",
    "section:Part", "task-todo:task", "[status:active]", "[due:<2027]", "OR", "a OR -b",
    "/re.*x/", "(a b)", "[", "\"", "-", "#", "[count:>2]", "content:\"[[B\"",
};
#define NQ (sizeof QUERIES / sizeof QUERIES[0])

static unsigned long long rng;
static unsigned rnd(unsigned n)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return n ? (unsigned)(rng % n) : 0;
}

/* Interesting fragments to splice in. */
static const char *const BITS[] = {
    "[[", "]]", "#", "^", "|", "\n", "---\n", "```", "~~~", "- [ ] ", "- [x] ", "::", "[",
    "]", "(", ")", "\xF0\x9F\x93\x85 ", "\xF0\x9F\x94\x81 ", "\xE2\x9C\x85", "\xEF\xB8\x8F",
    "\xF0", "\xE2\x80", "\xC3", "\x01", "\x02", "\x03", "\r", "\t", "  - ", ": ", "\"", "'",
    "2026-02-29", "9999-99-99", "every ", "when done", "*", "**", "`", "$ ", "@", "/",
    "../", "%", "{{date}}", "\\", "\033[31m", "\xFF", "\xFE",
    "](", "](B.md)", "](<", ">)", "%20", "%2", ".md", "](../", "](#", "![](", ")", "<",
    "<!--", "-->", "<![CDATA[", "]]>", "&#xa;", "\\n", "<!-- cnotes:where -->", "<!-- /cnotes:where -->", "## ", "| ",
};
#define NBITS (sizeof BITS / sizeof BITS[0])

static void mutate(Buf *b)
{
    int n = 1 + (int)rnd(12);
    for (int k = 0; k < n; k++) {
        size_t at = b->len ? rnd((unsigned)b->len + 1) : 0;
        switch (rnd(5)) {
        case 0:                                 /* splice a fragment */
        case 1: {
            const char *bit = BITS[rnd(NBITS)];
            size_t bl = strlen(bit);
            buf_add(b, bit, bl);                /* grow, then shift */
            memmove(b->s + at + bl, b->s + at, b->len - bl - at);
            memcpy(b->s + at, bit, bl);
            break;
        }
        case 2:                                 /* delete a run */
            if (b->len) {
                size_t len = rnd(16) + 1;
                if (at + len > b->len)
                    len = b->len - at;
                memmove(b->s + at, b->s + at + len, b->len - at - len);
                b->len -= len;
            }
            break;
        case 3:                                 /* flip a byte */
            if (at < b->len && rnd(2))
                b->s[at] = (char)(rnd(255) + 1);
            break;
        default:                                /* copy a run elsewhere */
            if (b->len > 2) {
                size_t from = rnd((unsigned)b->len), len = rnd(32) + 1;
                if (from + len > b->len)
                    len = b->len - from;
                char *tmp = xstrndup(b->s + from, len);
                size_t tl = strlen(tmp);
                buf_add(b, tmp, tl);
                memmove(b->s + at + tl, b->s + at, b->len - tl - at);
                memcpy(b->s + at, tmp, tl);
                free(tmp);
            }
        }
        if (b->len > 1 << 14)                   /* keep them small and quick */
            b->len = 1 << 14;
        b->s[b->len] = '\0';
    }
    for (size_t i = 0; i < b->len; i++)        /* notes are C strings */
        if (!b->s[i])
            b->s[i] = ' ';
}

static void put(const char *dir, const char *name, const char *text)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    if (!f) {
        perror(path);
        exit(2);
    }
    fputs(text, f);
    fclose(f);
}

/* The inventory's parsers on any text: each kind of import, the notes
 * they make, merged into the text; a configuration cleaned; a diff. */
static void run_inventory(const char *t, const char *other)
{
    for (int kind = IMPORT_SSH_CONFIG; kind <= IMPORT_NMAP; kind++) {
        ImportSet s = {0};
        inv_import(kind, t, &s);
        for (size_t i = 0; i < s.len; i++) {
            free(inv_note_text(&s.items[i]));
            int added;
            free(inv_note_merge(t, &s.items[i], &added));
            StrVec ch = {0};                /* --replace: the text after the */
            char *r = inv_note_replace(t, &s.items[i], &ch);   /* frontmatter as it was */
            const char *c1 = !strncmp(t, "---\n", 4) ? strstr(t + 3, "\n---") : NULL;
            const char *c2 = !strncmp(r, "---\n", 4) ? strstr(r + 3, "\n---") : NULL;
            if (!c1 && strcmp(r, t))
                abort();                    /* (no frontmatter: nothing changed) */
            if (c1 && (!c2 || (!ch.len && strcmp(r, t))))
                abort();                    /* (no change named, yet the text changed) */
            free(r);
            sv_free(&ch);
        }
        inv_import_free(&s);
    }
    free(inv_backup_clean(t));
    int a, r;
    free(inv_diff(t, other, "a", "b", 3, &a, &r));
    Buf sc = {0};
    inv_profile_command(t, "ios", &sc);
    buf_free(&sc);
    inv_name_ok(t);
    inv_folder_ok(t);
}

/* Tables laid out at a few widths: each laid-out line fits, the map stays
 * in order, and a text without tables comes back as it was. */
/* A workbook of whatever the text holds: as sheet names, cells of every
 * kind, a formula, a link, a list; the zip must hold together: the
 * directory where the end says, each entry's header where the directory
 * says, its CRC right. */
static uint32_t fz_rd32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void run_xlsx(const char *t)
{
    Xlsx *x = xlsx_new();
    size_t n = strlen(t);
    for (int s = 0; s < 3; s++) {
        char name[64];
        snprintf(name, sizeof name, "%.*s", (int)(n < 40 ? n : 40), t + (n ? rnd((unsigned)n) : 0));
        xlsx_sheet(x, name);
        for (int r = 0; r < 4; r++) {
            xlsx_row(x);
            const char *piece = n ? t + rnd((unsigned)n) : "";
            switch (rnd(6)) {
            case 0: xlsx_text(x, piece, (int)rnd(XS_COUNT)); break;
            case 1: xlsx_date(x, piece, (int)rnd(XS_COUNT)); break;
            case 2: xlsx_number(x, (double)rnd(100000) / 7.0, XS_HOURS); break;
            case 3: xlsx_formula(x, piece, 1, XS_TOTAL); break;
            case 4: xlsx_link(x, piece, piece); break;
            default: xlsx_skip(x); break;
            }
            xlsx_text(x, t, XS_WRAP);
        }
        xlsx_header_row(x);
        xlsx_list(x, (int)rnd(20), 5, t);
    }
    size_t len;
    unsigned char *z = xlsx_bytes(x, &len);
    if (len < 22 || fz_rd32(z + len - 22) != 0x06054b50)
        abort();                            /* (no end to the zip) */
    uint32_t dir = fz_rd32(z + len - 22 + 16);
    if (dir + fz_rd32(z + len - 22 + 12) != len - 22 || fz_rd32(z + dir) != 0x02014b50)
        abort();                            /* (the directory is not where it says) */
    unsigned count = z[len - 22 + 10] | z[len - 22 + 11] << 8;
    const unsigned char *d = z + dir;
    for (unsigned i = 0; i < count; i++) {
        if (fz_rd32(d) != 0x02014b50)
            abort();
        uint32_t crc = fz_rd32(d + 16), size = fz_rd32(d + 20), at = fz_rd32(d + 42);
        unsigned nl = d[28] | d[29] << 8;
        const unsigned char *h = z + at;
        if (fz_rd32(h) != 0x04034b50)
            abort();                        /* (no entry where the directory says) */
        const unsigned char *data = h + 30 + (h[26] | h[27] << 8) + (h[28] | h[29] << 8);
        uint32_t c = 0xFFFFFFFFu;
        for (uint32_t k = 0; k < size; k++) {
            c ^= data[k];
            for (int b2 = 0; b2 < 8; b2++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        if ((c ^ 0xFFFFFFFFu) != crc)
            abort();                        /* (a part's CRC wrong) */
        d += 46 + nl + (d[30] | d[31] << 8) + (d[32] | d[33] << 8);
    }
    free(z);
    xlsx_free(x);
}

/* Databases' parts: any client output parses, and its Markdown table keeps
 * a row to a line; SQL that starts with a DELETE never reads as reading;
 * an import again keeps what is outside its marks. */
static int fuzz_link(void *ctx, const char *target, int md, int embed, char *href, size_t n)
{
    (void)ctx;
    (void)md;
    snprintf(href, n, "p/%s.html", target);  /* (as a hostile site would make it) */
    return embed ? 2 : (target[0] & 1);
}

static void run_spell(const char *t)
{
    Buf b = {0};
    spell_mask(t, &b);
    /* line for line, column for column: each line the same length, '^' in front */
    const char *p = t, *q = b.s ? b.s : "";
    while (*p) {
        size_t n = strcspn(p, "\n"), m = strcspn(q, "\n");
        size_t want = n && p[n - 1] == '\r' ? n - 1 : n;
        if (*q != '^' || m != want + 1)
            abort();
        p += n + (p[n] == '\n');
        q += m + (q[m] == '\n');
    }
    SpellMisses ms = {0};
    spell_parse(t, t, 3, &ms);
    for (size_t i = 0; i < ms.len; i++)
        if (!ms.items[i].word || !ms.items[i].suggest)
            abort();
    spell_free(&ms);
    buf_free(&b);
}

static int course_has_host_for_fuzz(const Course *c, const char *h)
{
    for (size_t i = 0; i < c->hosts.len; i++)
        if (!strcmp(c->hosts.items[i], h))
            return 1;
    return 0;
}

/* A course's lesson (and, every other round, its course.md) from the text:
 * it loads or says why; loaded, what the box shows is within its limits. */
static void run_course(const char *dir, const char *t, const char *other)
{
    char pack[600], sub[700];
    snprintf(pack, sizeof pack, "%s/pack", dir);
    snprintf(sub, sizeof sub, "%s/lessons", pack);
    mkdir(pack, 0700);
    mkdir(sub, 0700);
    put(pack, "course.md", rnd(2) ? other : "---\ncourse: f\ntitle: F\nhosts: [server, infra]\n"
        "ssh_config: lab/c\nreset: sh lab/r\n---\nStart.\n");
    int as_exam = rnd(2);
    char qd[700];
    snprintf(qd, sizeof qd, "%s/questions", pack);
    mkdir(qd, 0700);
    put(pack, "lessons/01.md", as_exam ? "## A\nSay.\n" : t);
    put(pack, "questions/01.md", as_exam ? t : "## Q\n- [x] a\n- [ ] b\n");
    Course c;
    char err[600];
    err[0] = '\0';
    if (course_load(pack, &c, err, sizeof err) != 0) {
        if (!err[0])
            abort();                        /* (a failure says why) */
        return;
    }
    if (!c.nlessons || c.nlessons > COURSE_MAX_LESSONS || !c.name || !c.title ||
        !c.check_shell)
        abort();
    for (size_t i = 0; i < c.nlessons; i++) {
        const CourseLesson *l = &c.lessons[i];
        if (!l->nsteps || l->nsteps > COURSE_MAX_STEPS || strlen(l->intro) > COURSE_MAX_SAY ||
            !l->title || !l->note)
            abort();
        for (size_t k = 0; k < l->nsteps; k++) {
            const CourseStep *s = &l->steps[k];
            if (!*s->say || strlen(s->say) > COURSE_MAX_SAY || strchr(s->say, '\n'))
                abort();
            if ((s->kind == CHECK_REMOTE || s->kind == CHECK_REBOOTED) &&
                (!s->host || !course_has_host_for_fuzz(&c, s->host)))
                abort();
            if (s->kind != CHECK_NONE && !s->check)
                abort();
            if (s->kind == CHECK_LOCAL && s->host)
                abort();
            if (s->check && strlen(s->check) > COURSE_MAX_SCRIPT)
                abort();
            if (s->solution && !s->sol_local && !s->sol_host)
                abort();
        }
        char *rel = course_note_rel(&c, i, "Lessons");
        if (strchr(rel + 8, '/') || strchr(rel + 8, '\\') || rel[8] < '0' || rel[8] > '9')
            abort();                        /* (one folder deep: "NN title", no separator) */
        free(rel);
    }
    for (size_t i = 0; i < c.nexams; i++) {
        const CourseExam *e = &c.exams[i];
        if (!e->nitems || e->nitems > COURSE_MAX_ITEMS || !e->name || e->count < 0 ||
            e->minutes < 0 || e->pass < 0 || e->pass > 100)
            abort();
        size_t tasks = 0;
        for (size_t k = 0; k < e->nitems; k++) {
            const CourseItem *it = &e->items[k];
            if (!it->text)
                abort();
            if (it->kind == ITEM_CHOICE) {
                if (it->options.len < 2 || it->options.len > COURSE_MAX_OPTIONS || !it->correct ||
                    it->correct >> it->options.len || it->check)
                    abort();
            } else {
                tasks++;
                if (!it->check || it->options.len || (!it->local && !it->host) ||
                    (it->solution && !it->sol_local && !it->sol_host))
                    abort();
            }
        }
        if (tasks != e->ntasks || (e->reboot && !tasks))
            abort();
    }
    char *tt = course_trust_text(&c);
    free(tt);
    course_free(&c);
}

/* print's layout: nothing from the note's control bytes on paper, and no
 * line wider than the page but a word or a code line broken at its edge */
static void run_print(const char *t)
{
    Buf b = {0};
    PrintOpts po = { 40, 0, 0 };
    printout("Title\x1b[2J", t, 0, &po, &b);
    for (size_t i = 0; i < b.len; i++) {
        unsigned char c = (unsigned char)b.s[i];
        if ((c < 0x20 && c != '\n') || c == 0x7f)
            abort();
    }
    buf_free(&b);
    po.from = 2;
    po.to = 4;
    printout(NULL, t, 0, &po, &b);
    buf_free(&b);
}

static void run_publish(const char *t)
{
    Buf b = {0};
    pub_render(t, 0, fuzz_link, NULL, &b);
    const char *h = b.s ? b.s : "";
    /* what came from the text is escaped: no tag but the renderer's own */
    static const char *const ok[] = { "<p>", "</p>", "<br>", "<h", "</h", "<ul>", "</ul>",
        "<ol>", "</ol>", "<li", "</li>", "<input ", "<pre>", "</pre>", "<code", "</code>",
        "<a ", "</a>", "<span ", "</span>", "<strong>", "</strong>", "<em>", "</em>",
        "<del>", "</del>", "<mark>", "</mark>", "<img ", "<table>", "</table>", "<thead>",
        "</thead>", "<tbody>", "</tbody>", "<tr>", "</tr>", "<th>", "</th>", "<td>", "</td>",
        "<blockquote>", "</blockquote>", "<div ", "</div>", "<hr>", NULL };
    for (const char *p = strchr(h, '<'); p; p = strchr(p + 1, '<')) {
        int known = 0;
        for (size_t k = 0; ok[k] && !known; k++)
            known = !strncmp(p, ok[k], strlen(ok[k]));
        if (!known)
            abort();
    }
    if (strstr(h, "href=\"javascript") || strstr(h, "src=\"javascript") ||
        strstr(h, "href=\"data:") || strstr(h, "<script"))
        abort();
    buf_free(&b);
}

static void run_secrets(const char *t)
{
    static const char *const kinds[] = { "pass:", "keepassxc:", "bw:", "op:", "secret-tool:", "" };
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        Buf r = {0};
        buf_adds(&r, kinds[k]);
        buf_adds(&r, t);
        StrVec v = {0};
        char err[200];
        if (secret_argv(r.s, "/k.kdbx", &v, err, sizeof err) == 0) {
            for (size_t i = 1; i < v.len; i++)
                if (v.items[i][0] == '-' && strcmp(v.items[i], "-s") && strcmp(v.items[i], "-a"))
                    abort();                /* (a value taken for an option) */
            for (size_t i = 0; i < v.len; i++)
                for (const char *p = v.items[i]; *p; p++)
                    if ((unsigned char)*p < 0x20)
                        abort();
        } else if (v.len) {
            abort();                        /* (refused, with words left behind) */
        }
        sv_free(&v);
        buf_free(&r);
    }
    char pw[64];
    if (secret_first_line(t, strlen(t), pw, sizeof pw) == 0 && (strchr(pw, '\n') || !pw[0]))
        abort();
    secret_prompt_is_password(t);
}

static void run_dbs(const char *t)
{
    for (int fmt = DBF_CSV; fmt <= DBF_MSSQL; fmt++) {
        StrVec *rows;
        size_t n = db_parse(fmt, t, &rows);
        Buf md = {0};
        db_markdown(&md, rows, n, 50);
        for (const char *p = md.s ? md.s : ""; *p; ) {
            if (*p != '|' && *p != '\n' && *p != '(')
                abort();                    /* (a cell broke its row) */
            p += strcspn(p, "\n");
            p += *p == '\n';
        }
        buf_free(&md);
        db_rows_free(rows, n);
    }
    char verb[40];
    db_sql_reads(t, verb, sizeof verb);
    Buf q = {0};
    buf_adds(&q, "delete from x; ");
    buf_adds(&q, t);
    if (db_sql_reads(q.s, verb, sizeof verb))
        abort();                            /* (a DELETE read as reading) */
    buf_free(&q);
    q.len = 0;
    buf_adds(&q, "select 1; ");
    buf_adds(&q, t);
    buf_adds(&q, "\n; drop table x");
    int r = db_sql_reads(q.s, verb, sizeof verb);
    (void)r;
    buf_free(&q);
    char *m = db_table_merge(t, DB_MARK_START "\nX\n" DB_MARK_END "\n");
    if (!strstr(m, DB_MARK_START "\nX\n" DB_MARK_END))
        abort();                            /* (the new block not there) */
    free(m);
    NewSession ns;
    char err[300];
    hosts_parse_new(t, &ns, err, sizeof err);
}

static void run_tables(const char *t)
{
    static const int widths[] = { 1, 7, 13, 24, 40, 80, 200 };
    if (strchr(t, MDT_ROW) || strchr(t, MDT_HEAD))
        return;                             /* (the marks themselves: not ours to judge) */
    for (size_t wi = 0; wi < sizeof widths / sizeof widths[0]; wi++) {
        Buf d = {0};
        IdxVec m = {0};
        buf_add(&d, "", 0);
        for (const char *p = t; ; ) {
            iv_push(&m, (size_t)(p - t));
            iv_push(&m, d.len);
            const char *e = strchr(p, '\n');
            if (!e) {
                buf_adds(&d, p);
                break;
            }
            buf_add(&d, p, (size_t)(e - p + 1));
            p = e + 1;
        }
        char *before = xstrdup(d.s);
        mdtable_layout(&d, &m, widths[wi]);
        int laid = 0;
        for (const char *p = d.s; *p; ) {
            const char *e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            if (*p == MDT_ROW || *p == MDT_HEAD) {
                laid = 1;
                if (mdt_cells(p + 1, n - 1) > widths[wi])
                    abort();                /* (a laid-out line wider than the preview) */
            }
            if (!e)
                break;
            p = e + 1;
        }
        if (!laid && strcmp(before, d.s))
            abort();                        /* (no table, yet the text changed) */
        for (size_t k = 2; k + 1 < m.len; k += 2)
            if (m.items[k] <= m.items[k - 2] || m.items[k + 1] <= m.items[k - 1] ||
                m.items[k + 1] > d.len)
                abort();                    /* (the map out of order) */
        free(before);
        buf_free(&d);
        iv_free(&m);
    }
}

/* The work log, snippets and certificate parsing on any text. */
static void run_worklog(const char *t)
{
    char *x = wl_add_line(t, "- 09:00 fuzz");
    WlEntries e = {0};
    wl_entries(x, &e);
    int found = 0;
    for (size_t i = 0; i < e.len; i++)
        found |= !strcmp(e.items[i].text, "fuzz");
    if (!found)
        abort();                            /* (the line added is not read back) */
    wl_entries_free(&e);
    free(x);
    wl_entries(t, &e);
    wl_entries_free(&e);
    char w[64];
    snprintf(w, sizeof w, "%.20s", t);
    wl_duration(w);
    wl_ticket_id_ok(w);
    StrVec b = {0}, names = {0}, values = {0}, missing = {0};
    snip_blanks(t, &b);
    for (size_t i = 0; i < b.len && i < 3; i++) {
        sv_push(&names, xstrdup(b.items[i]));
        sv_push(&values, xstrdup("{{v}}"));
    }
    Settings set;
    memset(&set, 0, sizeof set);
    snprintf(set.date_format, sizeof set.date_format, "YYYY-MM-DD");
    snprintf(set.time_format, sizeof set.time_format, "HH:mm");
    free(snip_fill(t, &names, &values, "T", 0, &set, &missing));
    sv_free(&b);
    sv_free(&names);
    sv_free(&values);
    sv_free(&missing);
    long long end;
    char sub[100], iss[100];
    inv_cert_parse(t, &end, sub, sizeof sub, iss, sizeof iss);
    free(inv_cert_pem(t));
}

/* The subnet calculator on the first words of any text. */
/* Hiding secrets: any text, the length it says, and a device's secret
 * after its keyword never kept. */
static void run_redact(const char *t)
{
    static Redactor rd;
    static int ready;
    char err[200];
    if (!ready && redactor_init(&rd, 1, NULL, err, sizeof err) == 0)
        ready = 1;
    if (!ready)
        return;
    size_t ol;
    char *r = redact(&rd, t, strlen(t), &ol);
    if (ol != strlen(r))
        abort();                            /* (its length is not what it says) */
    free(r);
    rd.in_key = 0;                          /* (a key block left open by the text) */
    char word[40];
    size_t k = 0;
    for (const char *p = t; *p && k < sizeof word - 1; p++)
        if ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9'))
            word[k++] = *p;
    word[k] = '\0';
    if (k < 4)
        return;
    static const char *const lines[] = { "snmp-server community %s RO", " password 7 %s",
                                         "enable secret 5 %s", "tacacs-server key %s" };
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++) {
        char line[120], want[120];
        snprintf(line, sizeof line, lines[i], word);
        snprintf(want, sizeof want, lines[i], "[redacted]");
        r = redact(&rd, line, strlen(line), &ol);
        if (strcmp(r, want))
            abort();                        /* (a device's secret kept) */
        free(r);
    }
}

static void run_netcalc(const char *t)
{
    char w1[160], w2[160];
    w1[0] = w2[0] = '\0';
    sscanf(t, "%159s %159s", w1, w2);
    const char *words[] = { w1, "10.1.2.3/7", "fe80::1%x/10", "1.2.3.4/255.255.0.0",
                            "::ffff:1.2.3.4/100" };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        for (int m = 0; m < 2; m++) {
            NetRange r;
            char err[300];
            if (net_parse(words[i], m ? w2 : NULL, &r, err, sizeof err) != 0)
                continue;
            Buf b = {0};
            net_report(&r, &b);
            net_report_json(&r, &b);
            buf_free(&b);
            net_kind(&r);
            StrVec v = {0};
            size_t total;
            net_split(&r, r.prefix + 1 + (int)rnd(8), 40, &v, &total, err, sizeof err);
            sv_free(&v);
        }
    }
    int p;
    net_is_mask(w1, &p);
}

/* Is ".." one of the parts of a/b/c? ("a..b" is a name like any other.) */
static int dotdot_part(const char *path)
{
    for (const char *p = path; *p; ) {
        size_t l = strcspn(p, "/");
        if (l == 2 && p[0] == '.' && p[1] == '.')
            return 1;
        p += l + (p[l] == '/');
    }
    return 0;
}

/* Help: an example into a mutated note, and the note as an example; the
 * lines said to hold it are lines of the result. */
static void run_help(const char *t)
{
    free(help_expand(t, 0));
    char q[24];
    snprintf(q, sizeof q, "%.23s", t);
    help_find(q);
    for (int c = 0; c < HELP_NCARDS; c++)
        help_count(&HELP_CARDS[c], q);
    static int k;
    const HelpCard *c = &HELP_CARDS[k++ % HELP_NCARDS];
    for (int i = 0; i < c->n; i++) {
        if (c->ex[i].kind != HX_NOTE)
            continue;
        const char *pair[2][2] = { { t, c->ex[i].text }, { c->ex[i].text, t } };
        for (int w = 0; w < 2; w++) {
            size_t first = 0, last = 0;
            char why[200];
            char *r = help_insert(pair[w][0], pair[w][1], &first, &last, why, sizeof why);
            if (r) {
                size_t lines = 1;
                for (const char *p = r; *p; p++)
                    lines += *p == '\n' && p[1];
                if (first < 1 || last < first || last > lines) {
                    fprintf(stderr, "help_insert: lines %zu-%zu of %zu\n", first, last, lines);
                    abort();
                }
                free(r);
            }
        }
    }
}

/* Attachments: a picture's header, pasted names, base64, a name made safe,
 * the attachment folder from a setting. */
static void run_attach(const char *t)
{
    char kind[16], name[300], folder[600];
    int w, h;
    attach_image_mem((const unsigned char *)t, strlen(t), kind, sizeof kind, &w, &h);
    if (w < 0 || h < 0)
        abort();
    StrVec files = {0};
    attach_pasted_paths(t, &files);
    sv_free(&files);
    Buf b = {0};
    attach_base64(t, &b);
    buf_free(&b);
    attach_clean_name(t, name, sizeof name);
    if (!name[0] || strpbrk(name, "[]#^|\\/"))
        abort();
    Settings st;
    memset(&st, 0, sizeof st);
    snprintf(st.attachment_folder, sizeof st.attachment_folder, "%.200s", t);
    attach_folder(&st, t, folder, sizeof folder);
    size_t fl = strlen(folder);
    if (fl && (folder[0] == '/' || folder[fl - 1] == '/'))
        abort();
}

static int fz_have(const char *p) { return p[0] != 'm'; }    /* (no mtr: traceroute) */

/* The network tools: a capture's summary of any text (the counts add up,
 * no more first lines than asked); each check's lines from words of it
 * (a line only when the words were allowed, never starting with '-'). */
static void run_net(const char *t)
{
    Buf sum = {0}, head = {0};
    long n = -1;
    capture_summary(t, 3, &sum, &head, &n);
    size_t lines = 0;
    for (const char *p = head.s ? head.s : ""; *p; p++)
        lines += *p == '\n';
    if (n < 0 || lines > 3 || !sum.s)
        abort();
    buf_free(&sum);
    buf_free(&head);
    StrVec words = {0};
    char *copy = xstrdup(t);
    for (char *w = strtok(copy, " \n"); w && words.len < 6; w = strtok(NULL, " \n"))
        sv_push(&words, xstrdup(w));
    free(copy);
    for (int k = 0; k < NT_COUNT; k++) {
        StrVec out = {0};
        char err[300];
        if (nettool_lines(k, &words, "/x/cnotes", fz_have, &out, err, sizeof err) == 0 &&
            (out.len != 1 || out.items[0][0] == '-' || !words.len || words.items[0][0] == '-'))
            abort();
        if (out.len == 0 && !err[0])
            abort();
        sv_free(&out);
    }
    StrVec a = {0};
    char err[300];
    if (capture_args(words.len ? words.items[0] : "", t, 5, &a, err, sizeof err) == 0 &&
        (a.len < 7 || (words.len && words.items[0][0] == '-') || t[0] == '-'))
        abort();
    sv_free(&a);
    sv_free(&words);
}

/* nmap's XML: the text inside a run, as itself and spliced into a real
 * host; every host into a view and diffed; nothing read may carry a control
 * character other than newline and tab. */
static int clean_text(const char *s)
{
    for (; s && *s; s++)
        if ((unsigned char)*s < 0x20 && *s != '\n' && *s != '\t')
            return 0;
    return 1;
}

static void run_nmap(const char *t)
{
    static const char *const frames[] = {
        "<nmaprun args=\"%s\" start=\"5\"><scaninfo protocol=\"tcp\" services=\"%s\"/>"
        "<host><status state=\"up\"/><address addr=\"10.0.0.1\" addrtype=\"ipv4\"/><ports>"
        "<port protocol=\"tcp\" portid=\"22\"><state state=\"open\" reason=\"%s\"/>"
        "<service name=\"ssh\" product=\"%s\"><cpe>%s</cpe></service>"
        "<script id=\"x\" output=\"%s\"/></port></ports></host></nmaprun>",
        "<nmaprun>%s<host>%s<port protocol=\"udp\" portid=\"%s\">%s</port>%s</host>%s",
    };
    for (size_t f = 0; f < sizeof frames / sizeof frames[0]; f++) {
        Buf b = {0};
        size_t cut = strlen(t) / 6 + 1;
        char part[6][200];
        for (int k = 0; k < 6; k++)
            snprintf(part[k], sizeof part[k], "%.*s", (int)(cut < 199 ? cut : 199),
                     t + (strlen(t) > (size_t)k * cut ? (size_t)k * cut : strlen(t)));
        char *x = xmalloc(4096);
        snprintf(x, 4096, frames[f], part[0], part[1], part[2], part[3], part[4], part[5]);
        buf_adds(&b, x);
        free(x);
        for (int whole = 0; whole < 3; whole++) {
            const char *in = whole == 0 ? b.s : whole == 1 ? t : b.s;
            size_t n = whole == 2 ? b.len / 2 : strlen(in);    /* and cut in the middle */
            NmRun r;
            char err[200];
            if (nm_parse(in, n, &r, err, sizeof err) != 0)
                continue;
            if (!clean_text(r.args))
                abort();
            NmView v = {0}, before = {0};
            for (size_t i = 0; i < r.nhosts; i++) {
                const NmHost *h = &r.hosts[i];
                if (!clean_text(h->vendor) || !clean_text(h->state))
                    abort();
                for (size_t p = 0; p < h->nports; p++) {
                    const NmPort *pt = &h->ports[p];
                    if (!clean_text(pt->product) || !clean_text(pt->name))
                        abort();
                    for (size_t k = 0; k < pt->scripts.len; k++)
                        if (!clean_text(pt->scripts.items[k].output))
                            abort();
                }
                nm_view_apply(&v, &r, h);
                StrVec ch = {0}, op = {0};
                nm_view_diff(&before, &v, &ch, &op);
                if (op.len > ch.len)
                    abort();
                sv_free(&ch);
                sv_free(&op);
                nm_view_apply(&before, &r, h);
                Buf o = {0};
                nm_view_open(&v, &o);
                nm_view_open_spec(&v, &o);
                buf_free(&o);
                char ver[300];
                for (size_t p = 0; p < h->nports; p++)
                    nm_version(&h->ports[p], ver, sizeof ver);
                nm_scanned(&r, "tcp", 22);
            }
            nm_view_free(&v);
            nm_view_free(&before);
            nm_free(&r);
        }
        buf_free(&b);
    }
    nm_in_list(t, 80);
}

/* cnotes ir on what a hostile machine may send: any bytes, as every piece. */
static void run_ir(const char *t)
{
    IrParts p = {0};
    StrVec v = {0};
    Buf b = {0};
    ir_parse(t, strlen(t), "T", &p);
    ir_parts_free(&p);
    for (size_t i = 0; IR_PIECES[i].name; i++) {
        buf_adds(&b, "\nT begin ");
        buf_adds(&b, IR_PIECES[i].name);
        buf_adds(&b, "\n");
        buf_adds(&b, t);
        if (rnd(4)) {
            buf_adds(&b, "\nT end ");
            buf_adds(&b, IR_PIECES[i].name);
            buf_adds(&b, "\n");
        }
    }
    ir_parse(b.s, b.len, "T", &p);
    ir_triage(&p, 1000000, &v);
    for (size_t i = 0; i < v.len; i++)
        if (strchr(v.items[i], '\n') || strchr(v.items[i], 27))
            abort();                        /* one safe line each */
    sv_free(&v);
    ir_parts_free(&p);
    buf_free(&b);
    char st[24];
    ir_stamp(t, st, sizeof st);
    free(ir_timeline_add(t, "2026-12-22T11:00:00Z", t));
}

/* A baseline from a hostile machine, and from a damaged file: read, written,
 * read again the same, compared; each change one safe line. */
static void run_baseline(const char *t)
{
    IrParts p = {0};
    Buf b = {0};
    for (size_t i = 0; BL_PIECES[i].name; i++) {
        buf_adds(&b, "\nT begin ");
        buf_adds(&b, BL_PIECES[i].name);
        buf_adds(&b, "\n/a\tb\n");
        buf_adds(&b, t);
        buf_adds(&b, rnd(5) ? "\n=ok\n\nT end " : "\n\nT end ");
        buf_adds(&b, BL_PIECES[i].name);
        buf_adds(&b, "\n");
    }
    ir_parse(b.s, b.len, "T", &p);
    Baseline x = {0}, y, z;
    bl_from_parts(&p, &x);
    ir_parts_free(&p);
    b.len = 0;
    bl_write(&x, &b);
    if (bl_read(b.s, &y) != 0 || !bl_same(&x, &y))
        abort();
    b.len = 0;
    buf_adds(&b, "# cnotes baseline 1\n# read: users files packages\nfiles\t/usr/bin/a\t");
    buf_adds(&b, t);
    int have = bl_read(b.s, &z) == 0;
    if (!have)
        abort();
    for (int k = 0; k < 2; k++) {
        BlDrift d;
        memset(&d, 0, sizeof d);
        bl_drift(k ? &z : &x, k ? &x : &z, t, &d);
        for (size_t i = 0; i < d.len; i++)
            if (strchr(d.items[i].text, '\n') || strchr(d.items[i].text, 27))
                abort();
        bl_drift_free(&d);
    }
    StrVec v = {0};
    bl_doubts(&z, &v);
    sv_free(&v);
    bl_fill(&z, &x);
    bl_free(&x);
    bl_free(&y);
    bl_free(&z);
    buf_free(&b);
}

/* The checks on what a hostile machine may say, and a part of a note someone
 * has written in: read, judged, written, read again. */
static void run_harden(const char *t)
{
    static const char *const real[] = { "permitrootlogin\tyes\n", "zone a\tACCEPT\n", "w /a\t\n", "count w\t",
                                        "secret /etc/shadow\t", "warning[]\tA-1|", "tcp 6379\t", "selinux\t",
                                        "there\tyes\nrunning\tyes\nsettings\tread\nciphers\t", "twin " };
    IrParts p = {0};
    Buf b = {0}, part = {0};
    for (size_t i = 0; HD_PIECES[i].name; i++) {
        buf_adds(&b, "\nT begin ");
        buf_adds(&b, HD_PIECES[i].name);
        buf_adds(&b, "\n");
        buf_adds(&b, real[rnd(sizeof real / sizeof real[0])]);
        buf_adds(&b, t);
        buf_adds(&b, rnd(5) ? "\n=ok\n\nT end " : "\n\nT end ");
        buf_adds(&b, HD_PIECES[i].name);
        buf_adds(&b, "\n");
    }
    ir_parse(b.s, b.len, "T", &p);
    HdReport r;
    hd_judge(&p, NULL, &r);
    for (int k = 0; HD_CHECKS[k].id; k++)
        if (r.r[k].what.s && (strchr(r.r[k].what.s, '\n') || strchr(r.r[k].what.s, 27)))
            abort();
    hd_part(&r, t, NULL, "2026-12-22 14:05", &part);
    char *note = hosts_put_part(t, HD_PART, "Hardening", part.s), *in = hosts_get_part(note, HD_PART);
    if (!in)
        abort();
    b.len = 0;
    hd_part(&r, in, NULL, "2026-12-23 14:05", &b);
    free(in);
    free(note);
    hd_free(&r);
    ir_parts_free(&p);
    buf_free(&b);
    buf_free(&part);
}

/* What a hostile machine may say waits, and a file from someone else's vault:
 * judged, written, read back the same, nothing raw in the note. */
static void bad(const char *what, const char *text)
{
    fprintf(stderr, "fuzz: %s:\n%s\n", what, text);
    abort();
}

/* A finding's note made of anything, read back, met again: what a
 * collection writes, the next one leaves as it is. And what a scanner wrote
 * is never one of cnotes's marks in it. */
static void run_findings(const char *t)
{
    CvssScore cs;
    char err[200];
    if (cvss_score(t, &cs, err, sizeof err) == 0 && (cs.score < 0 || cs.score > 100))
        bad("a CVSS score", t);
    char *w = fd_words(t), *l = fd_words_line(t, 60), *h = fd_html_words(t);
    if (strstr(w, "<!--") || strstr(l, "<!--") || strstr(h, "<!--") || strchr(l, '\n'))
        bad("words that are more than words", w);
    free(w);
    free(l);
    free(h);
    FdHost host = { "web01", "[[web01]]" };
    FdFounds f = {0};
    static const char *const T[] = { "nuclei", "nessus", "burp", "nikto", "testssl", "nmap" };
    fd_from_scan(T[rnd(6)], t, strlen(t), "2026-12-24 10:00", "`f`, SHA-256 `1`", &f);
    fd_from_harden(t, &host, &f);
    fd_from_services(t, &host, &f);
    fd_from_looks(t, &host, &f);
    FdFound *own = fd_found(&f, "x/y", t, (int)rnd(FD_LEVELS), "t");
    fd_place(&own->places, t[0] ? "a|b" : "h", t, FD_OPEN, "2026-12-24 10:00", t)->fix = xstrdup("do it");
    fd_place(&own->places, "h2", "", FD_FIXED, "2026-12-24 10:00", "");
    for (size_t i = 0; i < f.len && i < 6; i++) {
        FdFound *x = &f.items[i == 5 ? f.len - 1 : i];
        fd_places_unique(&x->places, fd_key_whole(x->key));
        if (fd_state_of(&x->places, FD_FIXED) != FD_OPEN)
            continue;                       /* (no note is made of what is nowhere) */
        char *file = fd_file_name("F-001", x->title);
        if (strchr(file, '/') || strlen(file) > 120)
            bad("a file's name", file);
        free(file);
        char *note = fd_note("F-001", x, "2026-12-24 14:05");
        for (int round = 0; round < 2; round++) {
            Note n;
            memset(&n, 0, sizeof n);
            n.rel = "findings/F-001 x";
            n.title = "F-001 x";
            n.text = note;
            meta_parse(&n);
            Finding g;
            fd_read(&n, &g);
            if (strcmp(g.id, "F-001") || g.keys.len != 1 || strcmp(g.keys.items[0], x->key))
                bad("a finding read back", note);
            FdChange ch;
            char *next = fd_merge(note, &g, x, &ch);
            if (strcmp(next, note) || ch.added || ch.fixed || ch.back)
                bad("a collection that is not still", next);
            free(next);
            next = fd_set_state(note, &g, NULL, FD_ACCEPTED, t, "2026-12-24 15:00");
            free(next);
            next = fd_section_add(t, "How to fix it", "- x");
            free(next);
            Buf b = {0};
            fd_body(note, n.body_off, 2, &b);
            buf_free(&b);
            fd_free(&g);
            sv_free(&n.tags);
            sv_free(&n.aliases);
            props_free(&n.props);
        }
        free(note);
    }
    fd_founds_free(&f);
    Note n;                                 /* and a note that is anything */
    memset(&n, 0, sizeof n);
    n.rel = "findings/z";
    n.title = "z";
    n.text = (char *)t;
    meta_parse(&n);
    Finding g;
    fd_read(&n, &g);
    char *next = fd_put_places(t, &g.places, NULL, FD_OPEN);
    free(next);
    fd_free(&g);
    sv_free(&n.tags);
    sv_free(&n.aliases);
    props_free(&n.props);
}

static void run_patches(const char *t)
{
    static const char *const real[] = { "there\tyes\nrepos\t1\nadv RHSA-1 a-1-1.x\t", "there\tyes\nage\t9\nsec a\tb\nto a\t",
                                        "is a\t1 a-1-1.src.rpm ", "there\tyes\nrepos\t1\nadv ", "there\tyes\nskipped ", "problem\t",
                                        "there\tyes\ncve ", "kernel\t1\nnewer\t", "there\tyes\nrepos\t1\nto a\t2 x\nany ", "since " };
    IrParts p = {0};
    Buf b = {0}, part = {0}, again = {0};
    const IrPiece *ps = pt_pieces(1);
    for (size_t i = 0; ps[i].name; i++) {
        buf_adds(&b, "\nT begin ");
        buf_adds(&b, ps[i].name);
        buf_adds(&b, "\n");
        buf_adds(&b, real[rnd(sizeof real / sizeof real[0])]);
        buf_adds(&b, t);
        buf_adds(&b, rnd(5) ? "\n=ok\n\nT end " : "\n\nT end ");
        buf_adds(&b, ps[i].name);
        buf_adds(&b, "\n");
    }
    ir_parse(b.s, b.len, "T", &p);
    Patches a, c, d;
    pt_judge(&p, &a);
    pt_part(&a, t, "2026-12-23 14:05", &part);
    if (!strchr(t, 27) && part.s && strchr(part.s, 27))
        abort();
    b.len = 0;
    pt_write(&a, &b);
    if (pt_read(b.s, &c) != 0)
        abort();
    pt_write(&c, &again);
    if (strcmp(b.s, again.s) != 0 || c.len != a.len)
        abort();
    b.len = 0;
    buf_adds(&b, "# cnotes patches 1\ncritical\tx\t");
    buf_adds(&b, t);
    if (pt_read(b.s, &d) != 0)
        abort();
    pt_cmp(&a, &d);
    for (size_t i = 0; i < c.len; i++)
        pt_is_new(&c.items[i], &d);
    pt_keep(&d, &c);
    b.len = 0;
    pt_part(&d, part.s, "2026-12-24 14:05", &b);
    if (strchr(b.s, 27))
        abort();
    pt_free(&a);
    pt_free(&c);
    pt_free(&d);
    ir_parts_free(&p);
    buf_free(&b);
    buf_free(&part);
    buf_free(&again);
}

/* The evidence helpers on random text: a hash never crashes, job fields and
 * the progress line stay in bounds. */
static void run_evidence(const char *t)
{
    char h[65];
    ev_sha256_hex(t, strlen(t), h);
    if (strlen(h) != 64)
        abort();
    char out[64];
    ev_job_field(t, "state", out, sizeof out);
    ev_job_field(t, "pid", out, sizeof out);
    char dur[24];
    ev_duration((long)(rnd(100000)) - 10, dur, sizeof dur);
}

static void run_text(const char *t)
{
    size_t n = strlen(t);
    run_help(t);
    run_attach(t);
    run_net(t);
    run_nmap(t);
    run_evidence(t);
    run_ir(t);
    run_baseline(t);
    run_harden(t);
    run_patches(t);
    run_findings(t);
    JsonValue j;
    if (json_parse(t, &j) == 0) {
        json_object_get(&j, "a");
        json_value_free(&j);
    }
    Rule r;
    if (rule_parse(t, n < 80 ? n : 80, &r) == 0) {
        rule_standalone(&r);
        int d = 20260131;
        for (int k = 0; k < 5 && d; k++)
            d = rule_next(&r, d, 20260131);
        rule_on(&r, 20260229);
    }
    struct tm tm = { .tm_year = 126, .tm_mon = 10, .tm_mday = 30, .tm_hour = 14 };
    char fmt[64];
    snprintf(fmt, sizeof fmt, "%.63s", t);
    free(datefmt_str(fmt, &tm));
    size_t len;
    tasks_parse_time(t, &len);
    StrVec parts = {0};
    props_split(t, 1, &parts);
    sv_free(&parts);
    PropVec pv = {0};
    props_parse(t, t + n, 1, &pv);
    {                                       /* a saved session: never an option */
        Note hn;
        memset(&hn, 0, sizeof hn);
        hn.rel = "hosts/x";
        hn.props = pv;
        HostSession hs;
        char e[300];
        if (hosts_session(&hn, "x", &hs, e, sizeof e) == 0) {
            StrVec av = {0};
            if (hs.proto == PROTO_SSH)
                hosts_session_args(&hs, &av);
            else
                hosts_sftp_args(&hs, &av);
            for (size_t i = 0; i < av.len; i++) {
                int flag = !strcmp(av.items[i], "-p") || !strcmp(av.items[i], "-P") ||
                           !strcmp(av.items[i], "-i") || !strcmp(av.items[i], "-J");
                if (!strcmp(av.items[i], "-X"))
                    continue;
                if (flag)
                    i++;                    /* its value follows */
                else if (av.items[i][0] == '-' || !hosts_target_ok(av.items[i]))
                    abort();                /* the target could be read as an option */
                if (flag && (i >= av.len || av.items[i][0] == '-'))
                    abort();
            }
            sv_free(&av);
            static const char *tools[] = { "telnet", "picocom", "minicom", "screen",
                                           "xfreerdp", "remmina", "vncviewer" };
            for (size_t k = 0; hs.proto != PROTO_SSH && k < sizeof tools / sizeof *tools; k++) {
                StrVec cv = {0};
                if (hosts_session_command(&hs, tools[k], &cv, e, sizeof e) == 0)
                    for (size_t i = 1; i < cv.len; i++) {
                        const char *w = cv.items[i];   /* only cnotes's own flags */
                        if (w[0] == '-' && strcmp(w, "-l") && strcmp(w, "-b") &&
                            strcmp(w, "-D") && strcmp(w, "-c"))
                            abort();
                        if (w[0] == '-')
                            i++;
                        if (i < cv.len && cv.items[i][0] == '-')
                            abort();        /* a value that reads as an option */
                        if (i < cv.len && strpbrk(cv.items[i], " \t\n;$`|&<>'\"\\"))
                            abort();
                    }
                sv_free(&cv);
            }
            char where[700];
            hosts_session_where(&hs, where, sizeof where);
            for (const char *q = where; *q; q++)
                if ((unsigned char)*q < 0x20)
                    abort();                /* (shown on screen and in notes) */
        }
        StrVec urls = {0};                  /* the Links pane's web links */
        links_urls(t, &urls);
        for (size_t i = 0; i < urls.len; i++) {
            const char *u = urls.items[i];
            if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8))
                abort();
            for (const char *q = u; *q; q++)
                if ((unsigned char)*q <= ' ' || *q == 0x7f)
                    abort();                /* (would reach the opener's argv) */
            for (size_t j = 0; j < i; j++)
                if (!strcmp(u, urls.items[j]))
                    abort();
        }
        sv_free(&urls);
        NewSession ns;
        char line[120];
        snprintf(line, sizeof line, "%.100s", t);
        if (hosts_parse_new(line, &ns, e, sizeof e) == 0 &&
            ((ns.proto != PROTO_SERIAL && !hosts_target_ok(ns.target)) ||
             dotdot_part(ns.folder) || ns.folder[0] == '/' || ns.name[0] == '-' ||
             (ns.proto == PROTO_SERIAL && strncmp(ns.device, "/dev/", 5))))
            abort();
    }
    props_get(&pv, "tags");
    props_free(&pv);
    free(links_clean_target(t, n < 200 ? n : 200));
    free(links_url_decode(t, n < 200 ? n : 200));
    for (const char *b = strchr(t, '['); b; b = strchr(b + 1, '[')) {
        LinkSpan sp;
        if (links_md_at(b, t, &sp)) {
            free(links_span_target(&sp));
            free(links_span_anchor(&sp));
        }
    }
    free(links_anchor(t, n < 200 ? n : 200));
    links_is_attachment_name(fmt);
    fuzzy_score(t, fmt);
    char *lo = str_lower(t);
    free(lo);
    str_ifind(t, fmt, &len);

    free(hosts_set_prop(t, "last_connected", "2026-11-30T14:05"));
    free(hosts_add_visit(t, "2026-11-30 14:05", "Log: [[x]]"));
    free(hosts_add_block(t, t));
    for (size_t line = 1; line < 40; line += 3) {
        size_t a, b;
        if (hosts_code_block(t, line, &a, &b) == 0) {
            StrVec c = {0};
            hosts_commands(t, a, b, &c);
            sv_free(&c);
        }
    }
    LogClean lc = {0};
    Buf out = {0};
    for (size_t i = 0; i < n; i += 7)
        logclean_feed(&lc, t + i, n - i < 7 ? n - i : 7, &out);
    logclean_end(&lc, &out);
    buf_free(&out);
}

static void run_vault(const char *dir, const char *q)
{
    Vault v;
    if (vault_load(&v, dir) != 0)
        return;
    links_add_date_links(&v, "daily", "YYYY-MM-DD");
    char pats[128];                         /* excluded files, from the input */
    snprintf(pats, sizeof pats, "Arch\n/%.40s/\n%.40s", q, q);
    vault_exclude(&v, pats);
    vault_fingerprint(dir);
    for (size_t i = 0; i < v.count; i++) {
        Buf b = {0};
        IdxVec map = {0};
        links_expand(&v, i, &b, &map);
        links_map_offset(&map, b.len / 2);
        buf_free(&b);
        iv_free(&map);
        HeadingVec h = {0};
        links_headings(v.notes[i].text, v.notes[i].body_off, &h);
        for (size_t k = 0; k < h.len; k++) {
            size_t at, lo, hi;
            char anchor[300];
            snprintf(anchor, sizeof anchor, "%s%s", h.items[k].level ? "" : "^", h.items[k].text);
            links_find_anchor(v.notes[i].text, v.notes[i].body_off, anchor, &at, &lo, &hi);
        }
        headings_free(&h);
        MentionVec m = {0};
        links_mentions(&v, i, &m);
        mentions_free(&m);
        IdxVec bl = {0};
        links_backlinks(&v, i, &bl);
        iv_free(&bl);
        note_has_tag(&v.notes[i], "x");
        IdxVec hits = {0};
        search_hits(v.notes[i].text, q, &hits);
        iv_free(&hits);
    }
    IdxVec res = {0};
    search_notes(&v, q, &res);
    iv_free(&res);
    search_fuzzy(&v, q, &res);
    iv_free(&res);
    StrVec c = {0};
    size_t start;
    search_complete(&v, q, SEARCH_COMPLETE_QUERY, &c, &start);
    search_common_prefix(&c);
    sv_free(&c);
    search_complete(&v, q, SEARCH_COMPLETE_FOLDER, &c, &start);
    sv_free(&c);
    StrVec terms = {0};
    search_text_terms(q, &terms);
    sv_free(&terms);
    TaskVec tv = {0};
    tasks_collect(&v, "templates", 1, &tv);
    tasks_free(&tv);
    StrVec names = {0};
    IdxVec counts = {0}, kinds = {0};
    vault_props(&v, &names, &counts, &kinds);
    sv_free(&names);
    iv_free(&counts);
    iv_free(&kinds);
    vault_tags(&v, &names, &counts);
    sv_free(&names);
    iv_free(&counts);
    vault_resolve(&v, q);
    for (size_t i = 0; i < v.count; i++) {
        char *shown;
        vault_resolve_link(&v, v.notes[i].rel, q, 1, &shown);
        free(shown);
        vault_resolve_link(&v, v.notes[i].rel, "../x/./B", 1, NULL);
    }
    if (v.count) {                              /* the rewriting paths, without writing */
        RenameReport rep;
        char err[400];
        ops_rename(&v, rnd((unsigned)v.count), "Renamed", 1, &rep, err, sizeof err);
        size_t changed, skipped;
        ops_rename_property(&v, "status", "state", 1, &changed, &skipped, err, sizeof err);
    }
    vault_free(&v);
}

int main(int argc, char **argv)
{
    long rounds = argc > 1 ? atol(argv[1]) : 20000;
    unsigned long long seed = argc > 2 ? strtoull(argv[2], NULL, 10)
                                       : (unsigned long long)time(NULL);
    rng = seed ? seed : 1;
    printf("fuzz: %ld rounds, seed %llu\n", rounds, seed);
    fflush(stdout);
    const char *base = access("/dev/shm", W_OK) == 0 ? "/dev/shm" : getenv("TMPDIR");
    char dir[512], sub[600];
    snprintf(dir, sizeof dir, "%s/cnotes-fuzz-%ld", base ? base : "/tmp", (long)getpid());
    snprintf(sub, sizeof sub, "%s/daily", dir);
    mkdir(dir, 0700);
    mkdir(sub, 0700);
    put(dir, "daily/2026-12-01.md", "# day\n- [ ] x\n");
    for (long r = 0; r < rounds; r++) {
        Buf a = {0}, b = {0};
        buf_adds(&a, SEEDS[rnd(NSEEDS)]);
        buf_adds(&b, SEEDS[rnd(NSEEDS)]);
        mutate(&a);
        if (rnd(2))
            mutate(&b);
        FILE *keep = fopen("fuzz-crash.md", "w");   /* overwritten unless it crashes */
        if (keep) {
            fprintf(keep, "round %ld seed %llu\n=== A.md\n%s\n=== B.md\n%s\n", r, seed, a.s, b.s);
            fclose(keep);
        }
        run_text(a.s);
        run_inventory(a.s, b.s);
        run_netcalc(a.s);
        run_redact(a.s);
        run_xlsx(a.s);
        run_dbs(a.s);
        run_secrets(a.s);
        run_publish(a.s);
        run_print(a.s);
        run_spell(a.s);
        run_tables(a.s);
        run_worklog(a.s);
        run_course(dir, a.s, b.s);
        put(dir, "A.md", a.s);
        put(dir, "B.md", b.s);
        char q[64];
        if (rnd(3)) {
            snprintf(q, sizeof q, "%s", QUERIES[rnd(NQ)]);
        } else {
            size_t from = a.len ? rnd((unsigned)a.len) : 0;
            snprintf(q, sizeof q, "%.20s", a.s + from);
        }
        run_vault(dir, q);
        buf_free(&a);
        buf_free(&b);
        if ((r + 1) % 5000 == 0) {
            printf("  %ld rounds\n", r + 1);
            fflush(stdout);
        }
    }
    remove("fuzz-crash.md");
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0)
        fprintf(stderr, "fuzz: could not remove %s\n", dir);
    printf("fuzz: no problems found\n");
    return 0;
}
