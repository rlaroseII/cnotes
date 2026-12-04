/*
 * Secrets by reference: which program a password manager answers through,
 * and with what words. No I/O here: cli_secret.c runs them.
 */
#include "secrets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


const char *secret_kinds(void)
{
    return "pass, keepassxc, bw, op, secret-tool";
}

static const char *after(const char *ref, const char *kind)
{
    size_t n = strlen(kind);
    return !strncmp(ref, kind, n) && ref[n] == ':' ? ref + n + 1 : NULL;
}

const char *secret_program(const char *ref)
{
    if (!ref)
        return NULL;
    if (after(ref, "pass"))
        return "pass";
    if (after(ref, "keepassxc"))
        return "keepassxc-cli";
    if (after(ref, "bw"))
        return "bw";
    if (after(ref, "op"))
        return "op";
    if (after(ref, "secret-tool"))
        return "secret-tool";
    return NULL;
}

/* A value a program takes as one argument: not empty, no control bytes, and
 * not starting with '-' (it would be read as an option). */
static int value_ok(const char *v)
{
    if (!*v || *v == '-' || strlen(v) > 512)
        return 0;
    for (const unsigned char *p = (const unsigned char *)v; *p; p++)
        if (*p < 0x20 || *p == 0x7f)
            return 0;
    return 1;
}

static void push(StrVec *v, const char *s)
{
    sv_push(v, xstrdup(s));
}

int secret_argv(const char *ref, const char *kdbx, StrVec *out, char *err, size_t errlen)
{
    const char *v;
    size_t start = out->len;
    if (!ref || !*ref) {
        snprintf(err, errlen, "no secret: set one, as secret: pass:network/sw01");
        return -1;
    }
    if ((v = after(ref, "pass"))) {
        if (!value_ok(v))
            goto bad;
        push(out, "pass");
        push(out, "show");
        push(out, v);
    } else if ((v = after(ref, "keepassxc"))) {
        if (!value_ok(v))
            goto bad;
        if (!kdbx || !*kdbx) {
            snprintf(err, errlen, "keepassxc: say which database in the settings "
                     "(keepassxc_database = ~/Passwords.kdbx)");
            return -1;
        }
        if (*kdbx == '-' || !value_ok(kdbx)) {
            snprintf(err, errlen, "keepassxc_database is not a file name: %s", kdbx);
            return -1;
        }
        push(out, "keepassxc-cli");
        push(out, "show");                  /* (its "Enter password to unlock" on the
                                               terminal: not -q, which hides it) */
        push(out, "-s");                    /* (show the protected field) */
        push(out, "-a");
        push(out, "password");
        push(out, kdbx);
        push(out, v);
    } else if ((v = after(ref, "bw"))) {
        if (!value_ok(v))
            goto bad;
        push(out, "bw");
        push(out, "get");
        push(out, "password");
        push(out, v);
    } else if ((v = after(ref, "op"))) {
        if (!value_ok(v))
            goto bad;
        push(out, "op");
        push(out, "read");
        if (strstr(v, "://")) {
            if (strncmp(v, "op://", 5) != 0)
                goto bad;
            push(out, v);
        } else {
            Buf b = {0};
            buf_adds(&b, "op://");
            buf_adds(&b, v);
            int slashes = 0;
            for (const char *p = v; *p; p++)
                slashes += *p == '/';
            if (slashes == 1)               /* VAULT/ITEM: its password */
                buf_adds(&b, "/password");
            sv_push(out, buf_take(&b));
        }
    } else if ((v = after(ref, "secret-tool"))) {
        if (!value_ok(v))
            goto bad;
        push(out, "secret-tool");
        push(out, "lookup");
        char *words = xstrdup(v);
        size_t n = 0;
        for (char *t = strtok(words, " \t"); t; t = strtok(NULL, " \t"), n++) {
            if (*t == '-') {
                free(words);
                goto bad;
            }
            push(out, t);
        }
        free(words);
        if (n == 0 || n % 2) {
            snprintf(err, errlen, "secret-tool: give attribute and value pairs "
                     "(secret-tool:service sw01 user admin)");
            goto undo;
        }
    } else {
        const char *colon = strchr(ref, ':');
        snprintf(err, errlen, "secret: '%.*s' is not one of %s (as pass:network/sw01)",
                 colon ? (int)(colon - ref) : (int)strlen(ref) > 40 ? 40 : (int)strlen(ref),
                 ref, secret_kinds());
        return -1;
    }
    return 0;
bad:
    snprintf(err, errlen, "secret: '%.60s' is not a name its program can take", ref);
undo:
    while (out->len > start)
        free(out->items[--out->len]);
    return -1;
}

int secret_first_line(const char *out, size_t len, char *buf, size_t n)
{
    size_t k = 0;
    while (k < len && out[k] != '\n' && out[k] != '\r')
        k++;
    if (k == 0 || k >= n)
        return -1;
    memcpy(buf, out, k);
    buf[k] = '\0';
    return 0;
}

int secret_prompt_is_password(const char *prompt)
{
    if (!prompt)
        return 0;
    if (str_istr(prompt, "passphrase") || str_istr(prompt, "yes/no") ||
        str_istr(prompt, "verification") || str_istr(prompt, "code") ||
        str_istr(prompt, "otp") || str_istr(prompt, "token"))
        return 0;
    return str_istr(prompt, "password") != NULL;
}

void secret_wipe(void *p, size_t n)
{
    volatile unsigned char *q = p;
    while (n--)
        *q++ = 0;
}
