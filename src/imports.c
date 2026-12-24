/*
 * Bringing in the tools a tester runs themselves, each filed by address
 * into the host note (made if there is none), with the raw file kept in the
 * evidence folder and a line in the activity log.
 *
 *   cnotes import masscan|rustscan FILE.xml    (nmap-compatible XML: as nmap)
 *   cnotes import naabu FILE.json              open ports -> the services table
 *   cnotes import nuclei FILE.jsonl            -> "## nuclei" in each host
 *   cnotes import httpx FILE.jsonl             -> "## Web (httpx)"
 *   cnotes import testssl FILE.json            -> "## TLS"
 *   cnotes import nikto FILE.json              -> "## Web (nikto)"
 *   cnotes import ffuf|feroxbuster|gobuster FILE.json  -> "## Content"
 *   cnotes import nessus FILE.nessus           -> "## Findings (Nessus)"
 *   cnotes import burp FILE.xml                -> "## Web (Burp)"
 *
 * Port data goes through nmap's own importer (cnotes import nmap) by being
 * turned into nmap's XML first, so the services table, the diff and the
 * review tasks are the same whatever found the port. Findings and web
 * results are kept as their own section in the host note, between cnotes's
 * markers, so a re-import replaces them and never touches your own notes.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "evidence.h"
#include "hosts.h"
#include "inventory.h"
#include "json.h"
#include "ops.h"
#include "props.h"
#include "xml.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* --- shared ------------------------------------------------------------ */

static char *abspath(const char *root, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

/* The file `given` kept in evidence/<tool>/ (unless it is in the vault
 * already); its vault-relative path into `rel`, its sha into `sha`. */
static int keep_evidence(const Ctx *c, const char *tool, const char *given, char *rel, size_t rn,
                         char *sha)
{
    sha[0] = '\0';
    char *real = realpath(given, NULL);
    if (!real) {
        Buf in = {0};
        buf_adds(&in, c->root);
        buf_adds(&in, "/");
        buf_adds(&in, given);
        real = realpath(in.s, NULL);
        buf_free(&in);
    }
    if (!real) {
        fprintf(stderr, "cnotes: cannot read %s: %s\n", given, strerror(errno));
        return -1;
    }
    ev_sha256_file(real, sha);
    char *vroot = realpath(c->root, NULL);
    size_t vl = vroot ? strlen(vroot) : 0;
    if (vroot && !strncmp(real, vroot, vl) && real[vl] == '/') {
        snprintf(rel, rn, "%s", real + vl + 1);
        free(real);
        free(vroot);
        return 0;
    }
    free(vroot);
    char dir[600];
    ev_dir(c->set, tool, dir, sizeof dir);
    const char *b = strrchr(real, '/');
    b = b ? b + 1 : real;
    for (int k = 1; k < 1000; k++) {
        if (k == 1)
            snprintf(rel, rn, "%s/%s", dir, b);
        else
            snprintf(rel, rn, "%s/%d-%s", dir, k, b);
        char *dst = abspath(c->root, rel);
        struct stat st;
        if (stat(dst, &st) != 0) {
            size_t len;
            char *data = read_file_len(real, &len);
            cn_mkdir_parents(dst);
            int bad = !data || write_file_atomic(dst, data, len) != 0;
            free(data);
            free(dst);
            if (bad) {
                fprintf(stderr, "cnotes: cannot copy %s into %s\n", real, rel);
                free(real);
                return -1;
            }
            break;
        }
        char sha2[65];
        if (ev_sha256_file(dst, sha2) == 0 && !strcmp(sha2, sha)) {    /* already kept */
            free(dst);
            break;
        }
        free(dst);
    }
    free(real);
    return 0;
}

static const char *prop1(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : NULL;
}

/* The host note for `addr`: the one whose host: it is, else one named for
 * it, made if there is none. Its vault-relative path into `rel`; 1 if it
 * was made now. */
static int note_for(const Ctx *c, const Vault *v, const char *addr, char *rel, size_t rn)
{
    const char *folder = c->set->ssh_folder;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, folder))
            continue;
        const char *h = prop1(n, "host");
        if (h) {
            const char *at = strrchr(h, '@');
            if (!strcmp(at ? at + 1 : h, addr)) {
                snprintf(rel, rn, "%s", n->rel);
                return 0;
            }
        }
    }
    char name[256];
    inv_name_of(addr, name, sizeof name);
    for (size_t i = 0; i < v->count; i++)
        if (hosts_is_session(&v->notes[i], folder) && !strcmp(v->notes[i].title, name)) {
            snprintf(rel, rn, "%s", v->notes[i].rel);
            return 0;
        }
    const char *sub = c->folder ? c->folder : "";
    snprintf(rel, rn, "%s%s%s%s%s", folder, folder[0] ? "/" : "", sub, sub[0] ? "/" : "", name);
    return 1;                               /* to be made */
}

