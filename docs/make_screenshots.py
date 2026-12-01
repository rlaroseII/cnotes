#!/usr/bin/env python3
"""Regenerates the README screenshots from the real program.

Builds a small demo vault, runs ./cnotes in a pseudo-terminal, sends keys,
reads the screen with pyte and draws it to PNG with Pillow.

    make && python3 docs/make_screenshots.py [--font path/to/Mono.ttf]

Needs: pip install pyte pillow. Any monospace TTF works; box-drawing lines are
drawn as shapes, so they join cleanly whatever the font.
"""
import argparse, fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte
import pyte.graphics
from PIL import Image, ImageDraw, ImageFont

# pyte does not track SGR 2 (faint); ncurses uses it for A_DIM. Record it in
# the otherwise unused italics flag and draw it as dimmed text.
pyte.graphics.TEXT[2] = "+italics"
pyte.graphics.TEXT[22] = "-italics"

COLS, ROWS = 100, 30
SCALE = 2                       # render at 2x for sharp text on HiDPI screens
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "screenshots")

# Dark palette (Tokyo Night). Keys are pyte's color names.
BG = "#1a1b26"
FG = "#c0caf5"
PALETTE = {
    "black": "#1a1b26", "red": "#f7768e", "green": "#9ece6a",
    "brown": "#e0af68", "yellow": "#e0af68", "blue": "#7aa2f7",
    "magenta": "#bb9af7", "cyan": "#7dcfff", "white": "#a9b1d6",
}
SEL_BG = "#33467c"
SEL_FG = "#e9ecff"
CHROME = "#16161e"
LINE = "#3b4261"

VAULT = {
    ".obsidian/daily-notes.json": '{"folder": "daily", "format": "YYYY-MM-DD"}\n',
    "Home.md": """# Home
Start here. Current work: [[Project Atlas]], and the [[Reading list]].
Daily notes live in `daily/`; templates in `templates/`.
#index
""",
    "Project Atlas.md": """---
status: active
owner: "[[Priya]]"
due: 2027-03-31
public: false
tags: [project, work]
aliases: [Atlas]
---
# Project Atlas
Rebuild the internal **service catalogue** as a static site.

## Goals
- One page per service, generated from *Markdown*
- Search that works offline, with no server
- Deadline: **end of Q1**, agreed in [[Meeting 2026-11-24]]

## Open questions
1. Hosting: see [[Static hosting options]]
2. Who owns the `services.yaml` schema?

> Keep it boring. Plain files first, tooling later.

Related: [[Reading list]], [[Design notes]] #planning
""",
    "Priya.md": """# Priya
Platform team. Owns the `services.yaml` schema for [[Project Atlas]].
#people
""",
    "Meeting 2026-11-24.md": """# Meeting 2026-11-24
Attendees: Dana, Luis, Priya

## Decisions
- [[Project Atlas]] ships as a static site
- Deadline stays at the end of Q1
- Priya drafts the `services.yaml` schema

## Follow-ups
- Compare [[Static hosting options]] before Friday
#meeting
""",
    "Static hosting options.md": """# Static hosting options
For [[Project Atlas]].

| Option        | Cost   | Notes                     |
|---------------|--------|---------------------------|
| Internal nginx| free   | we already run it         |
| Object store  | low    | needs a CDN in front      |

Pick before the deadline. #planning
""",
    "Reading list.md": """# Reading list
- **The Pragmatic Programmer**: chapter on plain text
- **A Philosophy of Software Design**: deep modules
- *How to Take Smart Notes*: why links beat folders

Used by [[Project Atlas]] and [[Home]].
""",
    "Ideas/Terminal tools.md": """# Terminal tools
Small, sharp tools that compose: `fzf`, `rg`, `jq`.
See [[Reading list]]. #ideas
""",
    "daily/2026-11-26.md": """# 2026-11-26
- [x] Draft goals for [[Project Atlas]]
- [ ] Read two chapters from the [[Reading list]]
""",
    "daily/2026-11-27.md": """# 2026-11-27

## Tasks
- [x] Review hosting notes: [[Static hosting options]]
- [ ] Confirm the deadline with Dana
- [ ] Update [[Project Atlas]] open questions

Created 08:30
""",
    "templates/Weekly review.md": """# {{title}}
Week of {{date:MMMM Do}}

## Done
## Next
""",
}


def build_vault(root):
    for rel, text in VAULT.items():
        path = os.path.join(root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)


class Term:
    """./cnotes in a pty, mirrored into a pyte screen."""

    def __init__(self, vault, conf):
        self.screen = pyte.Screen(COLS, ROWS)
        self.stream = pyte.ByteStream(self.screen)
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            # NCURSES_NO_UTF8_ACS: draw lines with Unicode box characters, which
            # pyte understands, rather than the VT100 line-drawing charset.
            os.environ.update(TERM="xterm-256color", LANG="C.UTF-8", LC_ALL="C.UTF-8",
                              NCURSES_NO_UTF8_ACS="1", CNOTES_CONFIG=conf, EDITOR="true")
            os.execv("./cnotes", ["./cnotes", vault])
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
        self.drain(1.0)

    def drain(self, t=0.3):
        while select.select([self.fd], [], [], t)[0]:
            try:
                data = os.read(self.fd, 65536)
            except OSError:
                return
            if not data:
                return
            self.stream.feed(data)

    def keys(self, s, pause=0.06):
        for ch in s:
            os.write(self.fd, ch.encode())
            self.drain(pause)
        self.drain(0.4)

    def close(self):
        os.write(self.fd, b"\x1bq")
        self.drain(0.5)
        os.waitpid(self.pid, 0)


