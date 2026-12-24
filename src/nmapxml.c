/*
 * nmap's XML, read with xml.h's small tag reader. nmap writes a narrow,
 * regular XML: every fact we keep is an attribute, apart from <cpe> text.
 * <hosthint> blocks are passed over.
 */
#define _XOPEN_SOURCE 700
#include "nmapxml.h"
#include "xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char *dup0(const char *s)
{
    return xstrdup(s ? s : "");
}

/* --- building --------------------------------------------------------- */

static void scripts_add(NmScripts *s, char *id, char *output)
{
    if (s->len == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 4;
        s->items = xrealloc(s->items, s->cap * sizeof *s->items);
    }
    s->items[s->len].id = id ? id : xstrdup("");
    s->items[s->len].output = output ? output : xstrdup("");
    s->len++;
}

static void scripts_free(NmScripts *s)
{
    for (size_t i = 0; i < s->len; i++) {
        free(s->items[i].id);
        free(s->items[i].output);
    }
    free(s->items);
    memset(s, 0, sizeof *s);
}

static void port_free(NmPort *p)
{
    free(p->state);
    free(p->reason);
    free(p->name);
    free(p->product);
    free(p->version);
    free(p->extrainfo);
    free(p->tunnel);
    free(p->method);
    sv_free(&p->cpes);
    scripts_free(&p->scripts);
    memset(p, 0, sizeof *p);
}

static void port_init(NmPort *p)
{
    memset(p, 0, sizeof *p);
    p->ttl = -1;
    p->conf = -1;
    p->state = xstrdup("");
    p->reason = xstrdup("");
    p->name = xstrdup("");
    p->product = xstrdup("");
    p->version = xstrdup("");
    p->extrainfo = xstrdup("");
    p->tunnel = xstrdup("");
    p->method = xstrdup("");
}

static void port_copy(NmPort *to, const NmPort *from)
{
    memset(to, 0, sizeof *to);
    memcpy(to->proto, from->proto, sizeof to->proto);
    to->portid = from->portid;
    to->state = dup0(from->state);
    to->reason = dup0(from->reason);
    to->ttl = from->ttl;
    to->name = dup0(from->name);
    to->product = dup0(from->product);
    to->version = dup0(from->version);
    to->extrainfo = dup0(from->extrainfo);
    to->tunnel = dup0(from->tunnel);
    to->method = dup0(from->method);
    to->conf = from->conf;
    for (size_t i = 0; i < from->cpes.len; i++)
        sv_push(&to->cpes, xstrdup(from->cpes.items[i]));
    for (size_t i = 0; i < from->scripts.len; i++)
        scripts_add(&to->scripts, xstrdup(from->scripts.items[i].id),
                    xstrdup(from->scripts.items[i].output));
}

static void host_free(NmHost *h)
{
    free(h->state);
    free(h->reason);
    free(h->vendor);
    free(h->lastboot);
    sv_free(&h->names);
    sv_free(&h->name_types);
    sv_free(&h->os);
    sv_free(&h->hops);
    sv_free(&h->extraports);
    scripts_free(&h->scripts);
    for (size_t i = 0; i < h->nports; i++)
        port_free(&h->ports[i]);
    free(h->ports);
    memset(h, 0, sizeof *h);
}

static NmHost *host_new(NmRun *r)
{
    if (r->nhosts == r->caphosts) {
        r->caphosts = r->caphosts ? r->caphosts * 2 : 16;
        r->hosts = xrealloc(r->hosts, r->caphosts * sizeof *r->hosts);
    }
    NmHost *h = &r->hosts[r->nhosts++];
    memset(h, 0, sizeof *h);
    h->state = xstrdup("");
    h->reason = xstrdup("");
    h->vendor = xstrdup("");
    h->lastboot = xstrdup("");
    h->uptime = -1;
    h->distance = -1;
    return h;
}

static NmPort *port_new(NmHost *h)
{
    if (h->nports == h->capports) {
        h->capports = h->capports ? h->capports * 2 : 8;
        h->ports = xrealloc(h->ports, h->capports * sizeof *h->ports);
    }
    NmPort *p = &h->ports[h->nports++];
    port_init(p);
    return p;
}

