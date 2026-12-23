#!/usr/bin/env python3
"""Databases: database notes (protocol: sqlite, postgres, ...) and what C
would run; cnotes sql (rows, --json, --csv, --xlsx, --save, read-only
notes, --write, the client's errors); import schema (a note per table,
foreign keys as links, notes of one's own kept); schema snapshots and
snapshot-diff --with; status and scan --add for database ports; and in the
UI, a ```sql block sent with ! to the database beside its note, SQL that
changes data needing a capital Y. Against SQLite always, and a throwaway
PostgreSQL when its server programs are installed. A private tmux.
From the project root, after `make debug`: python3 tests/test_db.py
(needs sqlite3; tmux for the UI part)"""
import glob, json, os, re, pwd, shutil, socket, subprocess, sys, tempfile, time

if not shutil.which("sqlite3"):
    print("db: sqlite3 not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
here = os.path.dirname(os.path.abspath(__file__))
tmp = tempfile.mkdtemp()
os.chmod(tmp, 0o755)
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts"))
os.makedirs(os.path.join(vault, "files"))
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\n" % vault)
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf, HOME=tmp,
           XDG_STATE_HOME=os.path.join(tmp, "state"), LANG="C.UTF-8", LC_ALL="C.UTF-8",
           TERM="xterm-256color", ASAN_OPTIONS="log_path=%s/asan" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("TMUX", "TMUX_PANE", "WAYLAND_DISPLAY", "DISPLAY", "CNOTES_VAULT", "PGPASSWORD"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])
# what `connect --dry-run` shows needs a client that is installed: stand-ins,
# after the real ones
clients = os.path.join(tmp, "clients")
os.makedirs(clients)
for name in ("psql", "mysql"):
    open(os.path.join(clients, name), "w").write("#!/bin/sh\nexit 1\n")
    os.chmod(os.path.join(clients, name), 0o755)
env["PATH"] += ":" + clients

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def run(*args):
    p = subprocess.run([cnotes] + list(args), env=env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL, cwd=tmp)
    return p.returncode, p.stdout, p.stderr

def read(rel):
    try:
        return open(os.path.join(vault, rel)).read()
    except OSError:
        return None

def note(rel, text):
    p = os.path.join(vault, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)

shop_sql = os.path.join(here, "..", "docs", "tutorial", "practice", "files", "shop.sql")
for db in ("shop", "staging"):
    subprocess.run(["sqlite3", os.path.join(vault, "files", db + ".db")],
                   stdin=open(shop_sql), check=True)
note("hosts/shop.md", "---\nprotocol: sqlite\nfile: files/shop.db\nsnapshot: schema, tables\n"
     "---\n# shop\n\n```sql\nselect count(*) from orders;\n```\n\n```sql\ndelete from orders "
     "where id = 103;\n```\n\n```sh\nuptime\n```\n")
note("hosts/shop-admin.md", "---\nprotocol: sqlite\nfile: files/shop.db\nreadonly: off\n---\n")
note("hosts/staging.md", "---\nprotocol: sqlite\nfile: files/staging.db\nsnapshot: schema\n---\n")
note("hosts/pg.md", "---\nprotocol: postgresql\nhost: ann@db01\nport: 5433\ndatabase: shop\n---\n")
note("hosts/my.md", "---\nprotocol: mariadb\nhost: db02\nuser: app\ndatabase: shop\n"
     "readonly: off\n---\n")
note("hosts/bad.md", "---\nprotocol: postgres\nhost: db03\ndatabase: \"shop; drop\"\n---\n")

# --- what C runs ---------------------------------------------------------------------------------
rc, out, err = run("connect", "--dry-run", "shop")
check("sqlite: sqlite3 -readonly on the vault's file, read-only by default",
      "'sqlite3' '-readonly' '%s/files/shop.db'" % vault in out and "(read-only)" in out, out)
rc, out, err = run("connect", "--dry-run", "shop-admin")
check("  readonly: off: no -readonly", "'sqlite3' '%s/files/shop.db'" % vault in out, out)
rc, out, err = run("connect", "--dry-run", "pg")
check("postgres: one conninfo, read-only by default",
      "'psql' 'host=db01 port=5433 user=ann dbname=shop options='\\''-c "
      "default_transaction_read_only=on'\\'''" in out, out)