/* `text` with the section for `tool` (between its markers) set to `body`,
 * made if missing; a new note gets frontmatter and a title. Caller frees. */
static char *upsert(const char *text, const char *addr, const char *tool, const char *title,
                    const char *body)
{
    if (text && *text)
        return hosts_put_part(text, tool, title, body);
    Buf head = {0};
    buf_adds(&head, "---\nhost: ");
    buf_adds(&head, addr);
    buf_adds(&head, "\ntags: [scanned]\n---\n# ");
    buf_adds(&head, addr);
    char *with = hosts_put_part(head.s, tool, title, body);
    buf_free(&head);
    return with;
}

/* a markdown table cell */
static void cell(Buf *b, const char *s)
{
    for (; s && *s; s++) {
        if (*s == '|')
            buf_adds(b, "\\|");
        else if (*s == '\n' || *s == '\r' || *s == '\t')
            buf_adds(b, " ");
        else if ((unsigned char)*s >= 0x20 || (unsigned char)*s >= 0x80)
            buf_add(b, s, 1);
    }
}

/* Writes each (addr -> body) into its host note's `tool` section. */
typedef struct {
    char addr[64];
    Buf body;
    char title[80];
} HostBody;

typedef struct {
    HostBody *items;
    size_t len, cap;
} HostBodies;

static HostBody *body_for(HostBodies *hb, const char *addr)
{
    for (size_t i = 0; i < hb->len; i++)
        if (!strcmp(hb->items[i].addr, addr))
            return &hb->items[i];
    if (hb->len == hb->cap) {
        hb->cap = hb->cap ? hb->cap * 2 : 16;
        hb->items = xrealloc(hb->items, hb->cap * sizeof *hb->items);
    }
    HostBody *h = &hb->items[hb->len++];
    memset(h, 0, sizeof *h);
    snprintf(h->addr, sizeof h->addr, "%s", addr);
    return h;
}

static int write_bodies(const Ctx *c, const Vault *v, HostBodies *hb, const char *tool)
{
    int made = 0, updated = 0, failed = 0;
    for (size_t i = 0; i < hb->len; i++) {
        char rel[1024];
        int is_new = note_for(c, v, hb->items[i].addr, rel, sizeof rel);
        char *path = ops_note_path(c->root, rel);
        char *text = read_file(path);
        char *done = upsert(text, hb->items[i].addr, tool, hb->items[i].title,
                            hb->items[i].body.s ? hb->items[i].body.s : "");
        if (c->dry) {
            printf("  would %s %s (%s)\n", (is_new || !text) ? "make" : "update", rel, tool);
        } else {
            cn_mkdir_parents(path);
            if (write_file_atomic(path, done, strlen(done)) != 0) {
                fprintf(stderr, "cnotes: cannot write %s\n", path);
                failed++;
            } else if (is_new || !text) {
                printf("  made     %s (%s)\n", rel, tool);
                made++;
            } else {
                printf("  updated  %s (%s)\n", rel, tool);
                updated++;
            }
        }
        free(done);
        free(text);
        free(path);
    }
    if (!c->dry)
        printf("%d made, %d updated\n", made, updated);
    for (size_t i = 0; i < hb->len; i++)
        buf_free(&hb->items[i].body);
    free(hb->items);
    return failed ? 1 : 0;
}

