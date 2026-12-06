/*
 * A course's history (what was done, and how) and what is made from it:
 * the hints and solutions shown so far, the readiness report (--progress),
 * and the questions to review (--review).
 *
 * The history is $XDG_STATE_HOME/cnotes/courses/NAME/history, a line per
 * event, tab-separated: time, kind, then the kind's fields. Lessons are
 * named by their file without its number ("api-gateway.md"), steps and
 * items by their heading, so that renumbering a course keeps its history.
 *
 *   step   LESSON STEP alone|hint|solution     a step passed, and with what help
 *   skip   LESSON STEP                         passed over (Ctrl-T n)
 *   help   LESSON STEP hint|solution           help shown
 *   quiz   EXAM PERCENT RIGHT ASKED exam|practice|review
 *   item   EXAM ITEM 1|0                       a question or task, right or not
 */
#define _XOPEN_SOURCE 700
#include "course.h"
#include "util.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

/* --- the history ------------------------------------------------------------ */

/* A field: no tab, no newline. */
static void put_field(Buf *b, const char *s)
{
    buf_adds(b, "\t");
    for (; s && *s; s++)
        buf_add(b, (*s == '\t' || *s == '\n' || *s == '\r') ? " " : s, 1);
}

char *course_lesson_key(const CourseLesson *l)
{
    const char *f = strrchr(l->file, '/');
    f = f ? f + 1 : l->file;
    const char *p = f;
    while (isdigit((unsigned char)*p))
        p++;
    while (*p == '-' || *p == '_' || *p == ' ')
        p++;
    return xstrdup(*p ? p : f);
}

char *course_item_key(const CourseItem *it)
{
    return xstrndup(it->text, strcspn(it->text, "\n"));
}

char *course_exam_key(const CourseExam *e)
{
    const char *f = strrchr(e->file, '/');
    return xstrdup(f ? f + 1 : e->file);
}

void course_history_add(const Course *c, const char *kind, const char *a, const char *b,
                        const char *v)
{
    char *path = course_state_file(c, "history");
    if (!path)
        return;
    char *had = read_file(path);
    Buf out = {0};
    if (had)
        buf_adds(&out, had);
    char t[32];
    snprintf(t, sizeof t, "%lld", (long long)cn_now());
    buf_adds(&out, t);
    put_field(&out, kind);
    put_field(&out, a);
    put_field(&out, b ? b : "");
    put_field(&out, v ? v : "");
    buf_adds(&out, "\n");
    cn_mkdir_parents(path);
    write_file_atomic(path, out.s, out.len);
    buf_free(&out);
    free(had);
    free(path);
}

void course_history_load(const Course *c, CourseHistory *h)
{
    memset(h, 0, sizeof *h);
    char *path = course_state_file(c, "history");
    char *text = path ? read_file(path) : NULL;
    free(path);
    size_t cap = 0;
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = '\0';
        char *f[5] = {0};
        int nf = 0;
        for (char *p = line; nf < 5;) {
            f[nf++] = p;
            char *tab = strchr(p, '\t');
            if (!tab)
                break;
            *tab = '\0';
            p = tab + 1;
        }
        if (nf < 3)
            continue;
        if (h->n == cap) {
            cap = cap ? cap * 2 : 64;
            h->ev = xrealloc(h->ev, cap * sizeof *h->ev);
        }
        CourseEvent *e = &h->ev[h->n++];
        e->when = (time_t)strtoll(f[0], NULL, 10);
        e->kind = xstrdup(f[1]);
        e->a = xstrdup(f[2]);
        e->b = xstrdup(nf > 3 ? f[3] : "");
        e->v = xstrdup(nf > 4 ? f[4] : "");
    }
    free(text);
}

void course_history_free(CourseHistory *h)
{
    for (size_t i = 0; i < h->n; i++) {
        free(h->ev[i].kind);
        free(h->ev[i].a);
        free(h->ev[i].b);
        free(h->ev[i].v);
    }
    free(h->ev);
    memset(h, 0, sizeof *h);
}

unsigned course_step_help(const CourseHistory *h, const char *lesson, const char *step)
{
    unsigned m = 0;
    for (size_t i = 0; i < h->n; i++) {
        const CourseEvent *e = &h->ev[i];
        if (strcmp(e->kind, "help") || strcmp(e->a, lesson) || strcmp(e->b, step))
            continue;
        m |= !strcmp(e->v, "solution") ? 3u : 1u;   /* (a solution shown: the hint too) */
    }
    return m;
}

const char *course_step_hint(const CourseStep *s)
{
    return s->hint ? s->hint : s->reading;
}

/* --- the solutions note ------------------------------------------------------ */

