#ifndef ATTACH_H
#define ATTACH_H

/*
 * Attachments: pictures and other files kept in the vault and linked from
 * notes. Where they go (the attachment_folder setting, or Obsidian's own),
 * copying one in under a name of its own, the link to write, the picture
 * on the clipboard, a picture's kind and size, and the files named by text
 * pasted into the terminal.
 */
#include <stddef.h>
#include <time.h>

#include "config.h"
#include "util.h"
#include "vault.h"

/* The folder, vault-relative ("" for the top), that a file attached to
 * note `note_rel` goes in. attachment_folder (or Obsidian's "Default
 * location for new attachments") says: "/" the top, "./" the note's own
 * folder, "./sub" a folder in it, anything else that folder. Unset: the top
 * in an Obsidian vault (as Obsidian does), else "attachments". */
void attach_folder(const Settings *s, const char *note_rel, char *out, size_t n);

/* A picture's kind ("PNG", "JPEG", "GIF", "WebP", "BMP", "SVG") and size in
 * pixels (0 if the kind does not say, as SVG), from its first bytes.
 * 1: a picture; 0: not one. */
int attach_image_mem(const unsigned char *p, size_t n, char *kind, size_t kn, int *w, int *h);
/* The same for a file (-1: it cannot be read). */
int attach_image_file(const char *path, char *kind, size_t kn, int *w, int *h);

/* Is a file of this name shown in place by Obsidian (![[...]]): a picture,
 * a PDF, sound or video? Else it is linked ([[...]]). */
int attach_is_embedded(const char *name);

/* `name` made safe for a file name and a link: a path's last part, with
 * the characters links use ([ ] # ^ | \) and control characters as "-". */
void attach_clean_name(const char *name, char *out, size_t n);

/*
 * Puts a file into folder `folder` of the vault (made if need be) under
 * `name`, or "name 1.ext", "name 2.ext"... if that is taken by a different
 * file; an identical file already there is used as it is. The bytes are
 * `data` (len), or the file at `src` when data is NULL; a file already in
 * the vault is not copied. Its vault-relative name goes in rel_out and
 * *copied says whether anything was written. dry_run: only says where.
 * 0, or -1 with the reason in err.
 */
int attach_put(const Vault *v, const char *folder, const char *name, const char *src,
               const void *data, size_t len, int dry_run, char *rel_out, size_t rn,
               int *copied, char *err, size_t en);

/* The link to the vault's file `rel` for note `note_rel`: ![[name.png]]
 * (its path when another file has the same name), [[file.zip]] for what is
 * not shown in place; with markdown, ![](path%20from%20the%20note.png). */
void attach_link(const Vault *v, const char *note_rel, const char *rel, int markdown, Buf *out);

/* "Pasted image 20261217143012.png", as Obsidian names a pasted picture. */
void attach_paste_name(time_t now, const char *ext, char *out, size_t n);

/* What the clipboard holds: a picture (its bytes and extension), or files
 * (their paths, from a file manager's Copy). */
typedef struct {
    Buf data;
    char ext[8];
    StrVec files;
    char via[40];       /* what read it: wl-paste, xclip, PowerShell, pngpaste */
} ClipGot;

/* Reads it with wl-paste (Wayland), xclip (X11), PowerShell (WSL) or
 * pngpaste (macOS). 1: a picture; 2: files; 0: neither (err says what it
 * holds); -1: nothing here can read it (err says what to install). */
int attach_clipboard(ClipGot *got, char *err, size_t en);
void attach_clip_free(ClipGot *got);

/*
 * The files named by text pasted into the terminal: a path a line (or
 * 'quoted' ones on a line, as a file dropped on GNOME Terminal), file://
 * URIs, \-escaped spaces, ~/, and C:\ paths under WSL (wslpath). 1 if
 * every one is a file that exists (their absolute paths in out), else 0.
 */
int attach_pasted_paths(const char *text, StrVec *out);

/* Base64 (standard alphabet; spaces and newlines skipped) into out.
 * 0, or -1 on anything else. */
int attach_base64(const char *in, Buf *out);

#endif