static void replace(char **field, char *value)
{
    if (!value)
        return;
    free(*field);
    *field = value;
}

static int proto_index(const char *proto)
{
    return !strcmp(proto, "tcp") ? 0 : !strcmp(proto, "udp") ? 1 : !strcmp(proto, "sctp") ? 2
         : !strcmp(proto, "ip") ? 3 : -1;
}

/* --- the reader ------------------------------------------------------- */

int nm_parse(const char *text, size_t n, NmRun *out, char *err, size_t en)
{
    memset(out, 0, sizeof *out);
    out->up = out->down = out->total = -1;
    const char *p = text, *end = text + n;
    XmlTag t;
    int seen_run = 0;
    int in_hint = 0, in_host = 0, in_port = 0, in_hostscript = 0, in_pre = 0, in_post = 0,
        in_service = 0, in_os = 0;
    NmHost *h = NULL;
    size_t port_i = 0;
    char ex_count[24] = "", ex_state[40] = "", ex_reason[200] = "", ex_proto[12] = "";
    while (xml_next(p, end, &t)) {
        p = t.after;
        if (in_hint) {                      /* nmap 7.9x: a host before its scan */
            if (t.close && xml_is(&t, "hosthint"))
                in_hint = 0;
            continue;
        }
        if (t.close) {
            if (xml_is(&t, "nmaprun"))
                out->complete = 1;
            else if (xml_is(&t, "host")) {
                in_host = in_port = in_hostscript = 0;
                h = NULL;
            } else if (xml_is(&t, "port"))
                in_port = 0;
            else if (xml_is(&t, "hostscript"))
                in_hostscript = 0;
            else if (xml_is(&t, "prescript"))
                in_pre = 0;
            else if (xml_is(&t, "postscript"))
                in_post = 0;
            else if (xml_is(&t, "service"))
                in_service = 0;
            else if (xml_is(&t, "os"))
                in_os = 0;
            else if (xml_is(&t, "extraports") && h && ex_count[0]) {
                char line[400];
                snprintf(line, sizeof line, "%s %s%s%s ports%s%s%s", ex_count, ex_state,
                         ex_proto[0] ? " " : "", ex_proto, ex_reason[0] ? " (" : "", ex_reason,
                         ex_reason[0] ? ")" : "");
                sv_push(&h->extraports, xstrdup(line));
                ex_count[0] = ex_state[0] = ex_reason[0] = ex_proto[0] = '\0';
            }
            continue;
        }
        if (xml_is(&t, "nmaprun")) {
            if (seen_run)
                continue;                   /* (a resumed run's second header) */
            seen_run = 1;
            out->args = xml_attr(&t, "args");
            out->version = xml_attr(&t, "version");
            out->startstr = xml_attr(&t, "startstr");
            out->start = xml_attr_long(&t, "start", 0);
            continue;
        }
        if (!seen_run)
            continue;
        if (xml_is(&t, "hosthint")) {
            in_hint = !t.self;
        } else if (xml_is(&t, "scaninfo")) {
            char proto[12];
            xml_attr_into(&t, "protocol", proto, sizeof proto);
            int k = proto_index(proto);
            if (k >= 0)
                replace(&out->scanned[k], xml_attr(&t, "services"));
        } else if (xml_is(&t, "finished")) {
            out->end = xml_attr_long(&t, "time", 0);
            out->summary = xml_attr(&t, "summary");
            out->exit = xml_attr(&t, "exit");
        } else if (xml_is(&t, "hosts") && !in_host) {
            out->up = (int)xml_attr_long(&t, "up", -1);
            out->down = (int)xml_attr_long(&t, "down", -1);
            out->total = (int)xml_attr_long(&t, "total", -1);
        } else if (xml_is(&t, "prescript")) {
            in_pre = !t.self;
        } else if (xml_is(&t, "postscript")) {
            in_post = !t.self;
        } else if (xml_is(&t, "host")) {
            h = host_new(out);
            h->start = xml_attr_long(&t, "starttime", 0);
            h->end = xml_attr_long(&t, "endtime", 0);
            in_host = !t.self;
            in_port = in_hostscript = in_os = 0;
        } else if (xml_is(&t, "script")) {
            char *id = xml_attr(&t, "id"), *o = xml_attr(&t, "output");
            if (in_host && h && in_port && port_i < h->nports)
                scripts_add(&h->ports[port_i].scripts, id, o);
            else if (in_host && h && in_hostscript)
                scripts_add(&h->scripts, id, o);
            else if (in_pre)
                scripts_add(&out->pre, id, o);
            else if (in_post)
                scripts_add(&out->post, id, o);
            else {
                free(id);
                free(o);
            }
        } else if (!in_host || !h) {
            continue;
        } else if (xml_is(&t, "status")) {
            replace(&h->state, xml_attr(&t, "state"));
            replace(&h->reason, xml_attr(&t, "reason"));
        } else if (xml_is(&t, "address")) {
            char type[12], a[64];
            xml_attr_into(&t, "addrtype", type, sizeof type);
            xml_attr_into(&t, "addr", a, sizeof a);
            if (!strcmp(type, "mac")) {
                snprintf(h->mac, sizeof h->mac, "%.39s", a);
                replace(&h->vendor, xml_attr(&t, "vendor"));
            } else if (!strcmp(type, "ipv6")) {
                if (!h->ipv6[0])
                    snprintf(h->ipv6, sizeof h->ipv6, "%s", a);
            } else if (!h->ipv4[0]) {
                snprintf(h->ipv4, sizeof h->ipv4, "%s", a);
            }
        } else if (xml_is(&t, "hostname")) {
            char *nm = xml_attr(&t, "name"), *ty = xml_attr(&t, "type");
            if (nm && *nm && !sv_has_i(&h->names, nm)) {
                sv_push(&h->names, nm);
                sv_push(&h->name_types, ty ? ty : xstrdup(""));
            } else {
                free(nm);
                free(ty);
            }
        } else if (xml_is(&t, "extraports")) {
            xml_attr_into(&t, "count", ex_count, sizeof ex_count);
            xml_attr_into(&t, "state", ex_state, sizeof ex_state);
            ex_reason[0] = ex_proto[0] = '\0';
            if (t.self && ex_count[0]) {
                char line[200];
                snprintf(line, sizeof line, "%s %s ports", ex_count, ex_state);
                sv_push(&h->extraports, xstrdup(line));
                ex_count[0] = '\0';
            }
        } else if (xml_is(&t, "extrareasons")) {
            char r[80], c[24];
            xml_attr_into(&t, "reason", r, sizeof r);
            xml_attr_into(&t, "count", c, sizeof c);
            if (!ex_proto[0])
                xml_attr_into(&t, "proto", ex_proto, sizeof ex_proto);
            size_t l = strlen(ex_reason);
            if (r[0] && l + strlen(r) + 20 < sizeof ex_reason)
                snprintf(ex_reason + l, sizeof ex_reason - l, "%s%s%s%s", l ? ", " : "", r,
                         strcmp(c, ex_count) && c[0] ? " " : "", strcmp(c, ex_count) ? c : "");
        } else if (xml_is(&t, "port")) {
            NmPort *pt = port_new(h);
            port_i = h->nports - 1;
            xml_attr_into(&t, "protocol", pt->proto, sizeof pt->proto);
            pt->portid = (int)xml_attr_long(&t, "portid", 0);
            in_port = !t.self;
        } else if (in_port && port_i < h->nports && xml_is(&t, "state")) {
            NmPort *pt = &h->ports[port_i];
            replace(&pt->state, xml_attr(&t, "state"));
            replace(&pt->reason, xml_attr(&t, "reason"));
            pt->ttl = (int)xml_attr_long(&t, "reason_ttl", -1);
        } else if (in_port && port_i < h->nports && xml_is(&t, "service")) {
            NmPort *pt = &h->ports[port_i];
            replace(&pt->name, xml_attr(&t, "name"));
            replace(&pt->product, xml_attr(&t, "product"));
            replace(&pt->version, xml_attr(&t, "version"));
            replace(&pt->extrainfo, xml_attr(&t, "extrainfo"));
            replace(&pt->tunnel, xml_attr(&t, "tunnel"));
            replace(&pt->method, xml_attr(&t, "method"));
            pt->conf = (int)xml_attr_long(&t, "conf", -1);
            in_service = !t.self;
        } else if (xml_is(&t, "cpe") && !t.self) {
            const char *lt = memchr(p, '<', (size_t)(end - p));
            if (lt && in_service && in_port && port_i < h->nports) {
                char *c = xml_text(p, lt);
                if (*c && !sv_has_i(&h->ports[port_i].cpes, c))
                    sv_push(&h->ports[port_i].cpes, c);
                else
                    free(c);
            }
        } else if (xml_is(&t, "hostscript")) {
            in_hostscript = !t.self;
        } else if (xml_is(&t, "os")) {
            in_os = !t.self;
        } else if (in_os && xml_is(&t, "osmatch")) {
            if (h->os.len < 5) {
                char *nm = xml_attr(&t, "name"), *acc = xml_attr(&t, "accuracy");
                char line[300];
                snprintf(line, sizeof line, "%s%s%s%s", nm ? nm : "", acc && *acc ? " (" : "",
                         acc ? acc : "", acc && *acc ? "%)" : "");
                sv_push(&h->os, xstrdup(line));
                free(nm);
                free(acc);
            }
        } else if (xml_is(&t, "uptime")) {
            h->uptime = xml_attr_long(&t, "seconds", -1);
            replace(&h->lastboot, xml_attr(&t, "lastboot"));
        } else if (xml_is(&t, "distance")) {
            h->distance = (int)xml_attr_long(&t, "value", -1);
        } else if (xml_is(&t, "hop")) {
            char ttl[12], ip[64], rtt[24], hn[200], line[400];
            xml_attr_into(&t, "ttl", ttl, sizeof ttl);
            xml_attr_into(&t, "ipaddr", ip, sizeof ip);
            xml_attr_into(&t, "rtt", rtt, sizeof rtt);
            xml_attr_into(&t, "host", hn, sizeof hn);
            snprintf(line, sizeof line, "%s %s%s%s%s%s", ttl, ip, rtt[0] ? " " : "", rtt,
                     rtt[0] ? "ms" : "", "");
            if (hn[0]) {
                size_t l = strlen(line);
                snprintf(line + l, sizeof line - l, " %s", hn);
            }
            sv_push(&h->hops, xstrdup(line));
        }
    }
    if (!seen_run) {
        snprintf(err, en, "not nmap's XML output (nmap -oX FILE or -oA NAME makes it)");
        nm_free(out);
        return -1;
    }
    if (!out->args)
        out->args = xstrdup("");
    if (!out->version)
        out->version = xstrdup("");
    if (!out->startstr)
        out->startstr = xstrdup("");
    if (!out->summary)
        out->summary = xstrdup("");
    if (!out->exit)
        out->exit = xstrdup("");
    return 0;
}