char *course_solutions_text(const Course *c, size_t lesson, const CourseHistory *h, int all)
{
    const CourseLesson *l = &c->lessons[lesson];
    char *key = course_lesson_key(l);
    Buf s = {0};
    int any = 0;
    for (size_t k = 0; k < l->nsteps; k++) {
        const CourseStep *st = &l->steps[k];
        unsigned m = all ? 3u : course_step_help(h, key, st->heading);
        const char *hint = course_step_hint(st);
        if (!m || (!st->solution && !hint))
            continue;
        if (!s.len) {
            buf_adds(&s, "# Solutions: ");
            buf_adds(&s, l->title);
            buf_adds(&s, all ? "\n\nFor when you are stuck. Try it first: the exam has no "
                               "solutions.\n"
                             : "\n\nThe hints and solutions you have asked for (`h` in the "
                               "box). The rest are here once the lesson is done.\n");
        }
        any = 1;
        buf_adds(&s, "\n## ");
        buf_adds(&s, st->heading);
        buf_adds(&s, "\n\n");
        if (hint && (!all || !st->solution || (m & 2u) == 0)) {
            buf_adds(&s, "Hint: ");
            buf_adds(&s, hint);
            buf_adds(&s, "\n\n");
        }
        if ((m & 2u) && st->solution) {
            buf_adds(&s, st->sol_local ? "On this computer:\n\n```sh\n" : "```sh\n");
            buf_adds(&s, st->solution);
            buf_adds(&s, "```\n");
        } else if (!all && st->solution) {
            buf_adds(&s, "(`h` again: the solution.)\n");
        }
    }
    free(key);
    if (!any) {
        buf_free(&s);
        return NULL;
    }
    return buf_take(&s);
}

/* --- --progress --------------------------------------------------------------- */

typedef struct {
    const char *name;
    int lessons, done;
    int alone, hinted, solved, skipped;
    int exam;               /* an exam of the same name: its index, or -1 */
    int tries, last, best;  /* that exam's scores (not practice, not review) */
    double score;           /* 0..1: how ready */
} Section;

static int find_exam(const Course *c, const char *name)
{
    for (size_t i = 0; i < c->nexams; i++)
        if (!strcasecmp(c->exams[i].name, name))
            return (int)i;
    return -1;
}

/* The latest outcome of each step of a lesson: counted once each. */
static void count_steps(const Course *c, size_t li, const CourseHistory *h, Section *s)
{
    const CourseLesson *l = &c->lessons[li];
    char *key = course_lesson_key(l);
    for (size_t k = 0; k < l->nsteps; k++) {
        const char *how = NULL;
        for (size_t i = 0; i < h->n; i++) {
            const CourseEvent *e = &h->ev[i];
            if (strcmp(e->a, key) || strcmp(e->b, l->steps[k].heading))
                continue;
            if (!strcmp(e->kind, "step"))
                how = e->v;
            else if (!strcmp(e->kind, "skip"))
                how = "skip";
        }
        if (!how)
            continue;
        if (!strcmp(how, "alone"))
            s->alone++;
        else if (!strcmp(how, "hint"))
            s->hinted++;
        else if (!strcmp(how, "solution"))
            s->solved++;
        else
            s->skipped++;
    }
    free(key);
}

static void exam_scores(const Course *c, const CourseHistory *h, int ex, int *tries, int *last,
                        int *best)
{
    *tries = 0;
    *last = *best = -1;
    char *key = course_exam_key(&c->exams[ex]);
    for (size_t i = 0; i < h->n; i++) {
        const CourseEvent *e = &h->ev[i];
        if (strcmp(e->kind, "quiz") || strcmp(e->a, key))
            continue;
        int pct = 0, right = 0, asked = 0;
        char mode[16] = "";
        if (sscanf(e->b, "%d", &pct) != 1 || sscanf(e->v, "%d %d %15s", &right, &asked, mode) < 3 ||
            strcmp(mode, "exam"))
            continue;
        (*tries)++;
        *last = pct;
        if (pct > *best)
            *best = pct;
    }
    free(key);
}

static int by_score(const void *x, const void *y)
{
    const Section *a = x, *b = y;
    return a->score < b->score ? -1 : a->score > b->score;
}

/* Questions missed and not yet right twice in a row since: how many. */
static size_t pending_reviews(const Course *c, const CourseHistory *h, int only);