/* --- JSON helpers ------------------------------------------------------ */

static const char *ostr(const JsonValue *o, const char *key)
{
    const JsonValue *v = o && o->type == JSON_OBJECT ? json_object_get(o, key) : NULL;
    return v && (v->type == JSON_STRING || v->type == JSON_NUMBER) ? v->str : NULL;
}

/* Over the lines of a JSONL file: each parsed object to `fn`. */
static int each_jsonl(const char *text, void (*fn)(const JsonValue *, void *), void *ctx)
{
    int any = 0;
    for (const char *p = text; *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > 1) {
            char *line = xstrndup(p, len);
            JsonValue jv;
            if (json_parse(line, &jv) == 0) {
                if (jv.type == JSON_OBJECT) {
                    fn(&jv, ctx);
                    any = 1;
                }
                json_value_free(&jv);
            }
            free(line);
        }
        p = e ? e + 1 : p + len;
    }
    return any;
}

/* --- port scanners: make nmap XML and reuse cnotes import nmap --------- */

typedef struct {
    char ip[64];
    StrVec tports, uports;
} ScanHost;

typedef struct {
    ScanHost *items;
    size_t len, cap;
} ScanHosts;

static ScanHost *scanhost(ScanHosts *s, const char *ip)
{
    for (size_t i = 0; i < s->len; i++)
        if (!strcmp(s->items[i].ip, ip))
            return &s->items[i];
    if (s->len == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->items = xrealloc(s->items, s->cap * sizeof *s->items);
    }
    ScanHost *h = &s->items[s->len++];
    memset(h, 0, sizeof *h);
    snprintf(h->ip, sizeof h->ip, "%s", ip);
    return h;
}

/* Builds nmap XML and imports it (so ports land in the services table). */
static int import_as_nmap(const Ctx *c, const Vault *v, ScanHosts *sh, const char *tool)
{
    Buf xml = {0};
    time_t now = cn_now();
    long start = (long)now;
    buf_adds(&xml, "<?xml version=\"1.0\"?>\n<nmaprun scanner=\"nmap\" args=\"");
    buf_adds(&xml, tool);
    buf_adds(&xml, " (imported)\" start=\"");
    char sb[24];
    snprintf(sb, sizeof sb, "%ld", start);
    buf_adds(&xml, sb);
    buf_adds(&xml, "\" version=\"imported\">\n");
    /* the scanned ranges: every port we list (so none looks "gone") */
    Buf tset = {0}, uset = {0};
    for (size_t i = 0; i < sh->len; i++) {
        for (size_t k = 0; k < sh->items[i].tports.len; k++) {
            buf_adds(&tset, tset.len ? "," : "");
            buf_adds(&tset, sh->items[i].tports.items[k]);
        }
        for (size_t k = 0; k < sh->items[i].uports.len; k++) {
            buf_adds(&uset, uset.len ? "," : "");
            buf_adds(&uset, sh->items[i].uports.items[k]);
        }
    }
    if (tset.len) {
        buf_adds(&xml, "<scaninfo type=\"syn\" protocol=\"tcp\" services=\"");
        buf_adds(&xml, tset.s);
        buf_adds(&xml, "\"/>\n");
    }
    if (uset.len) {
        buf_adds(&xml, "<scaninfo type=\"udp\" protocol=\"udp\" services=\"");
        buf_adds(&xml, uset.s);
        buf_adds(&xml, "\"/>\n");
    }
    buf_free(&tset);
    buf_free(&uset);
    for (size_t i = 0; i < sh->len; i++) {
        ScanHost *h = &sh->items[i];
        buf_adds(&xml, "<host><status state=\"up\" reason=\"user-set\"/><address addr=\"");
        buf_adds(&xml, h->ip);
        buf_adds(&xml, "\" addrtype=\"ipv4\"/><ports>");
        for (int proto = 0; proto < 2; proto++) {
            StrVec *pv = proto ? &h->uports : &h->tports;
            for (size_t k = 0; k < pv->len; k++) {
                buf_adds(&xml, "<port protocol=\"");
                buf_adds(&xml, proto ? "udp" : "tcp");
                buf_adds(&xml, "\" portid=\"");
                buf_adds(&xml, pv->items[k]);
                buf_adds(&xml, "\"><state state=\"open\" reason=\"user-set\"/></port>");
            }
        }
        buf_adds(&xml, "</ports></host>\n");
    }
    buf_adds(&xml, "<runstats><finished time=\"");
    buf_adds(&xml, sb);
    buf_adds(&xml, "\" exit=\"success\"/></runstats></nmaprun>\n");
    char dir[600], rel[1100];
    ev_dir(c->set, tool, dir, sizeof dir);
    long t = (long)now;
    snprintf(rel, sizeof rel, "%s/%s-%ld.xml", dir, tool, t);
    char *path = abspath(c->root, rel);
    cn_mkdir_parents(path);
    int rc = write_file_atomic(path, xml.s, xml.len);
    buf_free(&xml);
    for (size_t i = 0; i < sh->len; i++) {
        sv_free(&sh->items[i].tports);
        sv_free(&sh->items[i].uports);
    }
    free(sh->items);
    if (rc != 0) {
        fprintf(stderr, "cnotes: cannot write %s\n", path);
        free(path);
        return 1;
    }
    char **one = (char *[]){ path };
    rc = cmd_import_nmap(c, v, 1, one);
    free(path);
    return rc;
}

