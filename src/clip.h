#ifndef CLIP_H
#define CLIP_H
/* The system clipboard, for the UI and the command line alike. */
#include "config.h"
#include "util.h"

/* Is `prog` an executable on $PATH? */
int cn_on_path(const char *prog);

/* Puts `text` on the clipboard: the clipboard setting, else wl-copy
 * (Wayland), xclip or xsel (X11), pbcopy (macOS). Returns 0 and sets *via
 * to what took it, or -1 if none did (*via: what was tried, or NULL). The
 * terminal's own clipboard (OSC 52) is the caller's last resort. */
int cn_clip_copy(const Settings *s, const char *text, const char **via);

/* Copies `text`, then in a detached child empties the clipboard after
 * `seconds` if it still holds `text`. 0 (with *via set to what copied it),
 * or -1 if nothing could. */
int cn_clip_hold(const Settings *s, const char *text, int seconds, const char **via);

/* The OSC 52 sequence that asks the terminal to take `text`. */
void cn_clip_osc52(const char *text, Buf *out);

#endif
