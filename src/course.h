#ifndef COURSE_H
#define COURSE_H
#include <stdio.h>
#include <sys/types.h>
#include <time.h>
#include "util.h"

/*
 * Course packs (docs/COURSES.md): lessons kept outside cnotes, in a folder of
 * Markdown files, whose steps are checked on real computers over ssh. This
 * is the core: loading a pack, its vault, its progress, the commands its
 * checks run, and --verify. The box that shows the lessons is the
 * tutorial's (ui_tutorial.c).
 */

enum { CHECK_NONE, CHECK_REMOTE, CHECK_LOCAL, CHECK_REBOOTED };

#define COURSE_MAX_LESSONS 64       /* the done mask's bits */
#define COURSE_MAX_STEPS   63
#define COURSE_MAX_SAY     700      /* what the box shows */
#define COURSE_MAX_SCRIPT  12288    /* a check or a solution: fits a pipe's buffer */

typedef struct {
    char *heading;          /* the step's name */
    char *say;              /* what the box says */
    int kind;               /* CHECK_* */
    char *host;             /* where its check runs (remote, rebooted) */
    char *check;            /* the check's script ("" for a bare rebooted) */
    char *solution;         /* how it is done, or NULL */
    int sol_local;          /* the solution runs here */
    char *sol_host;         /* else on this host */
    char *hint;             /* a ```hint block: a nudge, short of the answer; or NULL */
    char *reading;          /* the step's "> " lines, joined; or NULL */
    size_t line;            /* its heading's line */
} CourseStep;

typedef struct {
    char *file;             /* "lessons/01-files.md" */
    char *title, *section, *learn, *host, *lab, *needs;   /* section, lab, needs: or NULL */
    char *intro;            /* its first card: the prose before the first step */
    char *setup;            /* run on setup_host after the reset, before it starts; or NULL */
    char *setup_host;
    char *note;             /* its note: the file without check and solution blocks */
    CourseStep *steps;
    size_t nsteps;
} CourseLesson;

/* A quiz's item (in questions/NN.md): a question with options to choose from,
 * or a task done on the lab and checked there. */
enum { ITEM_CHOICE, ITEM_TASK };
#define COURSE_MAX_OPTIONS 8
#define COURSE_MAX_ITEMS 400
typedef struct {
    int kind;               /* ITEM_* */
    char *text;             /* what it asks: its heading and the Markdown under it */
    StrVec options;         /* a question's options, in order */
    unsigned correct;       /* a bit per right option (several: "choose two") */
    char *explain;          /* the "> " lines: why, or NULL */
    int local;              /* a task's check runs here */
    char *host;             /* else on this host */
    char *check;            /* a task's check */
    char *solution;         /* how it is done, or NULL */
    int sol_local;
    char *sol_host;
    size_t line;
} CourseItem;

typedef struct {
    char *file;             /* "questions/01-management.md" */
    char *name;             /* exam: */
    int count;              /* items in one quiz (0: all) */
    int minutes;            /* 0: no time limit */
    int pass;               /* percent to pass, or 0 */
    char *lab;              /* reset before it (tasks), or NULL */
    char *host;             /* tasks' host unless they say */
    char *reboot;           /* a host rebooted before the final grading, or NULL */
    char *intro;            /* the text before the first item */
    char *setup, *setup_host;
    CourseItem *items;
    size_t nitems;
    size_t ntasks;
} CourseExam;

typedef struct {
    char *dir;              /* the pack's folder, absolute */
    char *name, *title;
    char *check_shell;      /* "sh -s" unless set */
    char *ssh_config;       /* absolute, or NULL */
    char *reset;            /* as written, or NULL */
    char *device;           /* absolute: devices are reached through it (device:), or NULL */
    char *diagram;          /* absolute: prints the lab's drawing (diagram:), or NULL */
    StrVec hosts;
    char *start;            /* course.md without its frontmatter */
    CourseLesson *lessons;
    size_t nlessons;
    CourseExam *exams;      /* questions/NN.md, in name order; may be none */
    size_t nexams;
} Course;

/* Loads the pack in `dir`. 0, or -1 with what is wrong and where. */
int course_load(const char *dir, Course *c, char *err, size_t errlen);
void course_free(Course *c);

/* What the pack runs that the user agrees to: the hosts, the ssh_config's
 * and the reset's text, the local checks and solutions. Caller frees. */