/* naabu -json: {"ip":"1.2.3.4","port":80,"protocol":"tcp"} per line */
static void naabu_line(const JsonValue *o, void *ctx)
{
    ScanHosts *sh = ctx;
    const char *ip = ostr(o, "ip");
    if (!ip)
        ip = ostr(o, "host");
    const char *port = ostr(o, "port");
    if (!ip || !port)
        return;
    const char *proto = ostr(o, "protocol");
    ScanHost *h = scanhost(sh, ip);
    sv_push(proto && !strcmp(proto, "udp") ? &h->uports : &h->tports, xstrdup(port));
}

/* --- nuclei ------------------------------------------------------------ */

static void nuclei_line(const JsonValue *o, void *ctx)
{
    HostBodies *hb = ctx;
    const char *host = ostr(o, "ip");
    if (!host)
        host = ostr(o, "host");
    if (!host)
        return;
    char ipbuf[64];                         /* host may be a URL: take the host part */
    if (strstr(host, "://")) {
        const char *s = strstr(host, "://") + 3;
        snprintf(ipbuf, sizeof ipbuf, "%.*s", (int)strcspn(s, ":/"), s);
        host = ipbuf;
    }
    const JsonValue *info = json_object_get(o, "info");
    const char *sev = info ? ostr(info, "severity") : NULL;
    const char *name = info ? ostr(info, "name") : NULL;
    const char *id = ostr(o, "template-id");
    const char *matched = ostr(o, "matched-at");
    HostBody *b = body_for(hb, host);
    snprintf(b->title, sizeof b->title, "nuclei");
    if (!b->body.len)
        buf_adds(&b->body, "| Severity | Template | Name | Matched |\n|---|---|---|---|\n");
    buf_adds(&b->body, "| ");
    cell(&b->body, sev ? sev : "info");
    buf_adds(&b->body, " | ");
    cell(&b->body, id ? id : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, name ? name : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, matched ? matched : "");
    buf_adds(&b->body, " |\n");
}

/* --- httpx ------------------------------------------------------------- */