def color(name, default):
    if name == "default":
        return default
    if name in PALETTE:
        return PALETTE[name]
    if len(name) == 6:                      # pyte gives 256-colour values as hex
        return "#" + name
    return default


def blend(a, b, t):
    """Mixes colour a toward colour b by t (0..1)."""
    pa = [int(a[i:i + 2], 16) for i in (1, 3, 5)]
    pb = [int(b[i:i + 2], 16) for i in (1, 3, 5)]
    return "#" + "".join("%02x" % round(x + (y - x) * t) for x, y in zip(pa, pb))


# Box-drawing characters as (up, down, left, right) arms.
BOX = {
    "─": (0, 0, 1, 1), "│": (1, 1, 0, 0), "┌": (0, 1, 0, 1), "┐": (0, 1, 1, 0),
    "└": (1, 0, 0, 1), "┘": (1, 0, 1, 0), "├": (1, 1, 0, 1), "┤": (1, 1, 1, 0),
    "┬": (0, 1, 1, 1), "┴": (1, 0, 1, 1), "┼": (1, 1, 1, 1),
}


def render(screen, path, title, font_path, bold_path):
    size = 15 * SCALE
    font = ImageFont.truetype(font_path, size)
    bold = ImageFont.truetype(bold_path, size) if bold_path else font
    cw = round(font.getlength("M"))
    asc, desc = font.getmetrics()
    ch = round((asc + desc) * 1.08)
    pad, bar, radius = 20 * SCALE, 34 * SCALE, 10 * SCALE

    w, h = COLS * cw + 2 * pad, ROWS * ch + 2 * pad + bar
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius, fill=BG)
    d.rounded_rectangle([0, 0, w - 1, bar + radius], radius, fill=CHROME)
    d.rectangle([0, bar, w - 1, bar + radius], fill=BG)
    for i, c in enumerate(("#f7768e", "#e0af68", "#9ece6a")):
        cx, cy, r = pad + i * 20 * SCALE, bar // 2, 6 * SCALE
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=c)
    tw = d.textlength(title, font=font)
    d.text(((w - tw) / 2, (bar - size) / 2 - 2), title, font=font, fill="#565f89")

    x0, y0 = pad, bar + pad
    lw = max(1, SCALE)
    for y in range(ROWS):
        line = screen.buffer[y]
        for x in range(COLS):
            c = line[x]
            fg = color(c.fg, FG)
            bg = color(c.bg, None)
            if c.italics:                   # faint (see the pyte patch above)
                fg = blend(fg, BG, 0.5)
            if c.reverse:                   # selection: soft blue, as themes do
                if c.fg == "default" and c.bg == "default":
                    fg, bg = SEL_FG, SEL_BG
                else:
                    fg, bg = (bg or BG), fg
            px, py = x0 + x * cw, y0 + y * ch
            if bg:
                d.rectangle([px, py, px + cw - 1, py + ch - 1], fill=bg)
            if c.data in BOX:
                up, down, left, right = BOX[c.data]
                mx, my = px + cw // 2, py + ch // 2
                col = LINE if fg == FG else fg
                if left:
                    d.rectangle([px, my - lw // 2, mx, my + (lw - 1) // 2], fill=col)
                if right:
                    d.rectangle([mx, my - lw // 2, px + cw, my + (lw - 1) // 2], fill=col)
                if up:
                    d.rectangle([mx - lw // 2, py, mx + (lw - 1) // 2, my], fill=col)
                if down:
                    d.rectangle([mx - lw // 2, my, mx + (lw - 1) // 2, py + ch], fill=col)
            elif c.data.strip():
                d.text((px, py + (ch - asc - desc) // 2), c.data,
                       font=bold if c.bold else font, fill=fg)
            if c.underscore:
                d.rectangle([px, py + ch - 3 * SCALE, px + cw, py + ch - 2 * SCALE], fill=fg)

    cursor = screen.cursor
    if not cursor.hidden and 0 <= cursor.y < ROWS:
        px, py = x0 + cursor.x * cw, y0 + cursor.y * ch
        d.rectangle([px, py, px + cw // 4, py + ch - 1], fill=FG)
    img.save(path, optimize=True)
    print("wrote", os.path.relpath(path))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", default="/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf")
    ap.add_argument("--bold-font", default=None)
    args = ap.parse_args()
    bold = args.bold_font
    if not bold:
        guess = args.font.replace("-Regular", "-Bold").replace("Mono.ttf", "Mono-Bold.ttf")
        bold = guess if os.path.exists(guess) and guess != args.font else None

    os.chdir(os.path.dirname(here))         # project root, where ./cnotes lives
    if not os.access("./cnotes", os.X_OK):
        sys.exit("build first: make")
    os.makedirs(OUT, exist_ok=True)
    tmp = tempfile.mkdtemp()
    vault = os.path.join(tmp, "notes")
    build_vault(vault)
    conf = os.path.join(tmp, "empty.conf")
    open(conf, "w").close()
    title = "cnotes ~/notes"

    shots = [
        # (file, keys) — keys run on a fresh start of the program
        ("main.png", "oatlas\r"),
        ("search.png", "/deadline\rjj"),
        ("switcher.png", "oea"),
        ("preview.png", "oatlas\r\x1b[C#:9-11\r"),
    ]
    for name, keys in shots:
        t = Term(vault, conf)
        t.keys(keys)
        render(t.screen, os.path.join(OUT, name), title, args.font, bold)
        t.close()
    shutil.rmtree(tmp)


if __name__ == "__main__":
    main()
