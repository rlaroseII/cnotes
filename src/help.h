#ifndef HELP_H
#define HELP_H

/*
 * The help cards: ? in cnotes, cnotes help TOPIC. A card per topic, made of
 * examples; written in docs/HELP.md, built into help_data.c by
 * tools/help_cards.py.
 */
#include <stddef.h>
#include <stdio.h>
#include <time.h>

#include "util.h"

/* What an example is, which says what Enter does with it in cnotes. */
enum {
    HX_GROUP,       /* not an example: a heading inside the card */
    HX_NOTE,        /* text for a note: Enter puts it in the note */
    HX_KEY,         /* a key to press: Enter copies it */
    HX_CMD,         /* a shell or : command: Enter copies it */
    HX_SEARCH,      /* a search: Enter searches for it */
    HX_CONF,        /* a line of the settings file: Enter copies it */
    HX_VIM,         /* keys or a command in Vim, as you edit a note: Enter copies it */
};

typedef struct {
    int kind;
    const char *what;       /* what it does (HX_GROUP: the heading) */
    const char *text;       /* the example, lines joined by \n */
} HelpEx;

typedef struct {
    const char *title;
    const char *guide;      /* the guide's chapter, as a practice vault note */
    const char *also;       /* other names, comma-separated */
    const char *intro;
    const HelpEx *ex;
    int n;
} HelpCard;

extern const HelpCard HELP_CARDS[];
extern const int HELP_NCARDS;

/* The example's text with {%date%}, {%date+N%} and {%date-N%} as dates
 * (YYYY-MM-DD) counted from `now`. Free it. */
char *help_expand(const char *text, time_t now);

/* The card called `word`: its title, the start of its title or of a word
 * in it, or one of its other names (any case). -1 if none. */
int help_find(const char *word);

/* Does example i of card c match the filter `q` (any case, accents
 * ignored: its words, its description, or the card's title)? An empty
 * filter matches every example; a heading never matches. */
int help_matches(const HelpCard *c, int i, const char *q);
/* How many of card c's examples match `q`. */
int help_count(const HelpCard *c, const char *q);

/* A word for the kind of example, shown beside its description: "key",
 * "command", "search", "setting", or "" for note text. */
const char *help_kind_word(int kind);

/* `s` without its `backticks`, appended to out. */
void help_plain(const char *s, Buf *out);

/*
 * The note's text with `example` put in: properties (an example between
 * --- lines) go into the note's own, the ones it has not got yet, made if
 * it has none; anything else goes at the end, after a blank line unless
 * both are list items, or both lines only a link or an embed. Sets *first
 * and *last to the file lines the example landed on (from 1). NULL, with the reason in `why`, if nothing would
 * change (the note has those properties) or it cannot be done.
 */
char *help_insert(const char *note, const char *example, size_t *first, size_t *last,
                  char *why, size_t wn);

/* cnotes help: the topics; one card as text; all of them (or one) as JSON. */
void help_print_list(FILE *f);
void help_print_card(FILE *f, int card, time_t now);
void help_print_json(FILE *f, int card, time_t now);

#endif
