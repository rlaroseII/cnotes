/*
 * cnotes course PATH --quiz: a course's exam (questions/NN.md), asked on
 * the terminal. Questions are answered with letters; tasks are done on the
 * course's lab (`s` opens a shell there) and checked there, again at the
 * end (after a reboot, if the exam asks), so what counts is the state the
 * machines are left in. A score, a review of what was missed, and a record
 * in the course's vault (records/).
 */
#define _XOPEN_SOURCE 700
#include "course.h"
#include "util.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define REBOOT_WAIT 300
#define TASK_SECS 30

typedef struct {
    const CourseItem *it;
    int seen;               /* shown */
    unsigned answer;        /* a question's chosen letters (0: none) */
    int passed;             /* graded */
    char why[200];          /* a task's check, when it did not pass: why */
} Asked;

/* --- small helpers ----------------------------------------------------------- */

static unsigned long long rng_state;

static unsigned long long rng(void)
{
    unsigned long long x = rng_state;       /* xorshift64* */
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return x * 2685821657736338717ULL;
}

/* A line from in, without its newline; 0 at the end of the input. */
static int read_line(FILE *in, char *buf, size_t n)
{
    if (!fgets(buf, (int)n, in))
        return 0;
    size_t len = strlen(buf);
    if (len && buf[len - 1] != '\n') {      /* (a long line: the rest dropped) */
        int ch;
        while ((ch = fgetc(in)) != EOF && ch != '\n')
            ;
    }
    while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' '))
        buf[--len] = '\0';
    char *p = buf;
    while (*p == ' ')
        p++;
    memmove(buf, p, strlen(p) + 1);
    return 1;
}

/* Letters ("b", "a c", "A,C") as a mask of options; 0 if one is not an
 * option or none is given. */
static unsigned parse_letters(const char *s, size_t nopt)
{
    unsigned m = 0;
    for (; *s; s++) {
        char ch = *s;
        if (ch == ' ' || ch == ',')
            continue;
        if (ch >= 'A' && ch <= 'Z')
            ch = (char)(ch - 'A' + 'a');
        if (ch < 'a' || (size_t)(ch - 'a') >= nopt)
            return 0;
        m |= 1u << (ch - 'a');
    }
    return m;
}

static void letters(unsigned m, char *buf)
{
    char *p = buf;
    for (int i = 0; i < COURSE_MAX_OPTIONS; i++)
        if (m & (1u << i))
            *p++ = (char)('a' + i);
    *p = '\0';
}

static int bits(unsigned m)
{
    int n = 0;
    for (; m; m >>= 1)
        n += (int)(m & 1);
    return n;
}

static void clock_text(long secs, char *buf, size_t n)
{
    if (secs < 0)
        secs = 0;
    if (secs >= 3600)
        snprintf(buf, n, "%ld:%02ld:%02ld", secs / 3600, secs / 60 % 60, secs % 60);
    else
        snprintf(buf, n, "%ld:%02ld", secs / 60, secs % 60);
}

/* The first line of s (its heading), at most n-1 bytes. */
static void first_line(const char *s, char *buf, size_t n)
{
    snprintf(buf, n, "%.*s", (int)strcspn(s ? s : "", "\n"), s ? s : "");
}

/* A task's check, now: 1 passed, 0 not (*why: what it said), -1 could not
 * run it (settings). */
static int run_check(const Course *c, const CourseItem *it, const QuizOpts *o, char *why,
                     size_t whylen)
{
    if (it->local && !o->local_ok) {
        snprintf(why, whylen, "its check runs on this computer, and local_run is off");
        return -1;
    }
    if (!it->local && !o->ssh_ok) {
        snprintf(why, whylen, "its check needs ssh, which is turned off here");
        return -1;
    }
    Buf out = {0};
    char *traced = course_traced(it->check);
    int st = course_run_script(c, o->ssh_command, it->local, it->host, traced, TASK_SECS, &out);
    free(traced);
    if (st == 0) {
        why[0] = '\0';
    } else if (st == 255 && !it->local) {
        char l[120];
        first_line(out.s, l, sizeof l);
        snprintf(why, whylen, "%s does not answer%s%s", it->host, l[0] ? ": " : "", l);
    } else if (st == -2) {
        snprintf(why, whylen, "the check took too long");
    } else {
        course_check_reason(out.s, it->check, why, whylen);    /* (what it said, else what failed) */
    }
    buf_free(&out);
    return st == 0;
}

