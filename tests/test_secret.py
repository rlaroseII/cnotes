#!/usr/bin/env python3
"""Passwords from a password manager: a host note's secret: (pass, keepassxc,
bw, op, secret-tool) and what it is checked for; cnotes secret --check; the
clipboard for 30 seconds, then emptied if it still holds the password; and,
as root with sshd, a session that logs in with the password from pass by
ssh's askpass (never typed into tmux: not in the pane's history), a wrong
one handed to the person after one try, a host key's question left to them,
and KeePassXC's master password asked on the session's terminal.
From the project root, after `make debug`: python3 tests/test_secret.py
(needs pass and gpg; tmux, sshd, Xvfb and xclip, keepassxc-cli for the rest)"""
import os, secrets, shutil, socket, subprocess, sys, tempfile, time

if not (shutil.which("pass") and shutil.which("gpg")):
    print("secret: pass or gpg not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
os.chmod(tmp, 0o755)
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts"))
conf = os.path.join(tmp, "conf")
gnupg = os.path.join(tmp, "gnupg")
os.makedirs(gnupg, mode=0o700)
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf, HOME=tmp,
           XDG_STATE_HOME=os.path.join(tmp, "state"), XDG_RUNTIME_DIR=tmp, LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", GNUPGHOME=gnupg,
           PASSWORD_STORE_DIR=os.path.join(tmp, "store"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("TMUX", "TMUX_PANE", "WAYLAND_DISPLAY", "DISPLAY", "CNOTES_VAULT", "CNOTES_ASKPASS",
          "SSH_ASKPASS"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])
password = "Pw-" + secrets.token_hex(8)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def run(*args, stdin=None, e=None):
    p = subprocess.run([cnotes] + list(args), env=e or env, capture_output=True, text=True,
                       input=stdin, stdin=None if stdin is not None else subprocess.DEVNULL,
                       cwd=tmp)
    return p.returncode, p.stdout, p.stderr

def note(name, props):
    open(os.path.join(vault, "hosts", name + ".md"), "w").write(
        "---\n" + "".join("%s: %s\n" % kv for kv in props) + "---\n# %s\n" % name)

def sh(*a, **k):
    return subprocess.run(list(a), env=env, capture_output=True, text=True, **k)

sh("gpg", "--batch", "--pinentry-mode", "loopback", "--passphrase", "", "--quick-gen-key",
   "cnotes test <t@t>", "default", "default", "never")
sh("pass", "init", "cnotes test <t@t>")
sh("pass", "insert", "-m", "lab/box", input=password + "\nuser: tester\n")

# --- the note's secret: checked --------------------------------------------------------------
open(conf, "w").write("vault = %s\n" % vault)
note("box", [("host", "tester@127.0.0.1"), ("secret", "pass:lab/box")])
note("gone", [("host", "tester@127.0.0.1"), ("secret", "pass:lab/nothere")])
note("plain", [("host", "tester@127.0.0.1")])
note("odd", [("host", "x"), ("secret", "gopass:lab/box")])
note("dash", [("host", "x"), ("secret", "pass:-x")])
note("kp", [("host", "x"), ("secret", "keepassxc:box")])

rc, out, err = run("secret", "box", "--check")
check("--check: pass has it", rc == 0 and "pass has its password" in out and password not in out,
      (rc, out, err))
rc, out, err = run("secret", "gone", "--check")
check("--check: not in the store", rc == 1 and "pass gave no password" in err, (rc, out, err))
rc, out, err = run("secret", "plain")
check("a note with no secret: says how", rc == 2 and "secret: pass:network/plain" in err, err)
rc, out, err = run("secret", "odd")
check("an unknown kind is named", rc == 2 and "'gopass' is not one of pass, keepassxc" in err, err)
rc, out, err = run("secret", "dash")
check("a value like an option is refused", rc == 2 and "not a name its program can take" in err,
      err)
rc, out, err = run("secret", "kp", "--check")
check("keepassxc with no database: the setting named", rc == 1 and "keepassxc_database" in err,
      err)
rc, out, err = run("connect", "--dry-run", "box")
check("connect --dry-run: ssh asks cnotes, the reference only",
      "'SSH_ASKPASS_REQUIRE=force' 'CNOTES_ASKPASS=pass:lab/box' 'ssh'" in out and
      password not in out, out)
rc, out, err = run("sftp", "--dry-run", "box")
check("sftp too", "'CNOTES_ASKPASS=pass:lab/box' 'sftp'" in out, out)
rc, out, err = run("connect", "--dry-run", "plain")
check("no secret: ssh as ever", "SSH_ASKPASS" not in out, out)
rc, out, err = run("secret", "box")
check("no clipboard program: refused, not the terminal's", rc == 1 and
      "does not go through the terminal" in err, err)

# --- askpass on its own -----------------------------------------------------------------------
e = dict(env, CNOTES_ASKPASS="pass:lab/box")
p = subprocess.run([cnotes, "(yes/no/[fingerprint])? "], env=e, capture_output=True, text=True,
                   stdin=subprocess.DEVNULL, start_new_session=True)
check("askpass: a host key's question is not answered for you (no terminal: refused)",
      p.returncode != 0 and p.stdout == "", p.stdout)

# --- the clipboard, on a virtual X display ----------------------------------------------------
xv = None
if shutil.which("Xvfb") and shutil.which("xclip"):
    xv = subprocess.Popen(["Xvfb", ":97"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1.5)
    ex = dict(env, DISPLAY=":97")
    def clip():
        return subprocess.run(["xclip", "-o", "-selection", "clipboard"], env=ex,
                              capture_output=True, text=True).stdout
    rc, out, err = run("secret", "box", e=ex)
    check("secret: on the clipboard", rc == 0 and "for 30 seconds" in out and clip() == password,
          (out, err))
    time.sleep(31)
    check("  emptied after 30 seconds", clip() == "", clip())
    rc, out, err = run("secret", "box", e=ex)
    time.sleep(2)
    subprocess.run(["xclip", "-selection", "clipboard"], env=ex, input="mine", text=True,
                   stderr=subprocess.DEVNULL)
    time.sleep(30)
    check("  something copied since is left alone", clip() == "mine", clip())
else:
    print("     (no Xvfb or xclip: the clipboard part skipped)")

# --- a session, as root with sshd ------------------------------------------------------------
user = "cnotes-sectest"
sshd = shutil.which("sshd") or ("/usr/sbin/sshd" if os.path.exists("/usr/sbin/sshd") else None)
if os.geteuid() == 0 and sshd and shutil.which("tmux") and shutil.which("useradd"):
    subprocess.run(["useradd", "-m", "-s", "/bin/sh", user], capture_output=True)
    subprocess.run(["chpasswd"], input="%s:%s\n" % (user, password), text=True)
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    d = os.path.join(tmp, "sshd")
    os.makedirs(d)
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", d + "/hk"])
    os.makedirs("/run/sshd", exist_ok=True)
    open(d + "/conf", "w").write("Port %d\nListenAddress 127.0.0.1\nHostKey %s/hk\n"
                                 "PasswordAuthentication yes\nKbdInteractiveAuthentication no\n"
                                 "UsePAM yes\nPidFile %s/pid\nAllowUsers %s\n"
                                 % (port, d, d, user))
    subprocess.run([sshd, "-f", d + "/conf"])
    time.sleep(0.7)
    kh = os.path.join(tmp, "known_hosts")
    open(conf, "w").write("vault = %s\nssh_command = ssh -o UserKnownHostsFile=%s\n"
                          % (vault, kh))
    note("box", [("host", "%s@127.0.0.1" % user), ("port", port), ("secret", "pass:lab/box")])

    def tmux(*a):
        return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout
    def pane(t):
        return tmux("capture-pane", "-p", "-J", "-t", t)
    def history(t):
        return tmux("capture-pane", "-p", "-J", "-S", "-", "-t", t)
    def wait_for(t, text, secs=10):
        end = time.time() + secs
        while time.time() < end:
            if text in pane(t):
                return True
            time.sleep(0.3)
        return False
    def connect(name):
        n = len(tmux("list-windows", "-t", "w").splitlines())
        tmux("send-keys", "-t", "w:0", "%s connect %s" % (cnotes, name), "Enter")
        end = time.time() + 8
        while time.time() < end and len(tmux("list-windows", "-t", "w").splitlines()) == n:
            time.sleep(0.3)
        return tmux("list-windows", "-t", "w", "-F", "#{window_index}").split()[-1]

    tmux("new-session", "-d", "-s", "w", "-x", "160", "-y", "40")
    w = connect("box")
    check("a new host's key: the question is left to you", wait_for(w, "(yes/no"), pane(w))
    tmux("send-keys", "-t", w, "yes", "Enter")
    time.sleep(2)
    tmux("send-keys", "-t", w, "echo LOGGED-IN-$((6*7))", "Enter")
    check("logged in with the password from pass, nothing typed", wait_for(w, "LOGGED-IN-42"),
          pane(w))
    check("  the password is in no pane's history",
          all(password not in history(p) for p in tmux("list-panes", "-a", "-F",
                                                        "#{pane_id}").split()))
    check("  nor in the vault (recordings, the note)",
          not any(password in open(os.path.join(r, f), errors="replace").read()
                  for r, _, fs in os.walk(vault) for f in fs))
    tmux("send-keys", "-t", w, "exit", "Enter")

    sh("pass", "insert", "-m", "-f", "lab/box", input="not-it\n")
    w = connect("box")
    check("a wrong one: tried once, then handed to you",
          wait_for(w, "was refused; type it") and wait_for(w, "password:"), pane(w))
    tmux("send-keys", "-t", w, password, "Enter")
    time.sleep(2)
    tmux("send-keys", "-t", w, "echo TYPED-$((6*7))", "Enter")
    check("  what you type logs in (and is not shown)",
          wait_for(w, "TYPED-42") and password not in history(w), pane(w))
    tmux("send-keys", "-t", w, "exit", "Enter")

    if shutil.which("keepassxc-cli"):
        kdbx = os.path.join(tmp, "P.kdbx")
        sh("keepassxc-cli", "db-create", "-p", kdbx, input="master\nmaster\n")
        sh("keepassxc-cli", "add", "-q", "-p", kdbx, "box", input="master\n%s\n" % password)
        open(conf, "a").write("keepassxc_database = %s\n" % kdbx)
        note("kp", [("host", "%s@127.0.0.1" % user), ("port", port),
                    ("secret", "keepassxc:box")])
        rc, out, err = run("secret", "kp", "--check", stdin="master\n")
        check("keepassxc: --check", rc == 0 and "keepassxc-cli has its password" in out,
              (out, err))
        w = connect("kp")
        check("keepassxc: its master password asked on the session's terminal",
              wait_for(w, "Enter password to unlock"), pane(w))
        tmux("send-keys", "-t", w, "master", "Enter")
        time.sleep(3)
        tmux("send-keys", "-t", w, "echo KPX-$((6*7))", "Enter")
        check("  logged in", wait_for(w, "KPX-42"), pane(w))
    else:
        print("     (no keepassxc-cli: its part skipped)")
    tmux("kill-server")
    try:
        os.kill(int(open(d + "/pid").read()), 15)
    except (OSError, ValueError):
        pass
    subprocess.run(["userdel", "-r", user], capture_output=True)
else:
    print("     (not root with sshd and tmux: the session part skipped)")

if xv:
    xv.terminate()
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("secret: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