rc, out, err = run("connect", "--dry-run", "my")
check("mysql (mariadb spelled): -h, -u, the database; no read-only words when off",
      ("'-h' 'db02' '-u' 'app' 'shop'" in out) and "READ ONLY" not in out, (out, err))
rc, out, err = run("connect", "--dry-run", "bad")
check("a database name that is not one: refused", rc != 0 and "is not a database's name" in err,
      err)

# --- cnotes sql -------------------------------------------------------------------------------------
rc, out, err = run("sql", "shop", "--", "select name, city from customers where city = 'Chicago'")
check("sql: the rows, aligned, and how many", rc == 0 and "Ann Lee" in out and "Cy Diaz" in out
      and "Bo Park" not in out and "2 rows" in out, (out, err))
rc, out, err = run("sql", "shop", "--json", "--", "select id, name from products order by id")
check("  --json: an object per row", rc == 0 and json.loads(out)[1] ==
      {"id": "2", "name": "Paper, 5 reams"}, out)
rc, out, err = run("sql", "shop", "--csv", "--", "select '=1+1' as f, 'a,b' as g")
check("  --csv: quoted, a formula kept as text", out == "f,g\n\"'=1+1\",\"a,b\"\n", out)
rc, out, err = run("sql", "shop", "--xlsx", "rows.xlsx", "--", "select * from customers")
check("  --xlsx", rc == 0 and "Sql (3 rows)" in out and
      os.path.exists(os.path.join(tmp, "rows.xlsx")), (out, err))
rc, out, err = run("sql", "shop", "--save", "--", "select status, count(*) as n from orders "
                   "group by status order by status")
t = read("hosts/shop.md")
check("  --save: the query and a Markdown table in the note",
      rc == 0 and "kept in hosts/shop" in out and "| status | n |\n|---|---|\n| open | 2 |" in t
      and "select status, count(*)" in t, t)
for q in ("delete from orders", "with x as (delete from orders returning *) select * from x",
          "select 1; drop table orders", "pragma journal_mode = wal",
          "/* a comment */ update orders set status = 'x'"):
    rc, out, err = run("sql", "shop", "--", q)
    check("read-only note refuses: %s" % q[:30], rc == 2 and "is read-only" in err, err)
rc, out, err = run("sql", "shop", "--", "select 'delete from orders' as s; -- update")
check("  but words in quotes and comments are only words", rc == 0 and "delete from orders" in out,
      (out, err))
rc, out, err = run("sql", "shop-admin", "--", "update orders set status = 'x' where id = 999")
check("readonly: off still needs --write", rc == 2 and "add --write" in err, err)
rc, out, err = run("sql", "shop-admin", "--write", "--", "update orders set status = 'done' "
                   "where id = 101")
rc2, out2, _ = run("sql", "shop", "--", "select status from orders where id = 101")
check("  with --write it changes", rc == 0 and "done" in out2, (out, err, out2))
rc, out, err = run("sql", "shop", "--", "select * from nope")
check("the client's error, said", rc == 1 and "no such table: nope" in err, err)
rc, out, err = run("sql", "pg", "--", "select 1")
check("a database that cannot be reached: the client's error, no hang", rc == 1 and err, err)
note("hosts/web.md", "---\nhost: web01\n---\n")
rc, out, err = run("sql", "web", "--", "select 1")
check("sql on a host that is not a database: said", rc == 2 and "not a SQL database" in err, err)

# --- import schema ---------------------------------------------------------------------------------
rc, out, err = run("import", "schema", "shop")
o = read("databases/shop/orders.md") or ""
check("import schema: a note per table, in databases/HOST",
      rc == 0 and "4 tables: 4 new" in out and 'table: "orders"' in o and
      '[[hosts/shop|shop]]' in o, (out, err))
check("  columns, keys, and each foreign key a link",
      "| customer_id | INTEGER | not null | -> customers.id |" in o and
      "- customer_id -> [[databases/shop/customers|customers]].id" in o and
      "| id | INTEGER |  | primary |" in o, o)