/* `s`: an interactive ssh to host, with this terminal, until it exits. */
static void open_shell(const Course *c, const QuizOpts *o, const char *host, FILE *out)
{
    if (!o->interactive) {
        fprintf(out, "(No terminal here: ssh to %s from another one.)\n", host);
        return;
    }
    if (!o->ssh_ok) {
        fprintf(out, "(ssh is turned off here.)\n");
        return;
    }
    StrVec argv = {0};
    course_shell_argv(c, o->ssh_command, host, &argv);
    sv_push(&argv, NULL);
    fprintf(out, "\n--- a shell on %s: exit (or Ctrl-D) comes back to the quiz ---\n", host);
    fflush(out);
    void (*was_int)(int) = signal(SIGINT, SIG_IGN);
    void (*was_quit)(int) = signal(SIGQUIT, SIG_IGN);
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGINT, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        execvp(argv.items[0], argv.items);
        _exit(127);
    }
    int st;
    if (pid > 0)
        cn_waitpid(pid, &st);
    signal(SIGINT, was_int);
    signal(SIGQUIT, was_quit);
    argv.len--;
    sv_free(&argv);
    fprintf(out, "--- back in the quiz ---\n");
}

/* Reboots HOST and waits for it: 1 when it is back. Used by the exam's
 * reboot before grading and by --verify. */
int course_reboot_host(const Course *c, const char *host, const char *ssh, FILE *out)
{
    Buf b = {0};
    char boot[64] = "";
    if (course_run_script(c, ssh, 0, host, COURSE_BOOT_ID, TASK_SECS, &b) == 0 && b.s)
        snprintf(boot, sizeof boot, "%.*s", (int)strcspn(b.s, "\r\n"), b.s);
    buf_free(&b);
    char *back = course_rebooted_script(boot, NULL);
    if (!back) {
        fprintf(out, "Could not read %s's boot id: it is graded as it is now.\n", host);
        return 0;
    }
    fprintf(out, "Rebooting %s", host);
    fflush(out);
    course_run_script(c, ssh, 0, host, "systemctl reboot\n", TASK_SECS, &b);
    buf_free(&b);
    int ok = 0;
    time_t until = time(NULL) + REBOOT_WAIT;
    while (time(NULL) < until) {
        sleep(5);
        fputc('.', out);
        fflush(out);
        if (course_run_script(c, ssh, 0, host, back, TASK_SECS, &b) == 0) {
            buf_free(&b);
            ok = 1;
            /* ssh answers before the boot is over: wait for the rest (its
             * firewall above all), or a check could find a service still
             * starting ("degraded" is over too) */
            course_run_script(c, ssh, 0, host,
                              "timeout 150 systemctl is-system-running --wait >/dev/null 2>&1\n"
                              "exit 0\n", 160, &b);
            buf_free(&b);
            break;
        }
        buf_free(&b);
    }
    free(back);
    fprintf(out, ok ? " back.\n" : " not back after %d minutes: graded as it is.\n",
            REBOOT_WAIT / 60);
    return ok;
}

/* --- the record ---------------------------------------------------------------- */

