#!/usr/bin/env python3
"""The tutorial's practice vault, built from the guide: docs/GUIDE.md split
into a note per chapter (Guide/05 Link two notes.md, ...), its section links
made [[wikilinks]], with Previous / Next between chapters and a
"Start here" note listing them, plus the practice notes in
docs/tutorial/practice/. Written into src/tutorial_data.c, so an installed
cnotes carries it and needs no files of its own.

    python3 tools/tutorial_vault.py           write src/tutorial_data.c
    python3 tools/tutorial_vault.py --check   is it up to date? (tests)
    python3 tools/tutorial_vault.py --dir D   write the vault's files into D
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GUIDE = os.path.join(ROOT, "docs", "GUIDE.md")
PRACTICE = os.path.join(ROOT, "docs", "tutorial", "practice")
OUT = os.path.join(ROOT, "src", "tutorial_data.c")


def slug(title):
    """GitHub's anchor for a heading: lowercase, spaces to -, most punctuation dropped."""
    s = title.strip().lower()
    s = re.sub(r"[^\w\- ]", "", s)
    return s.replace(" ", "-")


def split_guide(text):
    """[(name, title, lines)]: the part before chapter 1, each '## ' chapter."""
    parts, cur, fence, last = [], ["00 Welcome", "Welcome", []], None, 0
    for line in text.split("\n"):
        m = re.match(r"^(`{3,}|~{3,})(.*)$", line)   # a fence, as CommonMark has it: a
        if m:                                       # ``` line with more ` after is inline
            run, rest = m.group(1), m.group(2)
            if fence is None and not (run[0] == "`" and "`" in rest):
                fence = run
            elif fence and run[0] == fence[0] and len(run) >= len(fence) and not rest.strip():
                fence = None
        if not fence and line.startswith("## "):
            title = line[3:].strip()
            if title == "The idea in one minute":
                cur[2].append(line)        # (part of the welcome)
                continue
            parts.append(cur)
            m = re.match(r"(\d+)\.\s+(.*)", title)
            if m:
                last = int(m.group(1))
                name = "%02d %s" % (last, m.group(2))
            elif last == 0:                 # (before chapter 1: with the welcome)
                name = "00 %s" % title
            else:                           # (after the chapters: numbered on)
                last += 1
                name = "%02d %s" % (last, title)
            cur = [name, title, [line]]
            continue
        cur[2].append(line)
    parts.append(cur)
    return [p for p in parts if any(l.strip() for l in p[2])]


def unwrap(lines):
    """Joins the guide's hard-wrapped lines into one per paragraph, list item
    or quote, so a note reflows to the preview's width (cnotes wraps by
    word). Code blocks, tables, headings and blank lines stay as they are."""
    out, fence = [], False
    for line in lines:
        if line.startswith("```"):
            fence = not fence
            out.append(line)
            continue
        if fence or not out:
            out.append(line)
            continue
        prev = out[-1]
        if (not prev.strip() or not line.strip() or prev.startswith(("#", "|", "```")) or
                prev.endswith("  ") or prev.strip() == "---" or line.strip() == "---" or
                re.match(r"^\*\*.*\*\*$", prev)):     # (a bold line is a title)
            out.append(line)
        elif line.startswith(">"):
            if prev.startswith(">") and line[1:].strip():
                out[-1] = prev.rstrip() + " " + line[1:].strip()
            else:
                out.append(line)
        elif prev.startswith(">") or re.match(r"^\s*([-*+] |\d+[.)] |#|\|)", line):
            out.append(line)
        else:
            out[-1] = prev.rstrip() + " " + line.strip()
    return out