void nm_free(NmRun *r)
{
    free(r->args);
    free(r->version);
    free(r->startstr);
    free(r->summary);
    free(r->exit);
    for (int k = 0; k < 4; k++)
        free(r->scanned[k]);
    scripts_free(&r->pre);
    scripts_free(&r->post);
    for (size_t i = 0; i < r->nhosts; i++)
        host_free(&r->hosts[i]);
    free(r->hosts);
    memset(r, 0, sizeof *r);
}

int nm_in_list(const char *list, int port)
{
    if (!list)
        return 0;
    for (const char *s = list; *s;) {
        char *end = NULL;
        long a = strtol(s, &end, 10);
        if (end == s)
            return 0;
        long b = a;
        s = end;
        if (*s == '-') {
            b = strtol(s + 1, &end, 10);
            if (end == s + 1)
                return 0;
            s = end;
        }
        if (port >= a && port <= b)
            return 1;
        if (*s == ',')
            s++;
        else if (*s)
            return 0;
    }
    return 0;
}

int nm_scanned(const NmRun *r, const char *proto, int port)
{
    int k = proto_index(proto);
    return k >= 0 && nm_in_list(r->scanned[k], port);
}

const char *nm_addr(const NmHost *h)
{
    return h->ipv4[0] ? h->ipv4 : h->ipv6[0] ? h->ipv6 : h->mac;
}