static void httpx_line(const JsonValue *o, void *ctx)
{
    HostBodies *hb = ctx;
    const char *host = ostr(o, "host");
    if (!host)
        host = ostr(o, "input");
    if (!host)
        return;
    char ipbuf[64];
    if (host && strstr(host, "://")) {
        const char *s = strstr(host, "://") + 3;
        snprintf(ipbuf, sizeof ipbuf, "%.*s", (int)strcspn(s, ":/"), s);
        host = ipbuf;
    }
    const char *url = ostr(o, "url");
    const char *status = ostr(o, "status_code");
    const char *title = ostr(o, "title");
    const char *server = ostr(o, "webserver");
    Buf tech = {0};
    const JsonValue *t = json_object_get(o, "tech");
    for (size_t i = 0; t && t->type == JSON_ARRAY && i < t->len; i++)
        if (t->items[i].type == JSON_STRING) {
            buf_adds(&tech, tech.len ? ", " : "");
            buf_adds(&tech, t->items[i].str);
        }
    HostBody *b = body_for(hb, host);
    snprintf(b->title, sizeof b->title, "Web (httpx)");
    if (!b->body.len)
        buf_adds(&b->body, "| URL | Status | Title | Server | Tech |\n|---|---|---|---|---|\n");
    buf_adds(&b->body, "| ");
    cell(&b->body, url ? url : host);
    buf_adds(&b->body, " | ");
    cell(&b->body, status ? status : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, title ? title : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, server ? server : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, tech.s ? tech.s : "");
    buf_adds(&b->body, " |\n");
    buf_free(&tech);
}

/* --- ffuf / feroxbuster / gobuster (JSON) ------------------------------ */

static void content_row(HostBodies *hb, const char *host, const char *path, const char *status,
                        const char *size)
{
    char ipbuf[64];
    if (host && strstr(host, "://")) {
        const char *s = strstr(host, "://") + 3;
        snprintf(ipbuf, sizeof ipbuf, "%.*s", (int)strcspn(s, ":/"), s);
        host = ipbuf;
    }
    HostBody *b = body_for(hb, host && *host ? host : "unknown");
    snprintf(b->title, sizeof b->title, "Content");
    if (!b->body.len)
        buf_adds(&b->body, "| Path | Status | Size |\n|---|---|---|\n");
    buf_adds(&b->body, "| ");
    cell(&b->body, path ? path : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, status ? status : "");
    buf_adds(&b->body, " | ");
    cell(&b->body, size ? size : "");
    buf_adds(&b->body, " |\n");
}

static int import_ffuf(const Ctx *c, const Vault *v, const char *text, const char *tool)
{
    HostBodies hb = {0};
    JsonValue root;
    int any = 0;
    if (json_parse(text, &root) == 0) {
        /* ffuf: {"results":[{"url","status","length",...}]} */
        const JsonValue *res = root.type == JSON_OBJECT ? json_object_get(&root, "results") : NULL;
        if (res && res->type == JSON_ARRAY) {
            for (size_t i = 0; i < res->len; i++) {
                const JsonValue *r = &res->items[i];
                content_row(&hb, ostr(r, "host") ? ostr(r, "host") : ostr(r, "url"),
                            ostr(r, "url") ? ostr(r, "url") : ostr(r, "input"),
                            ostr(r, "status"), ostr(r, "length"));
                any = 1;
            }
        }
        json_value_free(&root);
    }
    if (!any) {     /* feroxbuster/gobuster: JSON lines */
        /* line-delimited json */
        for (const char *p = text; *p; ) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            if (len > 1) {
                char *line = xstrndup(p, len);
                JsonValue jv;
                if (json_parse(line, &jv) == 0) {
                    const char *type = jv.type == JSON_OBJECT ? ostr(&jv, "type") : "skip";
                    if (!type || strcmp(type, "response") == 0)
                        content_row(&hb, ostr(&jv, "host") ? ostr(&jv, "host") : ostr(&jv, "url"),
                                    ostr(&jv, "path") ? ostr(&jv, "path") : ostr(&jv, "url"),
                                    ostr(&jv, "status") ? ostr(&jv, "status") : ostr(&jv, "status_code"),
                                    ostr(&jv, "length") ? ostr(&jv, "length") : ostr(&jv, "content_length"));
                    json_value_free(&jv);
                }
                free(line);
            }
            p = e ? e + 1 : p + len;
        }
    }
    if (!hb.len) {
        fprintf(stderr, "cnotes: nothing to import from the %s file\n", tool);
        free(hb.items);
        return 1;
    }
    return write_bodies(c, v, &hb, "content");
}

/* --- testssl (JSON array) ---------------------------------------------- */