static void write_record(const Course *c, const CourseExam *e, const QuizOpts *o, Asked *a,
                         size_t n, int right, int pct, long used, char *rel, size_t rellen)
{
    rel[0] = '\0';
    if (!o->vault)
        return;
    char when[40], file[1200], used_s[32];
    time_t now = cn_now();
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    char stamp[40];
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M", &tm);
    char nm[130];
    snprintf(nm, sizeof nm, "%s", e->name);
    for (char *p = nm; *p; p++)
        if (strchr("/\\:|#^[]*?\"<>", *p) || (unsigned char)*p < 32)
            *p = '-';
    snprintf(rel, rellen, "records/Quiz %s %s.md", nm, stamp);
    snprintf(file, sizeof file, "%s/%s", o->vault, rel);
    clock_text(used, used_s, sizeof used_s);
    Buf b = {0};
    char line[400];
    snprintf(line, sizeof line, "# Quiz: %s, %s\n\n%s · %d of %zu right (%d%%) · %s%s\n",
             e->name, when, c->title, right, n, pct, used_s,
             o->practice ? " · practice" : "");
    buf_adds(&b, line);
    if (e->pass) {
        snprintf(line, sizeof line, "\nPass mark %d%%: %s.\n", e->pass,
                 pct >= e->pass ? "passed" : "not yet");
        buf_adds(&b, line);
    }
    int missed = 0;
    for (size_t i = 0; i < n; i++) {
        const CourseItem *it = a[i].it;
        if (a[i].passed)
            continue;
        if (!missed++)
            buf_adds(&b, "\n## Missed\n");
        char head[300];
        first_line(it->text, head, sizeof head);
        buf_adds(&b, "\n### ");
        buf_adds(&b, head);
        buf_adds(&b, "\n\n");
        if (it->kind == ITEM_CHOICE) {
            char got[16], want[16];
            letters(a[i].answer, got);
            letters(it->correct, want);
            for (size_t k = 0; k < it->options.len; k++) {
                snprintf(line, sizeof line, "- %c) %s%s\n", (char)('a' + k), it->options.items[k],
                         (it->correct & (1u << k)) ? " (right)" : "");
                buf_adds(&b, line);
            }
            snprintf(line, sizeof line, "\nYou: %s. Right: %s.\n", got[0] ? got : "no answer",
                     want);
            buf_adds(&b, line);
        } else {
            snprintf(line, sizeof line, "Not done%s%s.\n", a[i].why[0] ? ": " : "", a[i].why);
            buf_adds(&b, line);
            if (it->solution) {
                buf_adds(&b, "\n```sh\n");
                buf_adds(&b, it->solution);
                buf_adds(&b, "```\n");
            }
        }
        if (it->explain) {
            buf_adds(&b, "\n> ");
            for (const char *p = it->explain; *p; p++) {
                buf_add(&b, p, 1);
                if (*p == '\n')
                    buf_adds(&b, "> ");
            }
            buf_adds(&b, "\n");
        }
    }
    if (!missed)
        buf_adds(&b, "\nNothing missed.\n");
    cn_mkdir_parents(file);
    if (write_file_atomic(file, b.s, b.len) != 0)
        rel[0] = '\0';
    buf_free(&b);
}

/* --- the quiz ------------------------------------------------------------------- */

/* The clock: when it started, how long it has (0: no limit), the warnings
 * given (1: 30 minutes left, 2: 10). */
static time_t q_start;
static long q_limit;
static int q_warned;

/* " [12:03 left]", or "" with no limit; the 30- and 10-minute warnings
 * first, once each. */
static const char *clock_now(FILE *out)
{
    static char buf[40];
    buf[0] = '\0';
    if (!q_limit)
        return buf;
    long left = q_limit - (long)(time(NULL) - q_start);
    static const long at[2] = { 30 * 60, 10 * 60 };
    for (int i = 0; i < 2; i++)
        if (left <= at[i] && left > 0 && q_limit > at[i] && !(q_warned & (1 << i))) {
            q_warned |= 1 << i;
            fprintf(out, "\n*** %ld minutes left ***\n", at[i] / 60);
        }
    char t[32];
    clock_text(left, t, sizeof t);
    snprintf(buf, sizeof buf, " [%s left]", t);
    return buf;
}

static void show_item(FILE *out, const CourseItem *it, size_t i, size_t n, long left,
                      int timed)
{
    char t[32];
    clock_text(left, t, sizeof t);
    fprintf(out, "\n[%zu/%zu]%s%s%s\n", i + 1, n, timed ? "  " : "", timed ? t : "",
            timed ? " left" : "");
    fprintf(out, "%s\n", it->text);
    if (it->kind == ITEM_CHOICE) {
        fputc('\n', out);
        for (size_t k = 0; k < it->options.len; k++)
            fprintf(out, "  %c) %s\n", (char)('a' + k), it->options.items[k]);
    }
}