void nm_when(long t, char *out, size_t n)
{
    if (t <= 0) {
        snprintf(out, n, "%s", "");
        return;
    }
    time_t tt = (time_t)t;
    struct tm tmv;
    localtime_r(&tt, &tmv);
    strftime(out, n, "%Y-%m-%d %H:%M", &tmv);
}

void nm_version(const NmPort *p, char *out, size_t n)
{
    snprintf(out, n, "%s%s%s%s%s%s", p->product, p->product[0] && p->version[0] ? " " : "",
             p->version, (p->product[0] || p->version[0]) && p->extrainfo[0] ? " (" : "",
             p->extrainfo, (p->product[0] || p->version[0]) && p->extrainfo[0] ? ")" : "");
    if (!p->product[0] && !p->version[0] && p->extrainfo[0])
        snprintf(out, n, "%s", p->extrainfo);
}

/* --- a host across runs ------------------------------------------------ */

static NmSeen *view_find(NmView *v, const char *proto, int port)
{
    for (size_t i = 0; i < v->len; i++)
        if (v->items[i].port.portid == port && !strcmp(v->items[i].port.proto, proto))
            return &v->items[i];
    return NULL;
}

const NmSeen *nm_view_get(const NmView *view, const char *proto, int port)
{
    return view_find((NmView *)view, proto, port);
}

