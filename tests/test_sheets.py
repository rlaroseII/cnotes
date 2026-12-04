#!/usr/bin/env python3
"""Spreadsheets: --xlsx on the commands that list things (read back with
openpyxl, and opened by LibreOffice when it is installed, which also works
out the formulas), inventory --template, table (a folder, a note's
tables), timesheet, report, subnet --xlsx; the round trip back with import
csv --replace; CSV that a spreadsheet cannot take for a formula.
From the project root, after `make` (or `make debug`): python3 tests/test_sheets.py"""
import csv, io, os, shutil, subprocess, sys, tempfile, zipfile

try:
    import openpyxl
except ImportError:
    print("sheets: openpyxl not installed (pip install openpyxl), skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "v")
os.makedirs(os.path.join(vault, "hosts", "lab"))
os.makedirs(os.path.join(vault, "daily"))
os.makedirs(os.path.join(vault, "tickets"))
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\ndaily_folder = daily\n" % vault)
env = dict(os.environ, CNOTES_CONFIG=conf, HOME=tmp, XDG_STATE_HOME=os.path.join(tmp, "st"),
           CNOTES_NOW="1796292000", TZ="UTC", LANG="C.UTF-8",
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "XDG_CONFIG_HOME"):
    env.pop(k, None)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def run(*args, cwd=None):
    return subprocess.run([cnotes] + list(args), env=env, capture_output=True, text=True,
                          cwd=cwd or tmp)

def note(rel, text):
    p = os.path.join(vault, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)

def book(path, data_only=False):
    return openpyxl.load_workbook(path, data_only=data_only)

def rows(ws):
    return [list(r) for r in ws.iter_rows(values_only=True)]

lo = shutil.which("soffice") or shutil.which("libreoffice")
def lo_open(path):
    """The workbook as LibreOffice saves it again: its formulas worked out."""
    if not lo:
        return None
    out = os.path.join(tmp, "lo")
    subprocess.run([lo, "--headless", "--convert-to", "xlsx", "--outdir", out, path],
                   capture_output=True, timeout=180,
                   env=dict(os.environ, HOME=os.path.join(tmp, "lohome")))
    p = os.path.join(out, os.path.basename(path))
    return book(p, data_only=True) if os.path.exists(p) else False

note("hosts/lab/r1.md", "---\nhost: 127.0.0.1\nport: 1\nmodel: \"=1+1\"\nserial: S1\n"
     "warranty: 2026-12-01\nbackup: ios\ntags: [core]\n---\n# r1\n")
note("hosts/lab/r2.md", "---\nhost: 127.0.0.1\nport: 1\nmodel: ISR 4331\nserial: S2\n"
     "warranty: 2027-01-15\ntags: [core]\n---\n# r2\n")
note("hosts/lab/w1.md", "---\nhost: 127.0.0.1\nport: 1\nmodel: R650\nwarranty: 2029-01-01\n"
     "cert: 1\n---\n# w1\n")
note("tickets/4521.md", "---\nticket: \"4521\"\nstatus: open\nopened: 2026-12-01T09:00\n---\n"
     "# 4521: Printer in B12\n\n## Log\n- 2026-12-01 09:10 (20 min) toner\n")
note("daily/2026-12-01.md", "# 2026-12-01\n\n## Log\n- 09:10 (20 min) [[tickets/4521|4521]] "
     "toner\n- 11:00 (1 h 30 min) patching\n- 12:00 lunch\n")
note("daily/2026-12-02.md", "# 2026-12-02\n\n## Log\n- 08:00 (45 min) [[tickets/4521|4521]] "
     "tray\n")
note("daily/2026-11-20.md", "# 2026-11-20\n\n## Log\n- 08:00 (5 min) last month\n")
note("VLANs.md", "# VLANs\n\n## Plan\n\n| VLAN | Name | Notes |\n|---:|---|---|\n"
     "| 10 | users | a \\| b |\n| 007 | bond | 2026-12-24 |\n\n```\n| not | a table |\n|---|---|\n"
     "```\n\n| A | B |\n|---|---|\n| 1 | 2 |\n")
note("Projects/Alpha.md", "---\nstatus: active\ndue: 2026-12-01\nowner: ann\n---\n# Alpha\n")
note("Projects/Sub/Beta.md", "---\nstatus: done\nbudget: 1200\n---\n# Beta\n")

# --- --xlsx on a listing --------------------------------------------------------------------
r = run("inventory", "--xlsx", "inv.xlsx")
inv = os.path.join(tmp, "inv.xlsx")
check("inventory --xlsx: written, and it says so", r.returncode == 0 and
      "wrote inv.xlsx: Inventory (3 rows)" in r.stdout and os.path.exists(inv), (r.stdout, r.stderr))
check("  a whole zip", zipfile.ZipFile(inv).testzip() is None)
ws = book(inv).active
head = [c.value for c in ws[1]]
check("  the header: bold, frozen, filtered", head[:3] == ["name", "folder", "protocol"] and
      ws["A1"].font.b and ws.freeze_panes == "A2" and ws.auto_filter.ref.startswith("A1:"), head)
wcol = head.index("warranty") + 1
cell = ws.cell(row=2, column=wcol)
check("  dates are dates; an ended warranty red, one ending soon amber",
      cell.is_date and cell.fill.fgColor.rgb == "FFFFC7CE" and
      ws.cell(row=3, column=wcol).fill.fgColor.rgb == "FFFFEB9C" and
      ws.cell(row=4, column=wcol).fill.fgColor.rgb in ("00000000", None), cell.fill.fgColor.rgb)
mcol = head.index("model") + 1
check("  a value that looks like a formula stays text", ws.cell(row=2, column=mcol).value == "=1+1"
      and ws.cell(row=2, column=mcol).data_type == "s", ws.cell(row=2, column=mcol).data_type)
ncol = head.index("note") + 1
check("  the note: a link to it", "HYPERLINK(\"obsidian://open?vault=v&file=hosts%2Flab%2Fr1\""
      in str(ws.cell(row=2, column=ncol).value), ws.cell(row=2, column=ncol).value)
check("  columns as wide as what is in them", ws.column_dimensions["A"].width >= 8)

r = run("tasks", "--all", "--xlsx", "t.xlsx")
check("tasks --xlsx (any command with --json)", r.returncode == 0 and "Tasks" in r.stdout,
      r.stderr)
r = run("search", "toner", "--xlsx", "s.xlsx")
ws = book(os.path.join(tmp, "s.xlsx")).active
check("search --xlsx: a row per matching line (matches.line, matches.text)",
      [c.value for c in ws[1]][-2:] == ["matches.line", "matches.text"] and ws.max_row >= 3,
      rows(ws))
r = run("check", "--xlsx", "c.xlsx")
check("check --xlsx: a sheet per list", r.returncode in (0, 1) and "Check orphans" in r.stdout,
      r.stdout)
r = run("snapshot-diff", "lab/r1", "disk", "--xlsx", "x.xlsx")
check("a command with no --json: says --xlsx is not for it", r.returncode != 0 and
      not os.path.exists(os.path.join(tmp, "x.xlsx")), (r.stdout, r.stderr))
r = run("inventory", "--xlsx", "/no/such/dir/x.xlsx")
check("a file that cannot be written: said", r.returncode == 1 and "cannot write" in r.stderr,
      r.stderr)
r = run("subnet", "10.20.0.0/22", "--split", "24", "--xlsx", "net.xlsx")
wb = book(os.path.join(tmp, "net.xlsx"))
check("subnet --split --xlsx: the network, and a row per subnet",
      wb.sheetnames == ["Subnet", "Subnets"] and wb["Subnets"].max_row == 5 and
      wb["Subnets"]["F5"].value == "10.20.3.255" and wb["Subnet"]["J2"].value == 1024,
      [rows(wb[n]) for n in wb.sheetnames])

# --- the blank sheet ------------------------------------------------------------------------
r = run("inventory", "--template", "blank.xlsx")
wb = book(os.path.join(tmp, "blank.xlsx"))
dv = wb["Devices"].data_validations.dataValidation
check("inventory --template: the columns import reads, drop-downs, how to fill it in",
      wb.sheetnames == ["Devices", "How to fill this in"] and
      [c.value for c in wb["Devices"][1]][:3] == ["name", "ip", "protocol"] and
      any("ssh,telnet,serial,rdp,vnc" in v.formula1 for v in dv) and
      any("ios" in v.formula1 for v in dv), (wb.sheetnames, [v.formula1 for v in dv]))
r = run("inventory", "--template", "blank.csv")
check("  as .csv: the heading line", open(os.path.join(tmp, "blank.csv")).read().startswith(
      "name,ip,protocol,port"))
r = run("import", "csv", "blank.csv", "--dry-run")
check("  which import reads (no rows: nothing to do)", r.returncode == 0, r.stderr)

# --- table ------------------------------------------------------------------------------------
r = run("table", "Projects")
check("table FOLDER: a row per note (its folders too), a column per property",
      "note   status  due         owner  budget  folder" in r.stdout and "Beta" in r.stdout and
      "Sub" in r.stdout and "2 notes" in r.stdout, r.stdout)
r = run("table", "Projects", "--csv")
check("  --csv", r.stdout.startswith("note,status,due,owner,budget,folder\nAlpha,active,"),
      r.stdout)
r = run("table", "Projects", "--xlsx", "p.xlsx")
ws = book(os.path.join(tmp, "p.xlsx")).active
check("  --xlsx: dates as dates, a due date past in red", ws["C2"].is_date and
      ws["C2"].fill.fgColor.rgb == "FFFFC7CE", rows(ws))
r = run("table", "VLANs")
check("table NOTE: its tables, not one in a code block; \\| as |",
      "Plan" in r.stdout and "a | b" in r.stdout and "not" not in r.stdout and
      r.stdout.count("\n\n") == 1, r.stdout)
r = run("table", "VLANs", "--xlsx", "vl.xlsx")
wb = book(os.path.join(tmp, "vl.xlsx"))
p = wb["Plan"]
check("  --xlsx: a sheet per table, named by its heading; numbers as numbers, 007 as text",
      wb.sheetnames == ["Plan", "Plan (2)"] and p["A2"].value == 10 and p["A3"].value == "007"
      and p["C3"].is_date, (wb.sheetnames, rows(p)))
r = run("table", "VLANs", "--json")
check("  --json", '"heading":"Plan","header":["VLAN","Name","Notes"]' in r.stdout, r.stdout)
r = run("table", "../etc")
check("table: a folder outside the vault is not one", r.returncode == 1, r.stdout)
r = run("table", "Nothing here")
check("table: neither a folder nor a note", r.returncode == 1 and "no note or folder" in r.stderr)

# --- timesheet ----------------------------------------------------------------------------------
r = run("timesheet")
check("timesheet: this week (Monday to Sunday), by day and ticket",
      "2026-11-30 to 2026-12-06" in r.stdout and "2026-12-01  1 h 50 min" in r.stdout and
      "4521         1 h 5 min      Printer in B12" in r.stdout and "last month" not in r.stdout,
      r.stdout)
r = run("timesheet", "--from", "2026-11-01", "--to", "2026-11-30", "--json")
check("  --from --to, --json", '"text":"last month"' in r.stdout and "toner" not in r.stdout,
      r.stdout)
r = run("timesheet", "--from", "2026-12-40")
check("  a date that is not one: said", r.returncode == 2 and "--from needs a date" in r.stderr)
r = run("timesheet", "--from", "2026-12-05", "--to", "2026-12-01")
check("  --to before --from: said", r.returncode == 2 and "before" in r.stderr)
r = run("timesheet", "--xlsx", "ts.xlsx")
wb = book(os.path.join(tmp, "ts.xlsx"))
t = wb["Timesheet"]
check("  --xlsx: every line, minutes, hours as a formula, totals",
      wb.sheetnames == ["Timesheet", "By day", "By ticket"] and t["C2"].value == 20 and
      t["D2"].value == "=C2/60" and t["E2"].value == "4521" and t["F2"].value == "toner" and
      t["C6"].value == "=SUM(C2:C5)", rows(t))
check("  by ticket: SUMIF over the timesheet", wb["By ticket"]["B2"].value == "Printer in B12"
      and "SUMIF(Timesheet!$E$2:$E$5" in wb["By ticket"]["C2"].value, rows(wb["By ticket"]))
done = lo_open(os.path.join(tmp, "ts.xlsx"))
if done is None:
    print("     (LibreOffice not installed: the formulas not worked out)")
else:
    check("  LibreOffice opens it, and the totals add up",
          done and done["Timesheet"]["C6"].value == 155 and
          abs(done["Timesheet"]["D6"].value - 155 / 60) < 1e-9 and
          done["By day"]["B2"].value == 110 and done["By ticket"]["C2"].value == 65,
          done and [rows(done[n]) for n in done.sheetnames])

# --- report ---------------------------------------------------------------------------------------
r = run("report")
check("report: the summary", "hosts" in r.stdout and "warranties ended" in r.stdout and
      "open tickets                              1" in r.stdout, r.stdout)
r = run("report", "--xlsx", "rep.xlsx")
wb = book(os.path.join(tmp, "rep.xlsx"))
check("report --xlsx: the sheets", wb.sheetnames[:3] == ["Summary", "Inventory", "Warranty"] and
      "Status" in wb.sheetnames and "Tickets" in wb.sheetnames and
      "Timesheet" in wb.sheetnames and "Backups" in wb.sheetnames, wb.sheetnames)
w = wb["Warranty"]
check("  warranty: ended or ending within 90 days, the soonest first",
      [w["A2"].value, w["A3"].value] == ["r1", "r2"] and w.max_row == 3 and
      w["C2"].value == -2, rows(w))
summ = {r[0]: r[1] for r in rows(wb["Summary"]) if r[0]}
check("  summary: counts", summ.get("hosts") == 3 and summ.get("warranties ended") == 1 and
      summ.get("open tickets") == 1, summ)
check("  tickets without their log lines", "entries.text" not in
      [c.value for c in wb["Tickets"][1]], [c.value for c in wb["Tickets"][1]])
check("  no tasks added by checking certificates", "Renew the certificate" not in
      open(os.path.join(vault, "hosts/lab/w1.md")).read())
if lo:
    check("  LibreOffice opens it", lo_open(os.path.join(tmp, "rep.xlsx")) not in (None, False))

# --- backups ----------------------------------------------------------------------------------------
r = run("backups")
check("backups: every host with a backup profile", "r1" in r.stdout and "ios" in r.stdout and
      "(none yet)" in r.stdout and "r2" not in r.stdout, r.stdout)

# --- the round trip ---------------------------------------------------------------------------------
r = run("inventory", "--csv")
check("inventory --csv: a value a spreadsheet would run as a formula gets a '",
      ",\"'=1+1\"," in r.stdout, r.stdout)
rows_ = list(csv.reader(io.StringIO(r.stdout)))
h = rows_[0]
for row in rows_[1:]:
    if row[0] == "r2":
        row[h.index("model")] = "ISR 4451"
        row[h.index("warranty")] = "15.01.2028"
rows_.append(["r9"] + [""] * (len(h) - 1))
rows_[-1][h.index("host")] = "10.9.9.9"
out = io.StringIO()
csv.writer(out, delimiter=";", lineterminator="\r\n").writerows(rows_)
open(os.path.join(tmp, "edited.csv"), "w", encoding="utf-8-sig", newline="").write(out.getvalue())
r = run("import", "csv", "edited.csv", "--update", "--folder", "lab")
check("import --update: only what is missing (r9 made, r2 as it was)",
      "made     hosts/lab/r9" in r.stdout and "kept     hosts/lab/r2 (nothing new)" in r.stdout and
      "ISR 4331" in open(os.path.join(vault, "hosts/lab/r2.md")).read(), r.stdout)
r = run("import", "csv", "edited.csv", "--replace", "--folder", "lab", "--dry-run")
check("import --replace --dry-run: each change named, nothing written",
      "would update hosts/lab/r2 (model: ISR 4331 -> ISR 4451; warranty: 2027-01-15 -> "
      "2028-01-15)" in r.stdout and "ISR 4331" in open(os.path.join(vault, "hosts/lab/r2.md"))
      .read(), r.stdout)
r = run("import", "csv", "edited.csv", "--replace", "--folder", "lab")
r1 = open(os.path.join(vault, "hosts/lab/r1.md")).read()
r2 = open(os.path.join(vault, "hosts/lab/r2.md")).read()
check("import --replace: r2 changed; the ' taken off r1's model, which was the same",
      "model: ISR 4451" in r2 and "warranty: 2028-01-15" in r2 and "kept     hosts/lab/r1"
      in r.stdout and 'model: "=1+1"' in r1 and "note:" not in r2 and
      "last_connected" not in r2, (r.stdout, r2, r1))

shutil.rmtree(os.path.join(tmp, "lo"), ignore_errors=True)
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("sheets: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
