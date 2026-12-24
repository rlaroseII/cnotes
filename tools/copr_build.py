#!/usr/bin/env python3
"""Builds a source RPM in COPR, and says why when it fails.

    python3 tools/copr_build.py PROJECT cnotes-1.3.0-1.src.rpm

`copr-cli build` says only "failed". This asks COPR which targets failed and
prints the end of each one's build log, so that the reason is in the job's own
output. Needs copr-cli with its token in ~/.config/copr. The exit status is
copr-cli's. Used by .github/workflows/release.yml and copr.yml."""
import gzip, json, os, re, subprocess, sys, urllib.parse, urllib.request

URL = os.environ.get("COPR_URL", "https://copr.fedorainfracloud.org")
TAIL = 150          # lines of a failed target's log
actions = bool(os.environ.get("GITHUB_ACTIONS"))


def get(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        data = r.read()
    return gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data


def log_of(result_url):
    """The target's build log, or the machine's if it did not get that far."""
    why = "it has no results"
    for name in ("builder-live.log.gz", "builder-live.log", "build.log.gz", "backend.log.gz") if result_url else ():
        try:
            return name, get(result_url.rstrip("/") + "/" + name).decode("utf-8", "replace")
        except OSError as e:
            why = str(e)
    return "", why


def explain(build):
    try:
        targets = json.loads(get("%s/api_3/build-chroot/list?%s" % (URL, urllib.parse.urlencode({"build_id": build}))))["items"]
    except (OSError, ValueError, KeyError) as e:
        print("cannot ask COPR about build %s: %s" % (build, e))
        return
    print("\nBuild %s, by target:" % build)
    for t in targets:
        print("  %-10s %s" % (t.get("state"), t.get("name")))
    if not any(t.get("state") == "failed" for t in targets):
        print("  no target failed, so the source RPM itself was refused: %s/coprs/build/%s" % (URL, build))
    for t in targets:
        if t.get("state") != "failed":
            continue
        name, log = log_of(t.get("result_url"))
        lines = log.splitlines()
        # what a failing test, compiler, linker or rpmbuild says
        why = [l for l in lines if re.search(r"^FAIL|\berror: |Error \d+$|undefined reference|No matching package|Could not resolve", l)]
        print("%s%s: the end of %s" % ("::group::" if actions else "\n", t["name"], name or "nothing"))
        print("\n".join(lines[-TAIL:]))
        if actions:
            print("::endgroup::")
            print("::error title=COPR %s::%s" % (t["name"], (why or lines[-1:] or ["no log"])[0][:300]))
        else:
            print("%s failed: %s" % (t["name"], (why or lines[-1:] or ["no log"])[0][:300]))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    p = subprocess.Popen(["copr-cli", "build"] + sys.argv[1:], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    builds = []
    for line in p.stdout:
        print(line, end="", flush=True)
        m = re.match(r"Created builds: ([\d ]+)", line)
        if m:
            builds += m.group(1).split()
    rc = p.wait()
    if rc:
        for b in builds:
            explain(b)
    sys.stdout.flush()
    sys.exit(rc)


if __name__ == "__main__":
    main()