int course_report(const Course *c, FILE *out)
{
    CourseHistory h;
    course_history_load(c, &h);
    CourseProgress p;
    course_progress_load(c, &p);
    Section *sec = xmalloc((c->nlessons + 1) * sizeof *sec);
    size_t ns = 0;
    int done_all = 0;
    for (size_t i = 0; i < c->nlessons; i++) {
        const char *name = c->lessons[i].section ? c->lessons[i].section : "Lessons";
        size_t k = 0;
        while (k < ns && strcmp(sec[k].name, name))
            k++;
        if (k == ns) {
            memset(&sec[ns], 0, sizeof sec[ns]);
            sec[ns].name = name;
            sec[ns].exam = find_exam(c, name);
            ns++;
        }
        sec[k].lessons++;
        if (p.done & (1ull << i)) {
            sec[k].done++;
            done_all++;
        }
        count_steps(c, i, &h, &sec[k]);
    }
    for (size_t k = 0; k < ns; k++) {
        Section *s = &sec[k];
        int passed = s->alone + s->hinted + s->solved + s->skipped;
        double lessons = s->lessons ? (double)s->done / s->lessons : 0;
        double alone = passed ? (s->alone + 0.5 * s->hinted) / passed : 0;
        s->score = (lessons + alone) / 2;
        if (s->exam >= 0) {
            exam_scores(c, &h, s->exam, &s->tries, &s->last, &s->best);
            if (s->best >= 0)
                s->score = (lessons + alone + s->best / 100.0) / 3;
        }
    }
    qsort(sec, ns, sizeof *sec, by_score);

    fprintf(out, "%s: how ready you are\n\n", c->title);
    fprintf(out, "Lessons: %d of %zu done.\n", done_all, c->nlessons);
    fprintf(out, "\nBy section, the weakest first:\n");
    for (size_t k = 0; k < ns; k++) {
        const Section *s = &sec[k];
        int passed = s->alone + s->hinted + s->solved + s->skipped;
        fprintf(out, "\n  %s  (%d%%)\n", s->name, (int)(s->score * 100 + 0.5));
        fprintf(out, "    lessons %d of %d done", s->done, s->lessons);
        if (passed)
            fprintf(out, "; steps: %d on your own, %d with a hint, %d from the solution%s",
                    s->alone, s->hinted, s->solved, s->skipped ? "," : "");
        if (s->skipped)
            fprintf(out, " %d skipped", s->skipped);
        fprintf(out, "\n");
        if (s->exam >= 0) {
            if (s->tries)
                fprintf(out, "    practice exam: last %d%%, best %d%% (%d tr%s)\n", s->last,
                        s->best, s->tries, s->tries == 1 ? "y" : "ies");
            else
                fprintf(out, "    practice exam: not taken yet\n");
        }
    }
    int any_other = 0;
    for (size_t i = 0; i < c->nexams; i++) {
        int in_sec = 0;
        for (size_t k = 0; k < ns; k++)
            in_sec |= sec[k].exam == (int)i;
        if (in_sec)
            continue;
        if (!any_other++)
            fprintf(out, "\nPractice exams:\n");
        int tries, last, best;
        exam_scores(c, &h, (int)i, &tries, &last, &best);
        const CourseExam *e = &c->exams[i];
        if (tries)
            fprintf(out, "  %s: last %d%%, best %d%% (%d tr%s)%s\n", e->name, last, best, tries,
                    tries == 1 ? "y" : "ies",
                    e->pass ? (best >= e->pass ? ", passed" : ", not passed yet") : "");
        else
            fprintf(out, "  %s: not taken yet\n", e->name);
    }
    size_t rev = pending_reviews(c, &h, -1);

    fprintf(out, "\nNext:\n");
    if (ns && sec[0].done < sec[0].lessons) {
        for (size_t i = 0; i < c->nlessons; i++) {
            const char *name = c->lessons[i].section ? c->lessons[i].section : "Lessons";
            if (!strcmp(name, sec[0].name) && !(p.done & (1ull << i))) {
                fprintf(out, "  - lesson %zu, %s (%s, your weakest section)\n", i + 1,
                        *c->lessons[i].title ? c->lessons[i].title : c->lessons[i].file, name);
                break;
            }
        }
    }
    if (rev)
        fprintf(out, "  - %zu missed question%s to review: cnotes course %s --review\n", rev,
                rev == 1 ? "" : "s", c->dir);
    for (size_t k = 0; k < ns; k++)
        if (sec[k].exam >= 0 && sec[k].done == sec[k].lessons && !sec[k].tries) {
            fprintf(out, "  - the %s practice exam: cnotes course %s --quiz --exam \"%s\"\n",
                    sec[k].name, c->dir, c->exams[sec[k].exam].name);
            break;
        }
    if ((size_t)done_all == c->nlessons && !rev)
        for (size_t i = 0; i < c->nexams; i++) {
            int tries, last, best;
            exam_scores(c, &h, (int)i, &tries, &last, &best);
            if (!tries || (c->exams[i].pass && best < c->exams[i].pass)) {
                fprintf(out, "  - %s: cnotes course %s --quiz --exam \"%s\"\n",
                        c->exams[i].name, c->dir, c->exams[i].name);
                break;
            }
        }
    fprintf(out, "\nA step done \"on your own\" took no hint or solution. Scores count timed "
                 "exams, not practice or review.\n");
    free(sec);
    course_history_free(&h);
    return 0;
}

