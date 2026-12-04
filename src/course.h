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

typedef struct {
    char *dir;              /* the pack's folder, absolute */
    char *name, *title;
    char *check_shell;      /* "sh -s" unless set */
    char *ssh_config;       /* absolute, or NULL */
    char *reset;            /* as written, or NULL */
    StrVec hosts;
    char *start;            /* course.md without its frontmatter */
    CourseLesson *lessons;
    size_t nlessons;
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

/* --verify: lesson -1 for all. Writes the report to out; 0 when every check
 * passed after its solution. */
int course_verify(const Course *c, const char *ssh_command, int lesson, int local_ok,
                  FILE *out);

#endif