static int is_open(const NmPort *p)
{
    return !strcmp(p->state, "open");
}

void nm_view_apply(NmView *view, const NmRun *run, const NmHost *host)
{
    long when = host->start ? host->start : run->start;
    for (size_t i = 0; i < view->len; i++) {        /* scanned, not listed: not open now */
        NmSeen *s = &view->items[i];
        if (!is_open(&s->port) || !nm_scanned(run, s->port.proto, s->port.portid))
            continue;
        int listed = 0;
        for (size_t k = 0; k < host->nports && !listed; k++)
            listed = host->ports[k].portid == s->port.portid &&
                     !strcmp(host->ports[k].proto, s->port.proto);
        if (!listed) {
            free(s->port.state);
            free(s->port.reason);
            s->port.state = xstrdup("closed");
            s->port.reason = xstrdup("not listed");
            s->port.ttl = -1;
            s->seen = when;
            s->first_open = 0;
        }
    }
    for (size_t k = 0; k < host->nports; k++) {
        const NmPort *p = &host->ports[k];
        NmSeen *s = view_find(view, p->proto, p->portid);
        long first = 0;
        if (s) {
            first = is_open(&s->port) && is_open(p) ? s->first_open : 0;
            /* a run that only says "open" keeps what an earlier one learnt */
            int keep_svc = is_open(&s->port) && is_open(p) && !p->product[0] && !p->version[0];
            NmPort old = s->port;
            port_copy(&s->port, p);
            if (keep_svc) {
                if (!p->name[0] || (!strcmp(p->method, "table") && !strcmp(old.method, "probed"))) {
                    replace(&s->port.name, dup0(old.name));     /* a guess from the port number */
                    replace(&s->port.method, dup0(old.method)); /* never beats what was probed */
                    s->port.conf = old.conf;
                }
                replace(&s->port.product, dup0(old.product));
                replace(&s->port.version, dup0(old.version));
                replace(&s->port.extrainfo, dup0(old.extrainfo));
                if (!s->port.cpes.len)
                    for (size_t c = 0; c < old.cpes.len; c++)
                        sv_push(&s->port.cpes, xstrdup(old.cpes.items[c]));
            }
            if (!p->scripts.len && is_open(p) && is_open(&old))
                for (size_t c = 0; c < old.scripts.len; c++)
                    scripts_add(&s->port.scripts, xstrdup(old.scripts.items[c].id),
                                xstrdup(old.scripts.items[c].output));
            port_free(&old);
        } else {
            if (view->len == view->cap) {
                view->cap = view->cap ? view->cap * 2 : 16;
                view->items = xrealloc(view->items, view->cap * sizeof *view->items);
            }
            s = &view->items[view->len++];
            port_copy(&s->port, p);
        }
        s->seen = when;
        s->first_open = is_open(p) ? (first ? first : when) : 0;
    }
}

void nm_view_free(NmView *view)
{
    for (size_t i = 0; i < view->len; i++)
        port_free(&view->items[i].port);
    free(view->items);
    memset(view, 0, sizeof *view);
}