static int import_testssl(const Ctx *c, const Vault *v, const char *text)
{
    HostBodies hb = {0};
    JsonValue root;
    if (json_parse(text, &root) != 0) {
        fprintf(stderr, "cnotes: the testssl file is not JSON (testssl.sh --jsonfile)\n");
        return 1;
    }
    const JsonValue *arr = &root;
    const JsonValue *scan = root.type == JSON_OBJECT ? json_object_get(&root, "scanResult") : NULL;
    if (scan && scan->type == JSON_ARRAY)
        arr = scan;
    if (arr->type == JSON_ARRAY) {
        for (size_t i = 0; i < arr->len; i++) {
            const JsonValue *r = &arr->items[i];
            const char *ip = ostr(r, "ip");
            const char *id = ostr(r, "id");
            const char *sev = ostr(r, "severity");
            const char *fx = ostr(r, "finding");
            if (!ip)
                continue;
            char ipbuf[64];                 /* testssl ip is "host/1.2.3.4" */
            const char *slash = strrchr(ip, '/');
            if (slash) {
                snprintf(ipbuf, sizeof ipbuf, "%s", slash + 1);
                ip = ipbuf;
            }
            if (sev && (!strcmp(sev, "OK") || !strcmp(sev, "INFO")))
                continue;                   /* keep the problems */
            HostBody *b = body_for(&hb, ip);
            snprintf(b->title, sizeof b->title, "TLS (testssl)");
            if (!b->body.len)
                buf_adds(&b->body, "| Severity | ID | Finding |\n|---|---|---|\n");
            buf_adds(&b->body, "| ");
            cell(&b->body, sev ? sev : "");
            buf_adds(&b->body, " | ");
            cell(&b->body, id ? id : "");
            buf_adds(&b->body, " | ");
            cell(&b->body, fx ? fx : "");
            buf_adds(&b->body, " |\n");
        }
    }
    json_value_free(&root);
    if (!hb.len) {
        fprintf(stderr, "cnotes: no TLS problems in the testssl file (only OK/INFO)\n");
        free(hb.items);
        return 0;
    }
    return write_bodies(c, v, &hb, "testssl");
}

/* --- nessus (.nessus XML) ---------------------------------------------- */

static int import_nessus(const Ctx *c, const Vault *v, const char *text)
{
    static const char *const S[] = { "info", "Low", "Medium", "High", "Critical" };
    HostBodies hb = {0};
    const char *end = text + strlen(text);
    char name[256] = "", ip[64] = "";
    XmlTag t;
    for (const char *p = text; xml_next(p, end, &t); p = t.after) {
        if (xml_is(&t, "ReportHost")) {
            ip[0] = name[0] = '\0';
            if (!t.close)
                xml_attr_into(&t, "name", name, sizeof name);
        } else if (xml_is(&t, "tag") && !t.close) {     /* host-ip is more reliable */
            char what[40];
            xml_attr_into(&t, "name", what, sizeof what);
            if (!strcmp(what, "host-ip")) {
                char *x = xml_body(t.after, end, "tag", NULL);
                snprintf(ip, sizeof ip, "%s", x);
                free(x);
            }
        } else if (xml_is(&t, "ReportItem") && !t.close && (ip[0] || name[0])) {
            char plugin[256], port[12], svc[40];
            long sev = xml_attr_long(&t, "severity", 0);
            if (sev < 1)                    /* skip severity 0 (info) */
                continue;
            xml_attr_into(&t, "pluginName", plugin, sizeof plugin);
            xml_attr_into(&t, "port", port, sizeof port);
            xml_attr_into(&t, "svc_name", svc, sizeof svc);
            HostBody *b = body_for(&hb, ip[0] ? ip : name);
            snprintf(b->title, sizeof b->title, "Findings (Nessus)");
            if (!b->body.len)
                buf_adds(&b->body, "| Severity | Plugin | Port |\n|---|---|---|\n");
            buf_adds(&b->body, "| ");
            cell(&b->body, S[sev <= 4 ? sev : 4]);
            buf_adds(&b->body, " | ");
            cell(&b->body, plugin);
            buf_adds(&b->body, " | ");
            cell(&b->body, port[0] && strcmp(port, "0") ? port : svc);
            buf_adds(&b->body, " |\n");
        }
    }
    if (!hb.len) {
        fprintf(stderr, "cnotes: no hosts with findings in the .nessus file\n");
        free(hb.items);
        return 0;
    }
    return write_bodies(c, v, &hb, "nessus");
}