/* --- --review ----------------------------------------------------------------- */

/* An item to review: missed, and not right twice in a row since. */
static int needs_review(const CourseHistory *h, const char *exam, const char *item)
{
    int missed = 0, streak = 0;
    for (size_t i = 0; i < h->n; i++) {
        const CourseEvent *e = &h->ev[i];
        if (strcmp(e->kind, "item") || strcmp(e->a, exam) || strcmp(e->b, item))
            continue;
        if (!strcmp(e->v, "1")) {
            streak++;
        } else {
            missed = 1;
            streak = 0;
        }
    }
    return missed && streak < 2;
}

static size_t pending_reviews(const Course *c, const CourseHistory *h, int only)
{
    size_t n = 0;
    for (size_t x = 0; x < c->nexams; x++) {
        if (only >= 0 && (size_t)only != x)
            continue;
        char *ek = course_exam_key(&c->exams[x]);
        for (size_t i = 0; i < c->exams[x].nitems; i++) {
            const CourseItem *it = &c->exams[x].items[i];
            if (it->kind != ITEM_CHOICE)
                continue;
            char *ik = course_item_key(it);
            n += (size_t)needs_review(h, ek, ik);
            free(ik);
        }
        free(ek);
    }
    return n;
}

void course_history_quiz(const Course *c, const CourseExam *e, const char *mode, int pct,
                         int right, size_t asked, const CourseItem *const *items,
                         const int *passed, size_t n)
{
    char *ek = course_exam_key(e);
    char pb[16], rb[64];
    snprintf(pb, sizeof pb, "%d", pct);
    snprintf(rb, sizeof rb, "%d %zu %s", right, asked, mode);
    if (strcmp(mode, "review"))
        course_history_add(c, "quiz", ek, pb, rb);
    free(ek);
    for (size_t i = 0; i < n; i++) {
        const CourseExam *from = e;
        /* (a review's items are copies, from several exams: each to its own) */
        for (size_t x = 0; x < c->nexams; x++)
            for (size_t j = 0; j < c->exams[x].nitems; j++)
                if (c->exams[x].items[j].text == items[i]->text)
                    from = &c->exams[x];
        char *k = course_exam_key(from), *ik = course_item_key(items[i]);
        course_history_add(c, "item", k, ik, passed[i] ? "1" : "0");
        free(k);
        free(ik);
    }
}

int course_review(const Course *c, int only, const QuizOpts *o, FILE *in, FILE *out)
{
    CourseHistory h;
    course_history_load(c, &h);
    CourseExam r;
    memset(&r, 0, sizeof r);
    static char rfile[] = "questions/review";
    r.file = only >= 0 ? c->exams[only].file : rfile;
    size_t cap = 0, tasks_missed = 0;
    for (size_t x = 0; x < c->nexams; x++) {
        if (only >= 0 && (size_t)only != x)
            continue;
        char *ek = course_exam_key(&c->exams[x]);
        for (size_t i = 0; i < c->exams[x].nitems; i++) {
            const CourseItem *it = &c->exams[x].items[i];
            char *ik = course_item_key(it);
            if (needs_review(&h, ek, ik)) {
                if (it->kind != ITEM_CHOICE) {
                    tasks_missed++;
                } else {
                    if (r.nitems == cap) {
                        cap = cap ? cap * 2 : 16;
                        r.items = xrealloc(r.items, cap * sizeof *r.items);
                    }
                    r.items[r.nitems++] = *it;      /* (a shallow copy: not freed here) */
                }
            }
            free(ik);
        }
        free(ek);
    }
    course_history_free(&h);
    if (tasks_missed)
        fprintf(out, "(%zu missed task%s on the lab: practise %s with --practice --exam.)\n",
                tasks_missed, tasks_missed == 1 ? "" : "s", tasks_missed == 1 ? "it" : "them");
    if (!r.nitems) {
        fprintf(out, "Nothing to review: every question you missed has been right twice in a "
                     "row since.\n");
        free(r.items);
        return 0;
    }
    char name[200];
    snprintf(name, sizeof name, "Review%s%s", only >= 0 ? ": " : "",
             only >= 0 ? c->exams[only].name : "");
    r.name = name;
    static char intro[] = "Questions you missed before, until each is right twice in a row. "
                          "Answers are shown as you go.";
    r.intro = intro;
    QuizOpts ro = *o;
    ro.practice = 1;
    ro.review = 1;
    ro.count = 0;
    ro.minutes = 0;
    int rc = course_quiz(c, &r, &ro, in, out);
    free(r.items);
    return rc < 0 ? -1 : 0;
}