char *course_trust_text(const Course *c);
/* 1 if that text was agreed to (and is unchanged), else 0. */
int course_trusted(const Course *c);
void course_trust(const Course *c);

/* $XDG_STATE_HOME/cnotes/courses/NAME/what, or NULL. Caller frees. */
char *course_state_file(const Course *c, const char *what);

/* Where you are: as the tutorial's, plus the boot id seen when a
 * `check rebooted` step began. */
typedef struct {
    int lesson, step;
    unsigned long long done;
    char boot[40];          /* "" if none */
} CourseProgress;
void course_progress_load(const Course *c, CourseProgress *p);
void course_progress_save(const Course *c, const CourseProgress *p);
void course_progress_forget(const Course *c);

/* Writes the course's notes into vault (the missing ones, or with `fresh`
 * all of them again). 0, or -1. */
int course_write_vault(const Course *c, const char *vault, int fresh);
/* A lesson's note's path in the vault ("Lessons/03 Logical volumes.md"),
 * or its records' ("records/..."), or its solutions' ("Solutions/...").
 * kind: "Lessons", "records", "Solutions". Caller frees. */
char *course_note_rel(const Course *c, size_t lesson, const char *kind);

/* The command for a check (or a solution) on `host`: ssh_command's words,
 * -F ssh_config, options that never ask and keep one connection open, the
 * host, check_shell. `control`: a folder for the kept connection, or NULL.
 * The script is the command's input. */
void course_remote_argv(const Course *c, const char *ssh_command, const char *host,
                        const char *control, StrVec *out);
/* sh -s, here. */
void course_local_argv(StrVec *out);
/* The script for a `check rebooted` step: the boot id differs from `boot`,
 * then the step's own check. NULL if boot is not a boot id. Caller frees. */
char *course_rebooted_script(const char *boot, const char *check);
/* A check's script, traced (set -x), so that a failure can say where. */
char *course_traced(const char *script);
/* A traced check's output without its trace. Caller frees. */
char *course_untraced(const char *out);
/* Why a traced check did not pass, in a line: its "# why: ..." line, if it
 * has one, with the last command it ran ("nginx is not enabled (`systemctl
 * is-enabled nginx` did not pass)"); else the last line it printed itself;
 * else the command alone; "" if none. */
void course_check_reason(const char *out, const char *check, char *buf, size_t n);

/* The script that prints the boot id. */
extern const char COURSE_BOOT_ID[];
/* Is s a boot id (hex and dashes, 32 to 36 long)? */
int course_is_boot_id(const char *s);
/* The reset's command for lesson's lab (sh -c), run in the pack's folder;
 * 0, or -1 when the lesson has none. */
int course_reset_argv(const Course *c, const CourseLesson *l, StrVec *out);

/* The lesson's setup on its host: the command (its script is l->setup).
 * 0, or -1 when the lesson has none. */
int course_setup_argv(const Course *c, const CourseLesson *l, const char *ssh_command,
                      StrVec *out);

/* A command running apart: its input written, its output (and errors)
 * kept, stopped after `secs`. */
typedef struct {
    pid_t pid;
    int fd;                 /* its output; -1 when done */
    Buf out;
    time_t started;
    int secs;
} CourseRun;
/* 0, or -1 if it could not start. cwd may be NULL. */
int course_run_start(CourseRun *r, char *const argv[], const char *cwd, const char *input,
                     int secs);
/* 1 when it has ended (*status: its exit status, -2 timed out, -1 killed
 * or could not run), 0 while it runs. wait: until it ends. */
int course_run_poll(CourseRun *r, int wait, int *status);
/* Stops it (if running) and frees its output. */
void course_run_stop(CourseRun *r);
/* Runs to the end: its exit status (-2 timed out, -1 could not run). */
int course_run(char *const argv[], const char *cwd, const char *input, int secs, Buf *out);

/* The exam whose name or file contains `name` (case ignored); -1 if none
 * or more than one does. */
int course_find_exam(const Course *c, const char *name);

/* An interactive ssh to `host` (no command): ssh_command's words, -F, the
 * host. */
void course_shell_argv(const Course *c, const char *ssh_command, const char *host, StrVec *out);
/* A check on `host`: course_remote_argv's, or for a course of devices
 * (device:), `DEVICE check HOST` (its scripts run here, $CNOTES_HOST set
 * by DEVICE). */
