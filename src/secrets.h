#ifndef SECRETS_H
#define SECRETS_H
/* A host's password, kept in a password manager and never by cnotes: a
 * note says where it is (secret: pass:network/sw01), and the manager's own
 * program hands it over when it is needed. */
#include "util.h"

/* The kinds of reference, for messages: "pass, keepassxc, bw, op, secret-tool". */
const char *secret_kinds(void);

/* The argv that prints the secret on its first line of output, for
 * `ref`: pass:PATH, keepassxc:ENTRY (from the database `kdbx`), bw:ITEM,
 * op:VAULT/ITEM/FIELD (or op://...), secret-tool:ATTR VALUE [ATTR VALUE...].
 * 0, or -1 with err set (an unknown kind, an empty or odd value, no kdbx
 * for keepassxc). */
int secret_argv(const char *ref, const char *kdbx, StrVec *out, char *err, size_t errlen);

/* Its program (pass, keepassxc-cli, bw, op, secret-tool), or NULL. */
const char *secret_program(const char *ref);

/* The first line of `out`, len bytes, as the secret: into buf (n bytes), the
 * line's end dropped. 0, or -1 if it is empty or too long. */
int secret_first_line(const char *out, size_t len, char *buf, size_t n);

/* Does an ssh prompt ask for the login's password (not a key's passphrase,
 * a host key's yes/no, or a one-time code)? */
int secret_prompt_is_password(const char *prompt);

/* Overwrites n bytes, so the compiler cannot leave the secret behind. */
void secret_wipe(void *p, size_t n);

#endif
