#!/usr/bin/env python3
"""The shape of every cnotes --json output: field names and value types,
one line per path. tests/stable/json-shape.txt holds the promised shape;
docs/STABILITY.md says what may change.

    python3 tools/json_shape.py ./cnotes            print the shape
    python3 tools/json_shape.py ./cnotes --check    compare with the file
"""
import json, os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GOLDEN = os.path.join(ROOT, "tests", "stable", "json-shape.txt")

# command line -> name. Run on a copy of sample-vault; the changing ones
# use --dry-run or act on the copy.
COMMANDS = [
    ("list", ["list"]), ("search", ["search", "idea"]), ("links", ["links", "Index"]),
    ("backlinks", ["backlinks", "Ideas"]), ("mentions", ["mentions", "Ideas"]),
    ("headings", ["headings", "Markdown"]), ("tags", ["tags"]),
    ("properties", ["properties"]), ("properties NOTE", ["properties", "Frontmatter"]),
    ("check", ["check"]), ("tasks", ["tasks", "--all"]), ("config", ["config"]),
    ("ssh", ["ssh"]), ("new", ["new", "Shape test"]), ("daily", ["daily"]),
    ("rename", ["rename", "Ideas", "Ideas 2", "--dry-run"]),
    ("rename-property", ["rename-property", "status", "state", "--dry-run"]),
    ("delete", ["delete", "Shape test"]), ("trash", ["trash"]),
    ("restore", ["restore", "Shape test"]), ("done", ["done", "Chores", "1"]),
    ("status", ["status"]), ("inventory", ["inventory"]),
    ("subnet", ["subnet", "10.0.0.0/22", "2001:db8::/64"]),
    ("subnet --split", ["subnet", "10.0.0.0/22", "--split", "24"]),
    ("log", ["log", "--ticket", "77", "--spent", "5m", "shape"]),
    ("ticket", ["ticket", "77"]), ("tickets", ["tickets", "--all"]),
    ("snip", ["snip"]),
    ("backups", ["backups"]), ("table", ["table", "hosts"]),
    ("timesheet", ["timesheet", "--from", "2026-01-01", "--to", "2026-01-07"]),
    ("handoff", ["handoff"]),
    ("changes", ["changes", "--all"]),
]

def kind(v):
    return {dict: "object", list: "array", str: "string", bool: "bool",
            type(None): "null"}.get(type(v), "number")

def shape(v, path, out):
    out.add("%s %s" % (path or ".", kind(v)))
    if isinstance(v, dict):
        for k, x in v.items():
            shape(x, path + "." + k, out)
    elif isinstance(v, list):
        for x in v:
            shape(x, path + "[]", out)

def collect(cnotes):
    tmp = tempfile.mkdtemp()
    try:
        vault = os.path.join(tmp, "v")
        shutil.copytree(os.path.join(ROOT, "sample-vault"), vault)
        open(os.path.join(vault, "Chores.md"), "w").write(
            "- [ ] Water plants [due:: 2026-11-30] [repeat:: every week]\n")
        os.makedirs(os.path.join(vault, "hosts"))       # for status and inventory
        open(os.path.join(vault, "hosts", "lo.md"), "w").write(
            "---\nhost: 127.0.0.1\nport: 1\nmodel: test\ntags: [lab]\n---\n")
        conf = os.path.join(tmp, "conf")
        open(conf, "w").write("")
        env = dict(os.environ, CNOTES_CONFIG=conf, HOME=tmp, TZ="UTC",
                   CNOTES_NOW="1796047500", XDG_CONFIG_HOME=tmp)
        env.pop("CNOTES_VAULT", None)
        lines = []
        for name, cmd in COMMANDS:
            r = subprocess.run([cnotes, "--vault", vault] + cmd + ["--json"],
                               env=env, capture_output=True, text=True)
            try:
                data = json.loads(r.stdout)
            except ValueError:
                sys.exit("cnotes %s --json: not JSON (exit %d): %r %r"
                         % (" ".join(cmd), r.returncode, r.stdout[:200], r.stderr[:200]))
            s = set()
            shape(data, "", s)
            lines += ["%s: %s" % (name, x) for x in sorted(s)]
        return "\n".join(lines) + "\n"
    finally:
        shutil.rmtree(tmp)

if __name__ == "__main__":
    got = collect(os.path.abspath(sys.argv[1]))
    if "--check" not in sys.argv:
        sys.stdout.write(got)
        sys.exit(0)
    want = open(GOLDEN).read()
    gone = sorted(set(want.splitlines()) - set(got.splitlines()))
    new = sorted(set(got.splitlines()) - set(want.splitlines()))
    for l in gone:
        print("GONE  " + l)
    for l in new:
        print("new   " + l)
    if gone:
        print("json: a promised field changed or went away (docs/STABILITY.md)")
        sys.exit(1)
    print("json: the promised shape holds" + (" (%d new fields: add them to %s)"
          % (len(new), os.path.relpath(GOLDEN, ROOT)) if new else ""))
