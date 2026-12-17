/*
 * cnotes attach NOTE FILE... (or --clipboard): copies the files (or the
 * clipboard's picture) into the vault's attachment folder and links them
 * at the end of the note. --print only copies them and prints the links
 * (the Vim plugin puts them where the cursor is); --dry-run says what it
 * would do; --json as data.
 */
#define _XOPEN_SOURCE 700
#include "attach.h"
#include "cli.h"
#include "help.h"
#include "json.h"
#include "ops.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *from;             /* the file, or "clipboard" */
    char rel[1024];         /* where it is in the vault */
    int copied;
    Buf link;
} Put;

int cmd_attach(const Ctx *c, const Vault *v)
{
    if (c->argc < 1 || (c->argc < 2 && !c->clipboard)) {
        fprintf(stderr, "usage: cnotes attach NOTE FILE...   (files into the vault, linked in "
                "the note)\n"
                "       cnotes attach NOTE --clipboard  (the clipboard's picture or files)\n"
                "       --print: copy them and print the links, the note left alone; "
                "--dry-run; --json\n");
        return 2;
    }
    long idx = vault_find_rel(v, c->argv[0]);
    if (idx < 0)
        idx = vault_resolve(v, c->argv[0]);
    if (idx < 0) {
        fprintf(stderr, "cnotes: no note named '%s'\n", c->argv[0]);
        return 1;
    }
    const Note *note = &v->notes[idx];
    char folder[1024], err[600] = "";
    attach_folder(c->set, note->rel, folder, sizeof folder);

    StrVec files = {0};
    ClipGot got;
    memset(&got, 0, sizeof got);
    int picture = 0;
    for (int i = 1; i < c->argc; i++)
        sv_push(&files, xstrdup(c->argv[i]));
    if (c->clipboard) {
        int k = attach_clipboard(&got, err, sizeof err);
        if (k <= 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            sv_free(&files);
            attach_clip_free(&got);
            return 1;
        }
        picture = k == 1;
        for (size_t i = 0; i < got.files.len; i++)
            sv_push(&files, xstrdup(got.files.items[i]));
    }

    size_t n = files.len + (size_t)picture;
    Put *put = xmalloc((n ? n : 1) * sizeof *put);
    memset(put, 0, (n ? n : 1) * sizeof *put);
    int rc = 0;
    for (size_t i = 0; i < n && rc == 0; i++) {
        Put *p = &put[i];
        if (picture && i == 0) {
            char name[128];
            attach_paste_name(cn_now(), got.ext, name, sizeof name);
            p->from = xstrdup("clipboard");
            rc = attach_put(v, folder, name, NULL, got.data.s, got.data.len, c->dry, p->rel,
                            sizeof p->rel, &p->copied, err, sizeof err);
        } else {
            const char *src = files.items[i - (size_t)picture];
            p->from = xstrdup(src);
            rc = attach_put(v, folder, src, src, NULL, 0, c->dry, p->rel, sizeof p->rel,
                            &p->copied, err, sizeof err);
        }
        if (rc == 0)
            attach_link(v, note->rel, p->rel, c->set->markdown_links, &p->link);
    }
    size_t first = 0, last = 0;
    if (rc == 0 && !c->print && !c->dry) {  /* the links, at the end of the note */
        Buf lines = {0};
        for (size_t i = 0; i < n; i++) {
            if (i)
                buf_adds(&lines, "\n");
            buf_adds(&lines, put[i].link.s);
        }
        char *text = read_file(note->path);
        char why[300] = "";
        char *with = help_insert(text ? text : "", lines.s, &first, &last, why, sizeof why);
        if (!with || write_file_atomic(note->path, with, strlen(with)) != 0) {
            snprintf(err, sizeof err, "could not write %s", note->path);
            rc = -1;
        }
        free(with);
        free(text);
        buf_free(&lines);
    }
    if (rc != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
    } else if (c->json) {
        putchar('[');
        for (size_t i = 0; i < n; i++) {
            fputs(i ? ",{\"from\":" : "{\"from\":", stdout);
            json_put_str(stdout, put[i].from);
            fputs(",\"saved_as\":", stdout);
            json_put_str(stdout, put[i].rel);
            printf(",\"copied\":%s,\"link\":", put[i].copied ? "true" : "false");
            json_put_str(stdout, put[i].link.s);
            fputs(",\"note\":", stdout);
            json_put_str(stdout, note->rel);
            if (!c->print && !c->dry)
                printf(",\"line\":%zu}", first + i);
            else
                fputs(",\"line\":null}", stdout);
        }
        printf("]\n");
    } else if (c->print) {
        for (size_t i = 0; i < n; i++)
            printf("%s\n", put[i].link.s);
    } else {
        for (size_t i = 0; i < n; i++)
            printf("%s %s as %s: %s%s\n", c->dry ? "would attach" : "attached", put[i].from,
                   put[i].rel, put[i].link.s, put[i].copied ? "" : " (it was there already)");
        if (!c->dry && last > first)
            printf("linked in %s, lines %zu-%zu\n", note->rel, first, last);
        else if (!c->dry)
            printf("linked in %s, line %zu\n", note->rel, first);
    }
    for (size_t i = 0; i < n; i++) {
        free(put[i].from);
        buf_free(&put[i].link);
    }
    free(put);
    sv_free(&files);
    attach_clip_free(&got);
    return rc ? 1 : 0;
}