void course_check_argv(const Course *c, const char *ssh_command, const char *host,
                       const char *control, StrVec *out);
/* course_run_script for a check. */
int course_run_check(const Course *c, const char *ssh_command, int local, const char *host,
                     const char *script, int secs, Buf *out);
/* `DEVICE console HOST`, as one line for a shell (a course of devices), or
 * NULL. Caller frees. */
char *course_console_line(const Course *c, const char *host);

/* A script on host (or here, local) with check_shell, its output kept:
 * its exit status (-2 timed out, -1 could not run). */
int course_run_script(const Course *c, const char *ssh_command, int local, const char *host,
                      const char *script, int secs, Buf *out);
/* An exam's reset (lab:) and setup, saying what fails on out: 0 or -1. */
int course_exam_start(const Course *c, const CourseExam *e, const char *ssh_command,
                      int local_ok, FILE *out);

/* A quiz (quiz.c). */
typedef struct {
    int count;              /* 0: the exam's */
    int minutes;            /* -1: the exam's; 0: none */
    int practice;           /* answers and checks shown as you go */
    unsigned long seed;     /* 0: from the clock */
    const char *ssh_command;
    int local_ok, ssh_ok;   /* settings: local_run, ssh in protocols */
    int interactive;        /* a terminal: s opens a shell */
    const char *vault;      /* where its record goes (records/), or NULL */
    int review;             /* --review: kept in the history as a review, not a score */
} QuizOpts;
/* Runs exam e: reads answers from in, writes to out. Returns the score in
 * percent (0-100), or -1 if it could not run. */
int course_quiz(const Course *c, const CourseExam *e, const QuizOpts *o, FILE *in, FILE *out);

/* --verify: lesson -1 for all. Writes the report to out; 0 when every check
 * passed after its solution. */
int course_verify(const Course *c, const char *ssh_command, int lesson, int local_ok,
                  FILE *out);
/* --verify --exam: exam e's tasks, each: the check (should fail), its
 * solution, the check (must pass); its reset and setup first. Lessons
 * with -1 for e verify every exam with tasks after the lessons. 0 when
 * every check passed after its solution. */
/* Reboots HOST (systemctl reboot) and waits up to 5 minutes for it: 1 when
 * it is back. */
int course_reboot_host(const Course *c, const char *host, const char *ssh, FILE *out);
int course_verify_exam(const Course *c, const CourseExam *e, const char *ssh_command,
                       int local_ok, FILE *out);

/* --- the history, and what is made from it (course_report.c) --------------- */

typedef struct {
    time_t when;
    char *kind, *a, *b, *v;
} CourseEvent;
typedef struct {
    CourseEvent *ev;
    size_t n;
} CourseHistory;

/* A lesson's name in the history: its file without the number. */
char *course_lesson_key(const CourseLesson *l);
/* An exam's: its file's name. An item's: its heading. Callers free. */
char *course_exam_key(const CourseExam *e);
char *course_item_key(const CourseItem *it);
void course_history_add(const Course *c, const char *kind, const char *a, const char *b,
                        const char *v);
void course_history_load(const Course *c, CourseHistory *h);
void course_history_free(CourseHistory *h);
/* The help shown for a step so far: 1 a hint, 3 its solution (and hint). */
unsigned course_step_help(const CourseHistory *h, const char *lesson, const char *step);
/* A step's hint: its hint block, else its "> " lines; NULL if none. */
const char *course_step_hint(const CourseStep *s);
/* A lesson's Solutions note: every step's (all), or the help shown so far;
 * NULL when there is nothing to show. Caller frees. */
char *course_solutions_text(const Course *c, size_t lesson, const CourseHistory *h, int all);
/* A quiz's results into the history: mode "exam", "practice" or "review". */
void course_history_quiz(const Course *c, const CourseExam *e, const char *mode, int pct,
                         int right, size_t asked, const CourseItem *const *items,
                         const int *passed, size_t n);
/* --progress: how ready, by section, the weakest first, and what to do next. */
int course_report(const Course *c, FILE *out);
/* --review: the questions missed (of exam `only`, or of all with -1) and
 * not right twice in a row since, as a practice quiz. 0, or -1. */
int course_review(const Course *c, int only, const QuizOpts *o, FILE *in, FILE *out);

#endif
