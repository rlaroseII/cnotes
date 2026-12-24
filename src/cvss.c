/*
 * CVSS 3.0, 3.1 and 4.0 (cvss.h). 4.0's table of MacroVector scores, the
 * highest vectors of each set and their depths are from FIRST's reference
 * calculator (github.com/FIRSTdotorg/cvss-v4-calculator), under the
 * BSD-2-Clause license:
 *
 *   Copyright (c) 2023 FIRST.ORG, Inc., Red Hat, and contributors
 *
 *   Redistribution and use in source and binary forms, with or without
 *   modification, are permitted provided that the following conditions are met:
 *
 *   1. Redistributions of source code must retain the above copyright notice, this
 *      list of conditions and the following disclaimer.
 *
 *   2. Redistributions in binary form must reproduce the above copyright notice,
 *      this list of conditions and the following disclaimer in the documentation
 *      and/or other materials provided with the distribution.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 *   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 *   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 *   DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 *   FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 *   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 *   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *   CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 *   OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 *   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#include "cvss.h"

#include <stdio.h>
#include <string.h>

/* --- the metrics --------------------------------------------------------- */

#define HLN { "high", "low", "none" }
static const CvssMetric V3[] = {
    { "AV", "Attack vector", "NALP", { "over the network", "from a network next to it", "from the machine itself", "by touching it" }, 1 },
    { "AC", "Attack complexity", "LH", { "low", "high: it takes conditions the attacker does not control" }, 1 },
    { "PR", "Privileges required", "NLH", { "none", "low: an ordinary user's", "high: an administrator's" }, 1 },
    { "UI", "User interaction", "NR", { "none", "required: somebody has to do something" }, 1 },
    { "S", "Scope", "UC", { "unchanged", "changed: it reaches beyond what is vulnerable" }, 1 },
    { "C", "Confidentiality", "HLN", HLN, 1 },
    { "I", "Integrity", "HLN", HLN, 1 },
    { "A", "Availability", "HLN", HLN, 1 },
    { "E", "Exploit code", "XUPFH", { "not defined", "unproven", "proof of concept", "functional", "high: it always works" }, 0 },
    { "RL", "Remediation", "XOTWU", { "not defined", "official fix", "temporary fix", "workaround", "unavailable" }, 0 },
    { "RC", "Report confidence", "XURC", { "not defined", "unknown", "reasonable", "confirmed" }, 0 },
    { "CR", "Confidentiality requirement", "XLMH", { "not defined", "low", "medium", "high" }, 0 },
    { "IR", "Integrity requirement", "XLMH", { "not defined", "low", "medium", "high" }, 0 },
    { "AR", "Availability requirement", "XLMH", { "not defined", "low", "medium", "high" }, 0 },
    { "MAV", "Attack vector here", "XNALP", { NULL }, 0 },
    { "MAC", "Attack complexity here", "XLH", { NULL }, 0 },
    { "MPR", "Privileges required here", "XNLH", { NULL }, 0 },
    { "MUI", "User interaction here", "XNR", { NULL }, 0 },
    { "MS", "Scope here", "XUC", { NULL }, 0 },
    { "MC", "Confidentiality here", "XHLN", { NULL }, 0 },
    { "MI", "Integrity here", "XHLN", { NULL }, 0 },
    { "MA", "Availability here", "XHLN", { NULL }, 0 },
    { NULL, NULL, NULL, { NULL }, 0 },
};
static const CvssMetric V4[] = {
    { "AV", "Attack vector", "NALP", { "over the network", "from a network next to it", "from the machine itself", "by touching it" }, 1 },
    { "AC", "Attack complexity", "LH", { "low", "high: it has to get past a protection" }, 1 },
    { "AT", "Attack requirements", "NP", { "none", "present: it takes conditions the attacker does not control" }, 1 },
    { "PR", "Privileges required", "NLH", { "none", "low: an ordinary user's", "high: an administrator's" }, 1 },
    { "UI", "User interaction", "NPA", { "none", "passive: somebody uses it as usual", "active: somebody has to do something unusual" }, 1 },
    { "VC", "Confidentiality of the system", "HLN", HLN, 1 },
    { "VI", "Integrity of the system", "HLN", HLN, 1 },
    { "VA", "Availability of the system", "HLN", HLN, 1 },
    { "SC", "Confidentiality of others", "HLN", HLN, 1 },
    { "SI", "Integrity of others", "HLN", HLN, 1 },
    { "SA", "Availability of others", "HLN", HLN, 1 },
    { "E", "Exploit code", "XAPU", { "not defined", "attacked", "proof of concept", "unreported" }, 0 },
    { "CR", "Confidentiality requirement", "XHML", { "not defined", "high", "medium", "low" }, 0 },
    { "IR", "Integrity requirement", "XHML", { "not defined", "high", "medium", "low" }, 0 },
    { "AR", "Availability requirement", "XHML", { "not defined", "high", "medium", "low" }, 0 },
    { "MAV", "Attack vector here", "XNALP", { NULL }, 0 },
    { "MAC", "Attack complexity here", "XLH", { NULL }, 0 },
    { "MAT", "Attack requirements here", "XNP", { NULL }, 0 },
    { "MPR", "Privileges required here", "XNLH", { NULL }, 0 },
    { "MUI", "User interaction here", "XNPA", { NULL }, 0 },
    { "MVC", "Confidentiality of the system here", "XHLN", { NULL }, 0 },
    { "MVI", "Integrity of the system here", "XHLN", { NULL }, 0 },
    { "MVA", "Availability of the system here", "XHLN", { NULL }, 0 },
    { "MSC", "Confidentiality of others here", "XHLN", { NULL }, 0 },
    { "MSI", "Integrity of others here", "XSHLN", { NULL }, 0 },
    { "MSA", "Availability of others here", "XSHLN", { NULL }, 0 },
    /* (they say more, and change no score) */
    { "S", "Safety", "XNP", { "not defined", "negligible", "present" }, 0 },
    { "AU", "Automatable", "XNY", { "not defined", "no", "yes" }, 0 },
    { "R", "Recovery", "XAUI", { "not defined", "automatic", "by a user", "irrecoverable" }, 0 },
    { "V", "Value density", "XDC", { "not defined", "diffuse", "concentrated" }, 0 },
    { "RE", "Response effort", "XLMH", { "not defined", "low", "moderate", "high" }, 0 },
    { "U", "Provider's urgency", "XCGAR", { NULL }, 0 },    /* Clear, Green, Amber, Red */
    { NULL, NULL, NULL, { NULL }, 0 },
};
#undef HLN