rc, out, err = run("backlinks", "databases/shop/customers")
check("  so the table it points to has it in its backlinks", "orders" in out, out)
c = read("databases/shop/customers.md")
note("databases/shop/customers.md", c.replace("## Notes\n", "## Notes\n\nOwned by sales.\n"))
rc, out, err = run("import", "schema", "shop")
check("again: nothing changed", "0 new, 0 updated, 4 the same" in out, out)
rc, out, err = run("sql", "shop-admin", "--write", "--", "alter table customers add column "
                   "phone text")
rc, out, err = run("import", "schema", "shop")
c = read("databases/shop/customers.md")
check("a new column: the note updated, its own notes kept",
      "updated  databases/shop/customers" in out and "| phone | TEXT |" in c and
      "Owned by sales." in c, (out, c))
rc, out, err = run("import", "schema", "shop", "--folder", "../out")
check("  --folder outside: refused", rc == 2, err)

# --- schema snapshots -------------------------------------------------------------------------------
subprocess.run(["sqlite3", os.path.join(vault, "files", "shop.db"),
                "alter table products add column sku text"], check=True)
rc, out, err = run("snapshot", "shop", "staging")
check("snapshot: a database's schema and tables, run here",
      rc == 0 and "kept     shop schema: the first" in out and "shop tables: the first" in out
      and "staging schema: the first" in out, (out, err))
rc, out, err = run("snapshot-diff", "shop", "schema", "--with", "staging")
check("snapshot-diff --with: production against staging", "+++ hosts/snapshots/staging" in out
      and "-, sku text);" in out.replace("phone text, sku text", "sku text"), out)
rc, out, err = run("snapshot-diff", "staging", "schema", "--with", "staging")
check("  the same: said", "the same on staging and staging" in out, out)
rc, out, err = run("status", "shop")
check("status: a sqlite file is local, not checked", "local" in out, out)

# --- the UI: a ```sql block sent to the database beside its note ----------------------------------
if shutil.which("tmux"):
    def tm(*a):
        return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout
    def wait_for(cond, secs=8):
        end = time.time() + secs
        while time.time() < end:
            if cond():
                return True
            time.sleep(0.2)
        return cond()
    def keys(*k, target):
        for x in k:
            tm("send-keys", "-t", target, "--", x)
            time.sleep(0.4)
    tm("new-session", "-d", "-s", "t", "-x", "160", "-y", "40", "-c", tmp, cnotes, "--vault",
       vault, "connect", "shop")
    def panes():
        out = tm("list-panes", "-a", "-F", "#{pane_id}")
        return [l for l in out.split() if l]
    scr = lambda t: tm("capture-pane", "-p", "-t", t)
    check("C: sqlite3 opens beside its note", wait_for(lambda: any(
          "SQLite version" in scr(p) for p in panes())), [scr(p) for p in panes()])
    db = next((p for p in panes() if "SQLite version" in scr(p)), "")
    nts = next((p for p in panes() if p != db), "")
    wait_for(lambda: "shop" in scr(nts))
    keys("Right", target=nts)
    keys("g", target=nts)
    def bang_on(words):
        """! from the top, a line at a time, till the box shows `words`."""
        keys("g", target=nts)
        for _ in range(30):
            keys("!", target=nts)
            s = scr(nts)
            if "Run on shop?" in s or "Change data on shop?" in s:
                if words in s:              # (the box's title: which kind it is)
                    return True
                keys("n", target=nts)
            keys("Down", target=nts)
        return False
    check("! on the ```sql block: sent to the database, with y", bang_on("Run on shop?"), scr(nts))
    keys("y", target=nts)
    # (3 on a line of its own; sqlite3 draws a box around it since 3.54)
    check("  its answer in the database's pane", wait_for(lambda: re.search(r"^\W*3\W*$", scr(db), re.M)), scr(db))
    keys("Left", target=nts)
    keys("Right", target=nts)
    check("SQL that changes data: the box says so", bang_on("Change data on shop?") and
          "DELETE changes data" in scr(nts), scr(nts))
    keys("y", target=nts)
    check("  y is not enough", wait_for(lambda: "Y (capital) sends it" in scr(nts)), scr(nts))
    keys("Y", target=nts)
    check("  Y sends it, and the read-only client refuses it",
          wait_for(lambda: "readonly" in scr(db)), scr(db))
    keys("g", target=nts)
    seen = False
    for _ in range(30):
        keys("!", target=nts)
        if "the session beside is a database" in scr(nts):
            seen = True
            break
        if "Run on shop" in scr(nts) or "Change data" in scr(nts):
            keys("n", target=nts)
        keys("Down", target=nts)
    check("a ```sh block beside a database: not sent", seen, scr(nts))
    tm("kill-server")