/* Asks item a. 1 go on, 0 the quiz ends (q, or no more input). */
static int ask(const Course *c, const QuizOpts *o, Asked *a, FILE *in, FILE *out)
{
    const CourseItem *it = a->it;
    char line[256];
    a->seen = 1;
    if (it->kind == ITEM_CHOICE) {
        int many = bits(it->correct) > 1;
        for (;;) {
            const char *t = clock_now(out);
            fprintf(out, "\nAnswer%s%s (Enter skips, q ends): ", many ? " (letters)" : "", t);
            fflush(out);
            if (!read_line(in, line, sizeof line))
                return 0;
            if (!strcmp(line, "q"))
                return 0;
            if (!line[0])
                return 1;
            unsigned m = parse_letters(line, it->options.len);
            if (!m) {
                fprintf(out, "Letters from a to %c.\n", (char)('a' + it->options.len - 1));
                continue;
            }
            a->answer = m;
            if (o->practice) {
                char want[16];
                letters(it->correct, want);
                if (m == it->correct)
                    fprintf(out, "Right.\n");
                else
                    fprintf(out, "Not quite: %s.\n", want);
                if (it->explain)
                    fprintf(out, "%s\n", it->explain);
            }
            return 1;
        }
    }
    const char *where = it->local ? "this computer" : it->host;
    for (;;) {
        const char *t = clock_now(out);
        if (o->practice)
            fprintf(out, "\nOn %s. s: a shell there · Enter: check it · n: next · q: end: ",
                    where);
        else
            fprintf(out, "\nOn %s%s. s: a shell there · Enter: next (graded at the end) · "
                    "q: end: ", where, t);
        fflush(out);
        if (!read_line(in, line, sizeof line))
            return 0;
        if (!strcmp(line, "q"))
            return 0;
        if (!strcmp(line, "s")) {
            if (it->local)
                fprintf(out, "(This one is done on this computer.)\n");
            else
                open_shell(c, o, it->host, out);
            continue;
        }
        if (!strcmp(line, "n"))
            return 1;
        if (line[0]) {
            fprintf(out, "s, Enter%s or q.\n", o->practice ? ", n" : "");
            continue;
        }
        if (!o->practice)
            return 1;
        int r = run_check(c, it, o, a->why, sizeof a->why);
        if (r == 1) {
            fprintf(out, "Done.\n");
            if (it->explain)
                fprintf(out, "%s\n", it->explain);
            return 1;
        }
        fprintf(out, "Not yet%s%s\n", a->why[0] ? ": " : ".", a->why);
        if (r < 0)
            return 1;
    }
}