/* --- Burp (issues XML export) ------------------------------------------ */

static int import_burp(const Ctx *c, const Vault *v, const char *text)
{
    HostBodies hb = {0};
    const char *end = text + strlen(text);
    char ip[256] = "", name[256] = "", sev[32] = "", path[256] = "";
    XmlTag t;
    for (const char *p = text; xml_next(p, end, &t); p = t.after) {
        static const char *const PARTS[] = { "host", "name", "severity", "path" };
        char *into[] = { ip, name, sev, path };
        size_t room[] = { sizeof ip, sizeof name, sizeof sev, sizeof path };
        for (size_t k = 0; k < 4 && !t.close; k++)
            if (xml_is(&t, PARTS[k])) {
                if (!k)
                    xml_attr_into(&t, "ip", ip, sizeof ip);
                if (k || !ip[0]) {          /* (some of them CDATA) */
                    char *x = xml_body(t.after, end, PARTS[k], NULL);
                    snprintf(into[k], room[k], "%s", x);
                    free(x);
                }
                break;
            }
        if (!xml_is(&t, "issue"))
            continue;
        if (t.close && ip[0]) {
            const char *url = strstr(ip, "://");
            char addr[64];
            const char *h = url ? url + 3 : ip;
            snprintf(addr, sizeof addr, "%.*s", url ? (int)strcspn(h, ":/") : (int)strlen(h), h);
            HostBody *b = body_for(&hb, addr);
            snprintf(b->title, sizeof b->title, "Web (Burp)");
            if (!b->body.len)
                buf_adds(&b->body, "| Severity | Issue | Path |\n|---|---|---|\n");
            buf_adds(&b->body, "| ");
            cell(&b->body, sev);
            buf_adds(&b->body, " | ");
            cell(&b->body, name);
            buf_adds(&b->body, " | ");
            cell(&b->body, path);
            buf_adds(&b->body, " |\n");
        }
        ip[0] = name[0] = sev[0] = path[0] = '\0';
    }
    if (!hb.len) {
        fprintf(stderr, "cnotes: no issues with a host in the Burp export\n");
        free(hb.items);
        return 0;
    }
    return write_bodies(c, v, &hb, "burp");
}

/* --- nikto (JSON) ------------------------------------------------------ */

static int import_nikto(const Ctx *c, const Vault *v, const char *text)
{
    HostBodies hb = {0};
    JsonValue root;
    if (json_parse(text, &root) != 0) {
        fprintf(stderr, "cnotes: the nikto file is not JSON (nikto -Format json -o FILE)\n");
        return 1;
    }
    /* nikto -Format json: an array of hosts, or one object with "vulnerabilities" */
    const JsonValue *hosts = root.type == JSON_ARRAY ? &root : NULL;
    JsonValue one_arr;
    memset(&one_arr, 0, sizeof one_arr);
    if (!hosts && root.type == JSON_OBJECT) {
        hosts = &root;                      /* treat the single object as one host below */
    }
    for (size_t hi = 0; hosts && (hosts->type == JSON_ARRAY ? hi < hosts->len : hi < 1); hi++) {
        const JsonValue *h = hosts->type == JSON_ARRAY ? &hosts->items[hi] : hosts;
        const char *ip = ostr(h, "ip");
        if (!ip)
            ip = ostr(h, "host");
        if (!ip)
            continue;
        const JsonValue *vulns = json_object_get(h, "vulnerabilities");
        HostBody *b = NULL;
        for (size_t i = 0; vulns && vulns->type == JSON_ARRAY && i < vulns->len; i++) {
            const JsonValue *vv = &vulns->items[i];
            const char *id = ostr(vv, "id");
            const char *msg = ostr(vv, "msg");
            const char *url = ostr(vv, "url");
            if (!b) {
                b = body_for(&hb, ip);
                snprintf(b->title, sizeof b->title, "Web (nikto)");
                buf_adds(&b->body, "| ID | URL | Finding |\n|---|---|---|\n");
            }
            buf_adds(&b->body, "| ");
            cell(&b->body, id ? id : "");
            buf_adds(&b->body, " | ");
            cell(&b->body, url ? url : "");
            buf_adds(&b->body, " | ");
            cell(&b->body, msg ? msg : "");
            buf_adds(&b->body, " |\n");
        }
    }
    json_value_free(&root);
    if (!hb.len) {
        fprintf(stderr, "cnotes: nothing to import from the nikto file\n");
        free(hb.items);
        return 0;
    }
    return write_bodies(c, v, &hb, "nikto");
}