# --- a real PostgreSQL, if its server programs are here -----------------------------------------------
pgbin = sorted(glob.glob("/usr/lib/postgresql/*/bin/initdb") + glob.glob("/usr/bin/initdb") +
               glob.glob("/usr/pgsql-*/bin/initdb"))
if pgbin and shutil.which("psql"):
    pgdir = os.path.dirname(pgbin[-1])
    data = os.path.join(tmp, "pgdata")
    as_user = [] if os.getuid() else ["runuser", "-u", "nobody", "--"]
    if os.getuid() == 0:
        os.chmod(tmp, 0o777)
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    r = subprocess.run(as_user + [os.path.join(pgdir, "initdb"), "-D", data, "-A", "trust", "-U",
                       "ann"], capture_output=True, text=True)
    r2 = subprocess.run(as_user + [os.path.join(pgdir, "pg_ctl"), "-D", data, "-w", "-l",
                        os.path.join(tmp, "pglog"), "-o", "-p %d -k %s -c listen_addresses=127.0.0.1"
                        % (port, tmp), "start"], capture_output=True, text=True)
    if r.returncode == 0 and r2.returncode == 0:
        psql = lambda db, q: subprocess.run(["psql", "-X", "-q", "host=127.0.0.1 port=%d user=ann "
                                             "dbname=%s" % (port, db), "-c", q], check=True)
        psql("postgres", "create database shop")
        psql("shop", "create table customers (id int primary key, name text not null); "
             "create table orders (id int primary key, customer_id int not null references "
             "customers(id)); insert into customers values (1, 'Ann Lee'); "
             "insert into orders values (101, 1); create function w() returns int language sql "
             "as $$ insert into customers values (9, 'x') returning 1 $$")
        note("hosts/pg1.md", "---\nprotocol: postgres\nhost: ann@127.0.0.1\nport: %d\n"
             "database: shop\nsnapshot: schema\n---\n" % port)
        rc, out, err = run("sql", "pg1", "--", "select c.name from orders o join customers c on "
                           "c.id = o.customer_id")
        check("postgres: sql through psql", rc == 0 and "Ann Lee" in out, (out, err))
        rc, out, err = run("sql", "pg1", "--", "select w()")
        check("  a read-only note's session refuses a write the words did not show",
              rc == 1 and "read-only transaction" in err, err)
        rc, out, err = run("import", "schema", "pg1")
        check("  import schema", rc == 0 and "- customer_id -> [[databases/pg1/customers|customers]]"
              ".id" in (read("databases/pg1/orders.md") or ""), (out, err))
        rc, out, err = run("snapshot", "pg1")
        snap = glob.glob(os.path.join(vault, "hosts/snapshots/pg1/schema/*.txt"))
        check("  a schema snapshot with pg_dump", rc == 0 and snap and
              "CREATE TABLE public.orders" in open(snap[0]).read(), (out, err))
        rc, out, err = run("status", "pg1")
        check("  status: up on its port", rc == 0 and "up" in out, out)
        subprocess.run(as_user + [os.path.join(pgdir, "pg_ctl"), "-D", data, "-m", "immediate",
                       "stop"], capture_output=True)
    else:
        print("     (postgres would not start here: %s)" % (r.stderr or r2.stderr)[-200:])
else:
    print("     (no PostgreSQL server programs: its part skipped)")

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("db: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