int course_quiz(const Course *c, const CourseExam *e, const QuizOpts *o, FILE *in, FILE *out)
{
    size_t n = e->nitems;
    size_t want = o->count > 0 ? (size_t)o->count : e->count > 0 ? (size_t)e->count : n;
    if (want > n)
        want = n;
    int minutes = o->minutes >= 0 ? o->minutes : e->minutes;
    if (o->practice)
        minutes = 0;
    rng_state = o->seed ? o->seed : (unsigned long long)time(NULL) ^ ((unsigned long long)getpid() << 20);
    if (!rng_state)
        rng_state = 88172645463325252ULL;
    size_t *order = xmalloc(n * sizeof *order);
    for (size_t i = 0; i < n; i++)
        order[i] = i;
    for (size_t i = n; i > 1; i--) {        /* (Fisher-Yates) */
        size_t j = (size_t)(rng() % i);
        size_t t = order[i - 1];
        order[i - 1] = order[j];
        order[j] = t;
    }
    Asked *a = xmalloc((want ? want : 1) * sizeof *a);
    memset(a, 0, (want ? want : 1) * sizeof *a);
    size_t tasks = 0;
    for (size_t i = 0; i < want; i++) {
        a[i].it = &e->items[order[i]];
        tasks += a[i].it->kind == ITEM_TASK;
    }
    free(order);

    fprintf(out, "%s: %s. %zu item%s%s", c->title, e->name, want, want == 1 ? "" : "s",
            tasks ? "" : ".");
    if (tasks)
        fprintf(out, " (%zu done on the lab).", tasks);
    if (minutes)
        fprintf(out, " %d minutes.", minutes);
    if (o->practice)
        fprintf(out, " Practice: answers shown as you go.");
    fprintf(out, "\n");
    if (e->intro && *e->intro)
        fprintf(out, "\n%s\n", e->intro);
    if (tasks && (e->lab || e->setup)) {
        fprintf(out, "\nGetting the lab ready...\n");
        fflush(out);
        if (course_exam_start(c, e, o->ssh_command, o->local_ok, out) != 0) {
            fprintf(out, "The lab could not be made ready: is it up (lab/up)?\n");
            free(a);
            return -1;
        }
    }
    fprintf(out, "\nPress Enter to start.");
    fflush(out);
    char line[64];
    if (!read_line(in, line, sizeof line) || !strcmp(line, "q")) {
        fprintf(out, "\n");
        free(a);
        return -1;
    }

    time_t start = time(NULL);
    long limit = (long)minutes * 60;
    q_start = start;
    q_limit = limit;
    q_warned = 0;
    int up = 0;
    for (size_t i = 0; i < want && !up; i++) {
        long left = limit - (long)(time(NULL) - start);
        if (limit && left <= 0) {
            up = 1;
            break;
        }
        show_item(out, a[i].it, i, want, left, limit > 0);
        if (!ask(c, o, &a[i], in, out))
            break;
    }
    /* what was skipped, while there is time */
    size_t skipped = 0;
    for (size_t i = 0; i < want; i++)
        skipped += a[i].it->kind == ITEM_CHOICE ? !a[i].answer : 0;
    if (!up && skipped && (!limit || time(NULL) - start < limit) && o->interactive) {
        fprintf(out, "\n%zu question%s not answered. Go back to them? [y/N] ", skipped,
                skipped == 1 ? "" : "s");
        fflush(out);
        if (read_line(in, line, sizeof line) && (line[0] == 'y' || line[0] == 'Y'))
            for (size_t i = 0; i < want; i++) {
                if (a[i].it->kind != ITEM_CHOICE || a[i].answer)
                    continue;
                long left = limit - (long)(time(NULL) - start);
                if (limit && left <= 0) {
                    up = 1;
                    break;
                }
                show_item(out, a[i].it, i, want, left, limit > 0);
                if (!ask(c, o, &a[i], in, out))
                    break;
            }
    }
    long used = (long)(time(NULL) - start);
    if (up || (limit && used >= limit)) {
        fprintf(out, "\nTime is up.\n");
        if (used > limit && limit)
            used = limit;
    }

    /* grading */
    int any_task = 0;
    for (size_t i = 0; i < want; i++)
        any_task |= a[i].it->kind == ITEM_TASK;
    if (any_task) {
        if (e->reboot) {
            int go = 1;
            if (o->interactive) {
                fprintf(out, "\nThe exam is graded after a reboot: reboot %s now? [Y/n] ",
                        e->reboot);
                fflush(out);
                if (read_line(in, line, sizeof line) && (line[0] == 'n' || line[0] == 'N'))
                    go = 0;
            }
            if (go && o->ssh_ok)
                course_reboot_host(c, e->reboot, o->ssh_command, out);
        }
        fprintf(out, "\nGrading the tasks on the lab...\n");
        fflush(out);
    }
    int right = 0;
    for (size_t i = 0; i < want; i++) {
        if (a[i].it->kind == ITEM_CHOICE)
            a[i].passed = a[i].answer == a[i].it->correct;
        else
            a[i].passed = run_check(c, a[i].it, o, a[i].why, sizeof a[i].why) == 1;
        right += a[i].passed;
    }
    int pct = want ? (int)(right * 100 / (int)want) : 0;
    char used_s[32];
    clock_text(used, used_s, sizeof used_s);
    fprintf(out, "\n%s: %d of %zu right (%d%%), in %s.", e->name, right, want, pct, used_s);
    if (e->pass)
        fprintf(out, " Pass mark %d%%: %s.", e->pass, pct >= e->pass ? "passed" : "not yet");
    fprintf(out, "\n");

    int shown = 0;
    for (size_t i = 0; i < want; i++) {
        const CourseItem *it = a[i].it;
        if (a[i].passed)
            continue;
        if (!shown++)
            fprintf(out, "\nMissed:\n");
        char head[200];
        first_line(it->text, head, sizeof head);
        fprintf(out, "\n%zu. %s\n", i + 1, head);
        if (it->kind == ITEM_CHOICE) {
            char got[16], want_l[16];
            letters(a[i].answer, got);
            letters(it->correct, want_l);
            fprintf(out, "   you: %s · right: %s", got[0] ? got : "-", want_l);
            for (size_t k = 0; k < it->options.len; k++)
                if (it->correct & (1u << k))
                    fprintf(out, "\n   %c) %s", (char)('a' + k), it->options.items[k]);
            fprintf(out, "\n");
        } else {
            fprintf(out, "   not done%s%s\n", a[i].why[0] ? ": " : "", a[i].why);
        }
        if (it->explain)
            fprintf(out, "   %s\n", it->explain);
    }
    {
        const CourseItem **its = xmalloc((want ? want : 1) * sizeof *its);
        int *ok = xmalloc((want ? want : 1) * sizeof *ok);
        size_t seen = 0;
        for (size_t i = 0; i < want; i++)
            if ((a[i].seen && a[i].answer) || a[i].it->kind == ITEM_TASK) { /* (answered) */
                its[seen] = a[i].it;
                ok[seen++] = a[i].passed;
            }
        course_history_quiz(c, e, o->review ? "review" : o->practice ? "practice" : "exam", pct,
                            right, want, its, ok, seen);
        free(its);
        free(ok);
    }
    char rel[300];
    write_record(c, e, o, a, want, right, pct, used, rel, sizeof rel);
    if (rel[0])
        fprintf(out, "\nKept in the course's notes (cnotes course %s): %s\n", c->dir, rel);
    free(a);
    return pct;
}