/* --- the dispatcher ---------------------------------------------------- */

int cmd_import_tool(const Ctx *c, const Vault *v, const char *tool, int nfiles, char **files)
{
    if (c->folder && !inv_folder_ok(c->folder)) {
        fprintf(stderr, "cnotes: --folder '%s' is not a folder name like lab or site1/core\n",
                c->folder);
        return 2;
    }
    int bad = 0;
    for (int fi = 0; fi < nfiles; fi++) {
        char rel[1024], sha[65];
        if (keep_evidence(c, tool, files[fi], rel, sizeof rel, sha) != 0) {
            bad = 1;
            continue;
        }
        char *abs = abspath(c->root, rel);
        size_t n;
        char *text = read_file_len(abs, &n);
        free(abs);
        if (!text) {
            fprintf(stderr, "cnotes: cannot read %s\n", rel);
            bad = 1;
            continue;
        }
        char cmd[1280];
        snprintf(cmd, sizeof cmd, "import %s %.1100s", tool, rel);
        ev_log(c->root, cmd, 0, -1, sha);
        int rc = 0;
        if (!strcmp(tool, "masscan") || !strcmp(tool, "rustscan")) {
            char **one = (char *[]){ files[fi] };
            rc = cmd_import_nmap(c, v, 1, one);     /* nmap-compatible XML */
        } else if (!strcmp(tool, "naabu")) {
            ScanHosts sh = {0};
            if (!each_jsonl(text, naabu_line, &sh) && !sh.len)
                fprintf(stderr, "cnotes: no ip/port lines in the naabu file (naabu -json)\n");
            rc = import_as_nmap(c, v, &sh, "naabu");
        } else if (!strcmp(tool, "nuclei")) {
            HostBodies hb = {0};
            each_jsonl(text, nuclei_line, &hb);
            if (!hb.len) {
                fprintf(stderr, "cnotes: nothing to import from the nuclei file (jsonl)\n");
                free(hb.items);
            } else {
                rc = write_bodies(c, v, &hb, "nuclei");
            }
        } else if (!strcmp(tool, "httpx")) {
            HostBodies hb = {0};
            each_jsonl(text, httpx_line, &hb);
            if (!hb.len) {
                fprintf(stderr, "cnotes: nothing to import from the httpx file (jsonl)\n");
                free(hb.items);
            } else {
                rc = write_bodies(c, v, &hb, "httpx");
            }
        } else if (!strcmp(tool, "ffuf") || !strcmp(tool, "feroxbuster") ||
                   !strcmp(tool, "gobuster")) {
            rc = import_ffuf(c, v, text, tool);
        } else if (!strcmp(tool, "testssl")) {
            rc = import_testssl(c, v, text);
        } else if (!strcmp(tool, "nessus")) {
            rc = import_nessus(c, v, text);
        } else if (!strcmp(tool, "burp")) {
            rc = import_burp(c, v, text);
        } else if (!strcmp(tool, "nikto")) {
            rc = import_nikto(c, v, text);
        } else {
            fprintf(stderr, "cnotes: no importer for '%s'\n", tool);
            rc = 2;
        }
        free(text);
        if (rc)
            bad = 1;
    }
    return bad ? 1 : 0;
}