static int by_port(const void *x, const void *y)
{
    const NmSeen *a = x, *b = y;
    int pa = proto_index(a->port.proto), pb = proto_index(b->port.proto);
    if (pa != pb)
        return (pa < 0 ? 9 : pa) - (pb < 0 ? 9 : pb);
    return a->port.portid - b->port.portid;
}

void nm_view_sort(NmView *view)
{
    if (view->len > 1)
        qsort(view->items, view->len, sizeof *view->items, by_port);
}

void nm_view_open(const NmView *view, Buf *out)
{
    NmView v = *view;
    NmSeen *copy = xmalloc((view->len ? view->len : 1) * sizeof *copy);
    if (view->len)
        memcpy(copy, view->items, view->len * sizeof *copy);
    v.items = copy;
    nm_view_sort(&v);
    int first = 1;
    buf_add(out, "", 0);
    for (size_t i = 0; i < v.len; i++) {
        if (!is_open(&v.items[i].port))
            continue;
        char one[40];
        snprintf(one, sizeof one, "%s%d/%s", first ? "" : ", ", v.items[i].port.portid,
                 v.items[i].port.proto);
        buf_adds(out, one);
        first = 0;
    }
    free(copy);
}

void nm_view_open_spec(const NmView *view, Buf *out)
{
    static const char *const P[] = { "tcp", "udp", "sctp" };
    static const char L[] = { 'T', 'U', 'S' };
    buf_add(out, "", 0);
    for (int k = 0; k < 3; k++) {
        int first = 1;
        for (size_t i = 0; i < view->len; i++) {
            const NmPort *p = &view->items[i].port;
            if (!is_open(p) || strcmp(p->proto, P[k]))
                continue;
            char one[24];
            snprintf(one, sizeof one, "%s%s%d", first ? (out->len ? "," : "") : ",",
                     first ? (char[]){ L[k], ':', 0 } : "", p->portid);
            buf_adds(out, one);
            first = 0;
        }
    }
}

static int has_script(const NmPort *p, const char *id)
{
    for (size_t i = 0; i < p->scripts.len; i++)
        if (!strcmp(p->scripts.items[i].id, id))
            return 1;
    return 0;
}

void nm_view_diff(const NmView *before, const NmView *after, StrVec *out, StrVec *opened)
{
    NmView a = *after;
    NmSeen *copy = xmalloc((after->len ? after->len : 1) * sizeof *copy);
    if (after->len)
        memcpy(copy, after->items, after->len * sizeof *copy);
    a.items = copy;
    nm_view_sort(&a);
    for (size_t i = 0; i < a.len; i++) {
        const NmPort *p = &a.items[i].port;
        const NmSeen *b = nm_view_get(before, p->proto, p->portid);
        char line[700], va[300], vb[300];
        if (is_open(p) && (!b || !is_open(&b->port))) {
            nm_version(p, va, sizeof va);
            snprintf(line, sizeof line, "new %d/%s%s%s%s%s", p->portid, p->proto,
                     p->name[0] ? " " : "", p->name, va[0] ? " " : "", va);
            sv_push(out, xstrdup(line));
            if (opened)
                sv_push(opened, xstrdup(line + 4));
        } else if (!is_open(p) && b && is_open(&b->port)) {
            snprintf(line, sizeof line, "gone %d/%s%s%s (%s)", p->portid, p->proto,
                     b->port.name[0] ? " " : "", b->port.name, p->state);
            sv_push(out, xstrdup(line));
        } else if (is_open(p) && b) {
            nm_version(p, va, sizeof va);
            nm_version(&b->port, vb, sizeof vb);
            if (va[0] && vb[0] && strcmp(va, vb)) {
                snprintf(line, sizeof line, "%d/%s %s -> %s", p->portid, p->proto, vb, va);
                sv_push(out, xstrdup(line));
            }
            if (b->port.scripts.len)
                for (size_t k = 0; k < p->scripts.len; k++)
                    if (!has_script(&b->port, p->scripts.items[k].id)) {
                        snprintf(line, sizeof line, "new script %s on %d/%s",
                                 p->scripts.items[k].id, p->portid, p->proto);
                        sv_push(out, xstrdup(line));
                    }
        }
    }
    free(copy);
}