const CvssMetric *cvss_metrics(int version)
{
    return version == 40 ? V4 : V3;
}

/* --- reading a vector ---------------------------------------------------- */

#define METRICS 40
typedef struct {
    int version;
    char v[METRICS];        /* by its place in the table; 0: not there */
} Vec;

static char up(char c)
{
    return (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
}

/* s[0..n) is `word`, in any case? */
static int same(const char *s, size_t n, const char *word)
{
    for (size_t i = 0; i < n; i++)
        if (!word[i] || up(s[i]) != word[i])
            return 0;
    return word[n] == '\0';
}

static int place(const CvssMetric *m, const char *id, size_t n)
{
    for (int i = 0; m[i].id; i++)
        if (same(id, n, m[i].id))
            return i;
    return -1;
}

static int parse(const char *s, Vec *out, char *err, size_t n)
{
    memset(out, 0, sizeof *out);
    out->version = 0;
    if (same(s, strcspn(s, ":"), "CVSS") && s[4] == ':') {
        const char *ver = s + 5;
        size_t l = strcspn(ver, "/");
        out->version = same(ver, l, "3.0") ? 30 : same(ver, l, "3.1") ? 31 : same(ver, l, "4.0") ? 40 : 0;
        if (!out->version) {
            snprintf(err, n, "CVSS:%.*s is not one cnotes knows (3.0, 3.1, 4.0)", (int)(l > 8 ? 8 : l), ver);
            return -1;
        }
        s = ver + l + (ver[l] == '/');
    } else {                                /* AT and VC are 4.0's */
        for (const char *p = s; *p; p += strcspn(p, "/"), p += *p == '/')
            if (same(p, strcspn(p, ":/"), "VC") || same(p, strcspn(p, ":/"), "AT"))
                out->version = 40;
        out->version = out->version ? out->version : 31;
    }
    const CvssMetric *m = cvss_metrics(out->version);
    for (const char *p = s; *p;) {
        size_t l = strcspn(p, "/"), k = strcspn(p, ":/");
        int at = k < l ? place(m, p, k) : -1;
        const char *val = p + k + 1;
        size_t vl = k < l ? l - k - 1 : 0;
        char c = vl ? up(*val) : '\0';
        if (at < 0) {
            snprintf(err, n, "'%.*s' is not a metric of CVSS %d.%d", (int)(l > 20 ? 20 : l), p, out->version / 10,
                     out->version % 10);
            return -1;
        }
        /* (E:POC is no value; U:Clear, U:Green, U:Amber, U:Red are) */
        int words = out->version == 40 && !strcmp(m[at].id, "U") &&
                    (same(val, vl, "X") || same(val, vl, "CLEAR") || same(val, vl, "GREEN") ||
                     same(val, vl, "AMBER") || same(val, vl, "RED"));
        if (!words && (vl != 1 || !strchr(m[at].values, c))) {
            snprintf(err, n, "%s:%.*s: its values are %s", m[at].id, (int)(vl > 12 ? 12 : vl), val, m[at].values);
            return -1;
        }
        if (out->v[at]) {
            snprintf(err, n, "%s is there twice", m[at].id);
            return -1;
        }
        out->v[at] = c;
        p += l + (p[l] == '/');
    }
    for (int i = 0; m[i].id; i++)
        if (m[i].base && !out->v[i]) {
            snprintf(err, n, "%s (%s) is missing", m[i].id, m[i].name);
            return -1;
        }
    return 0;
}

char cvss_value(const char *s, const char *id)
{
    Vec v;
    char err[200];
    if (parse(s, &v, err, sizeof err) != 0)
        return '\0';
    int at = place(cvss_metrics(v.version), id, strlen(id));
    return at < 0 ? '\0' : v.v[at];
}

/* The value that counts: the modified one if there is one, else the base's. */
static char val(const Vec *v, const char *id, int modified)
{
    const CvssMetric *m = cvss_metrics(v->version);
    char mod[8];
    snprintf(mod, sizeof mod, "M%.5s", id);
    int at = modified ? place(m, mod, strlen(mod)) : -1;
    if (at >= 0 && v->v[at] && v->v[at] != 'X')
        return v->v[at];
    at = place(m, id, strlen(id));
    return at < 0 || !v->v[at] ? 'X' : v->v[at];
}

/* --- 3.0 and 3.1 --------------------------------------------------------- */

/* Up to a tenth, in tenths. 3.1's own, so that 4.02 is 4.1 and what a
 * computer makes of 4.0 is not. (3.0 says "round up", meaning this.) */
static int roundup(double x)
{
    long long i = (long long)(x * 100000 + 0.5);
    return (int)(i % 10000 == 0 ? i / 10000 : i / 10000 + 1);
}

static double pow15(double x)
{
    double r = x;
    for (int i = 1; i < 15; i++)
        r *= x;
    return r;
}

static double pow13(double x)
{
    double r = x;
    for (int i = 1; i < 13; i++)
        r *= x;
    return r;
}

static double cia(char c)
{
    return c == 'H' ? 0.56 : c == 'L' ? 0.22 : 0;
}

static double need(char c)                  /* CR, IR, AR */
{
    return c == 'H' ? 1.5 : c == 'L' ? 0.5 : 1;
}

/* The score with the base metrics, or (env) with the environment's. */
static int v3_score(const Vec *v, int env, double temporal)
{
    char av = val(v, "AV", env), ac = val(v, "AC", env), pr = val(v, "PR", env), ui = val(v, "UI", env);
    int changed = val(v, "S", env) == 'C';
    double c = cia(val(v, "C", env)), i = cia(val(v, "I", env)), a = cia(val(v, "A", env));
    if (env) {
        c *= need(val(v, "CR", 0));
        i *= need(val(v, "IR", 0));
        a *= need(val(v, "AR", 0));
    }
    double iss = 1 - (1 - c) * (1 - i) * (1 - a);
    if (env && iss > 0.915)
        iss = 0.915;
    double impact = !changed ? 6.42 * iss
                  : env && v->version == 31 ? 7.52 * (iss - 0.029) - 3.25 * pow13(iss * 0.9731 - 0.02)
                  : 7.52 * (iss - 0.029) - 3.25 * pow15(iss - 0.02);
    double ex = 8.22 * (av == 'N' ? 0.85 : av == 'A' ? 0.62 : av == 'L' ? 0.55 : 0.2) *
                (ac == 'L' ? 0.77 : 0.44) *
                (pr == 'N' ? 0.85 : pr == 'L' ? (changed ? 0.68 : 0.62) : (changed ? 0.5 : 0.27)) *
                (ui == 'N' ? 0.85 : 0.62);
    if (impact <= 0)
        return 0;
    double sum = (changed ? 1.08 : 1) * (impact + ex);
    int score = roundup(sum > 10 ? 10 : sum);
    return roundup(score / 10.0 * temporal);
}

static void score3(const Vec *v, CvssScore *out)
{
    char e = val(v, "E", 0), rl = val(v, "RL", 0), rc = val(v, "RC", 0);
    double temporal = (e == 'F' ? 0.97 : e == 'P' ? 0.94 : e == 'U' ? 0.91 : 1) *
                      (rl == 'W' ? 0.97 : rl == 'T' ? 0.96 : rl == 'O' ? 0.95 : 1) *
                      (rc == 'R' ? 0.96 : rc == 'U' ? 0.92 : 1);
    int env = 0;
    const CvssMetric *m = cvss_metrics(v->version);
    for (int i = 0; m[i].id; i++)
        env |= !m[i].base && v->v[i] && v->v[i] != 'X' && strcmp(m[i].id, "E") != 0 && strcmp(m[i].id, "RL") != 0 &&
               strcmp(m[i].id, "RC") != 0;
    out->base = v3_score(v, 0, 1);
    out->score = v3_score(v, env, temporal);
}

/* --- 4.0 ----------------------------------------------------------------- */

/* The scores of the MacroVectors in tenths, by EQ1 EQ2 EQ3 (a line), EQ4
 * (three groups), EQ5 and EQ6; -1: there is none. */
static const short MACRO[324] = {
    100,  99,  98,  95,  95,  92,  100,  96,  93,  87,  91,  81,   93,  90,  89,  80,  81,  68,   /* 000 */
     98,  95,  95,  92,  90,  84,   93,  92,  89,  81,  81,  65,   88,  80,  78,  70,  69,  48,   /* 001 */
     -1,  92,  -1,  82,  -1,  72,   -1,  79,  -1,  69,  -1,  50,   -1,  69,  -1,  55,  -1,  27,   /* 002 */
     99,  97,  95,  92,  92,  85,   95,  91,  90,  83,  84,  71,   92,  81,  82,  71,  72,  53,   /* 010 */
     95,  93,  92,  85,  85,  73,   92,  82,  80,  72,  70,  59,   84,  70,  71,  52,  50,  30,   /* 011 */
     -1,  86,  -1,  75,  -1,  52,   -1,  71,  -1,  52,  -1,  29,   -1,  63,  -1,  29,  -1,  17,   /* 012 */
     98,  95,  94,  87,  91,  81,   94,  89,  86,  74,  77,  64,   87,  75,  74,  63,  63,  49,   /* 100 */
     94,  89,  88,  77,  76,  67,   86,  76,  74,  58,  59,  50,   72,  57,  57,  52,  52,  25,   /* 101 */
     -1,  83,  -1,  70,  -1,  54,   -1,  65,  -1,  58,  -1,  26,   -1,  53,  -1,  21,  -1,  13,   /* 102 */
     95,  90,  88,  76,  76,  70,   90,  77,  75,  62,  61,  53,   77,  66,  68,  59,  52,  30,   /* 110 */
     89,  78,  76,  67,  62,  58,   74,  59,  57,  57,  47,  23,   61,  52,  57,  29,  24,  16,   /* 111 */
     -1,  71,  -1,  59,  -1,  30,   -1,  58,  -1,  26,  -1,  15,   -1,  23,  -1,  13,  -1,   6,   /* 112 */
     93,  87,  86,  72,  75,  58,   86,  74,  74,  61,  56,  34,   70,  54,  52,  40,  40,  22,   /* 200 */
     85,  75,  74,  55,  62,  51,   72,  57,  55,  41,  46,  19,   53,  36,  34,  19,  19,   8,   /* 201 */
     -1,  64,  -1,  51,  -1,  20,   -1,  47,  -1,  21,  -1,  11,   -1,  24,  -1,   9,  -1,   4,   /* 202 */
     88,  75,  73,  53,  60,  50,   73,  55,  59,  40,  41,  20,   54,  43,  45,  22,  20,  11,   /* 210 */
     75,  55,  58,  45,  40,  21,   61,  51,  48,  18,  20,   9,   46,  18,  17,   7,   8,   2,   /* 211 */
     -1,  53,  -1,  24,  -1,  14,   -1,  24,  -1,  12,  -1,   5,   -1,  10,  -1,   3,  -1,   1,   /* 212 */
};

static int macro(int a, int b, int c, int d, int e, int f)
{
    if (a > 2 || b > 1 || c > 2 || d > 2 || e > 2 || f > 1)
        return -1;
    return MACRO[((((a * 2 + b) * 3 + c) * 3 + d) * 3 + e) * 2 + f];
}

/* How far down the scale of its metric a value is. */
static int down(const char *scale, char c)
{
    const char *p = strchr(scale, c);
    return p ? (int)(p - scale) : 0;
}

/* The highest vectors of each set: the values of AV PR UI, AC AT, VC VI VA
 * CR IR AR (by EQ3, EQ6), SC SI SA. */
static const char *const MAX1[3][3] = { { "NNN" }, { "ANN", "NLN", "NNP" }, { "PNN", "ALP" } };
static const char *const MAX2[2][2] = { { "LN" }, { "HN", "LP" } };
static const char *const MAX36[3][2][5] = {
    { { "HHHHHH" }, { "HHLMMH", "HHHMMM" } },
    { { "LHHHHH", "HLHHHH" }, { "LHLHMH", "LHHHMM", "HLHMHM", "HLLMHH", "LLHHHM" } },
    { { NULL }, { "LLLHHH" } },
};
static const char *const MAX4[3][1] = { { "HSS" }, { "HHH" }, { "LLL" } };
static const int DEEP1[3] = { 1, 4, 5 }, DEEP2[2] = { 1, 2 }, DEEP36[3][2] = { { 7, 6 }, { 8, 8 }, { 10, 10 } },
                 DEEP4[3] = { 6, 5, 4 };

/* The distance of `have` from the first of `max` that is not below it in
 * any metric; -1 if there is none. */
static int distance(const char *const *max, size_t nmax, const char *const *scale, const char *have)
{
    for (size_t k = 0; k < nmax && max[k]; k++) {
        int sum = 0, ok = 1;
        for (size_t i = 0; have[i]; i++) {
            int d = down(scale[i], have[i]) - down(scale[i], max[k][i]);
            ok &= d >= 0;
            sum += d;
        }
        if (ok)
            return sum;
    }
    return -1;
}

static void score4(const Vec *v, CvssScore *out)
{
#define M(id) val(v, id, 1)
#define REQ(id) (val(v, id, 0) == 'X' ? 'H' : val(v, id, 0))
    char av = M("AV"), ac = M("AC"), at = M("AT"), pr = M("PR"), ui = M("UI"), vc = M("VC"), vi = M("VI"), va = M("VA"),
         sc = M("SC"), si = M("SI"), sa = M("SA"), e = val(v, "E", 0), cr = REQ("CR"), ir = REQ("IR"), ar = REQ("AR");
#undef M
#undef REQ
    out->base = -1;
    if (vc == 'N' && vi == 'N' && va == 'N' && sc == 'N' && si == 'N' && sa == 'N') {
        out->score = 0;
        return;
    }
    int n3 = (av == 'N') + (pr == 'N') + (ui == 'N');
    int q1 = n3 == 3 ? 0 : n3 && av != 'P' ? 1 : 2;
    int q2 = !(ac == 'L' && at == 'N');
    int q3 = vc == 'H' && vi == 'H' ? 0 : vc == 'H' || vi == 'H' || va == 'H' ? 1 : 2;
    int q4 = si == 'S' || sa == 'S' ? 0 : sc == 'H' || si == 'H' || sa == 'H' ? 1 : 2;
    int q5 = e == 'P' ? 1 : e == 'U' ? 2 : 0;
    int q6 = !((cr == 'H' && vc == 'H') || (ir == 'H' && vi == 'H') || (ar == 'H' && va == 'H'));
    int value = macro(q1, q2, q3, q4, q5, q6), low[5];
    low[0] = macro(q1 + 1, q2, q3, q4, q5, q6);
    low[1] = macro(q1, q2 + 1, q3, q4, q5, q6);
    if (q3 == 0 && q6 == 0) {
        int l = macro(q1, q2, q3, q4, q5, 1), r = macro(q1, q2, 1, q4, q5, q6);
        low[2] = l > r ? l : r;
    } else {
        low[2] = q3 == 1 && q6 == 0 ? macro(q1, q2, q3, q4, q5, 1) : q6 ? macro(q1, q2, q3 + 1, q4, q5, q6) : -1;
    }
    low[3] = macro(q1, q2, q3, q4 + 1, q5, q6);
    low[4] = macro(q1, q2, q3, q4, q5 + 1, q6);

    static const char *const S1[] = { "NALP", "NLH", "NPA" }, *const S2[] = { "LH", "NP" },
        *const S36[] = { "HLN", "HLN", "HLN", "HML", "HML", "HML" }, *const S4[] = { "SHLN", "SHLN", "SHLN" };
    char h1[] = { av, pr, ui, 0 }, h2[] = { ac, at, 0 }, h36[] = { vc, vi, va, cr, ir, ar, 0 }, h4[] = { sc, si, sa, 0 };
    int far[4] = { distance(MAX1[q1], 3, S1, h1), distance(MAX2[q2], 2, S2, h2), distance(MAX36[q3][q6], 5, S36, h36),
                   distance(MAX4[q4], 1, S4, h4) };
    int deep[4] = { DEEP1[q1], DEEP2[q2], DEEP36[q3][q6], DEEP4[q4] };
    /* the mean of the proportional distances, exactly: in 1/2520 of a tenth
     * (what 1 to 10 divide), so that a half is a half and rounds up */
    long long sum = 0, count = 0;
    for (int i = 0; i < 5; i++) {
        if (low[i] < 0)
            continue;
        count++;
        if (i < 4 && far[i] > 0)
            sum += (long long)(value - low[i]) * far[i] * (2520 / deep[i]);
    }
    count = count ? count : 1;
    long long whole = (long long)value * 2520 * count - sum, unit = 2520 * count;
    out->score = whole <= 0 ? 0 : (int)((whole * 2 + unit) / (unit * 2));
    out->score = out->score > 100 ? 100 : out->score;
}

int cvss_score(const char *s, CvssScore *out, char *err, size_t n)
{
    Vec v;
    memset(out, 0, sizeof *out);
    if (parse(s, &v, err, n) != 0)
        return -1;
    out->version = v.version;
    if (v.version == 40)
        score4(&v, out);
    else
        score3(&v, out);
    if (v.version == 40)
        out->base = out->score;
    return 0;
}

const char *cvss_severity(int t)
{
    return t >= 90 ? "critical" : t >= 70 ? "high" : t >= 40 ? "medium" : t > 0 ? "low" : "none";
}

void cvss_text(int t, char *out, size_t n)
{
    snprintf(out, n, "%d.%d", t / 10, t % 10);
}