def build():
    text = open(GUIDE, encoding="utf-8").read()
    parts = split_guide(text)
    # where every heading's anchor lives: (note name, heading or None)
    where = {}
    for name, title, lines in parts:
        fence = False
        for l in lines:
            if l.startswith("```"):
                fence = not fence
            m = None if fence else re.match(r"(#{2,4})\s+(.*)", l)
            if m:
                h = m.group(2).strip()
                where.setdefault(slug(h), (name, None if m.group(1) == "##" else h))
    def relink(line):
        def one(m):
            words, anchor = m.group(1), m.group(2)
            if anchor not in where:
                return m.group(0)
            note, head = where[anchor]
            target = "Guide/" + note + ("#" + head if head else "")
            return "[[%s|%s]]" % (target, words)
        return re.sub(r"\[([^\]]+)\]\(#([^)]+)\)", one, line)
    files = []
    names = [p[0] for p in parts]
    for i, (name, title, lines) in enumerate(parts):
        body = unwrap([relink(l) for l in lines])
        nav = []
        if i > 0:
            nav.append("Previous: [[Guide/%s]]" % names[i - 1])
        if i + 1 < len(parts):
            nav.append("Next: [[Guide/%s]]" % names[i + 1])
        nav.append("All chapters: [[Start here]]")
        head = ["---", "tags: [guide]", "---", ""]
        if body and body[0].startswith("# "):
            pass                            # (the guide's own title)
        elif not body or not body[0].startswith("## "):
            body = ["# " + title, ""] + body
        else:
            body[0] = "# " + body[0][3:]
        files.append(("Guide/%s.md" % name,
                      "\n".join(head + body).rstrip() + "\n\n---\n" + " · ".join(nav) + "\n"))
    toc = ["# Start here", "",
           "This is the cnotes guide, a note per chapter, and the practice notes of "
           "the tutorial (`cnotes tutorial`). Follow a link with Enter in the Links "
           "pane (bottom right), and Backspace to come back.", ""]
    toc += ["- [[Guide/%s]]" % n for n in names]
    toc += ["", "Practice notes: [[Reading practice]], [[Links practice]], [[Groceries]], "
            "[[Soup]], [[Pancakes]].", ""]
    files.append(("Start here.md", "\n".join(toc)))
    for dirpath, _, fs in sorted(os.walk(PRACTICE)):
        for f in sorted(fs):
            full = os.path.join(dirpath, f)
            files.append((os.path.relpath(full, PRACTICE), open(full, encoding="utf-8").read()))
    return files


def c_string(line):
    out = []
    for b in line.encode("utf-8"):
        c = chr(b)
        if c == "\\":
            out.append("\\\\")
        elif c == '"':
            out.append('\\"')
        elif c == "\n":
            out.append("\\n")
        elif c == "\t":
            out.append("\\t")
        elif 0x20 <= b < 0x7f:
            out.append(c)
        else:
            out.append("\\%03o" % b)
    return '"' + "".join(out) + '"'


def to_c(files):
    out = ["/* Generated by tools/tutorial_vault.py from docs/GUIDE.md and",
           " * docs/tutorial/practice/: do not edit. The tutorial's practice vault. */",
           '#include "tutorial.h"', ""]
    for i, (path, text) in enumerate(files):
        out.append("static const char *const F%d[] = {" % i)
        for line in text.splitlines(keepends=True):
            out.append("    " + c_string(line) + ",")
        out.append("    0")
        out.append("};")
    out.append("")
    out.append("const TutorialFile TUTORIAL_FILES[] = {")
    for i, (path, _) in enumerate(files):
        out.append("    { %s, F%d }," % (c_string(path), i))
    out.append("    { 0, 0 }")
    out.append("};")
    return "\n".join(out) + "\n"


def main():
    files = build()
    if "--dir" in sys.argv:
        d = sys.argv[sys.argv.index("--dir") + 1]
        for path, text in files:
            full = os.path.join(d, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            open(full, "w", encoding="utf-8").write(text)
        return 0
    src = to_c(files)
    if "--check" in sys.argv:
        now = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        if now != src:
            print("tutorial: src/tutorial_data.c is out of date: python3 tools/tutorial_vault.py")
            return 1
        print("tutorial: the practice vault matches the guide (%d notes)" % len(files))
        return 0
    open(OUT, "w", encoding="utf-8").write(src)
    print("wrote %s: %d notes" % (os.path.relpath(OUT, ROOT), len(files)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
