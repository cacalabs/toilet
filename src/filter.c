/*
 *  TOIlet        The Other Implementation’s letters
 *  Copyright (c) 2006 Sam Hocevar <sam@hocevar.net>
 *                All Rights Reserved
 *
 *  This program is free software. It comes without any warranty, to
 *  the extent permitted by applicable law. You can redistribute it
 *  and/or modify it under the terms of the Do What The Fuck You Want
 *  To Public License, Version 2, as published by Sam Hocevar. See
 *  http://sam.zoy.org/wtfpl/COPYING for more details.
 */

/*
 * This file contains post-processing filter functions.
 */

#include "config.h"

#if defined(HAVE_INTTYPES_H)
#   include <inttypes.h>
#endif
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <caca.h>

#include "toilet.h"
#include "filter.h"

static void filter_crop(context_t *, void const *, char const *);
static void filter_palette(context_t *, void const *, char const *);
static void filter_flip(context_t *, void const *, char const *);
static void filter_flop(context_t *, void const *, char const *);
static void filter_180(context_t *, void const *, char const *);
static void filter_left(context_t *, void const *, char const *);
static void filter_right(context_t *, void const *, char const *);
static void filter_border(context_t *, void const *, char const *);

/* A colour palette: the colour cycle plus the geometry that walks it.
 * The colour index for a cell is ((x / xstep + y + lines) / div) modulo
 * the number of colours, which reproduces the historical rainbow
 * (xstep 2, div 1) and metal (xstep 8, div 2) effects exactly. Adding
 * a palette is adding one row to the lookup table below. */
struct palette
{
    unsigned char const *colors;
    unsigned int ncolors;
    unsigned int xstep;
    unsigned int div;
};

#define PALETTE(name, xstep, div, ...) \
    static unsigned char const name##_colors[] = { __VA_ARGS__ }; \
    static struct palette const name = \
        { name##_colors, sizeof(name##_colors), xstep, div }

PALETTE(rainbow, 2, 1, CACA_LIGHTMAGENTA, CACA_LIGHTRED, CACA_YELLOW,
        CACA_LIGHTGREEN, CACA_LIGHTCYAN, CACA_LIGHTBLUE);
PALETTE(metal, 8, 2, CACA_LIGHTBLUE, CACA_BLUE, CACA_LIGHTGRAY,
        CACA_DARKGRAY);
PALETTE(neon, 2, 1, CACA_LIGHTGREEN, CACA_LIGHTCYAN, CACA_LIGHTMAGENTA,
        CACA_LIGHTBLUE);
PALETTE(sunset, 2, 1, CACA_LIGHTRED, CACA_BROWN, CACA_YELLOW,
        CACA_LIGHTMAGENTA, CACA_MAGENTA);
PALETTE(ice, 2, 1, CACA_LIGHTGRAY, CACA_LIGHTCYAN, CACA_LIGHTBLUE,
        CACA_CYAN);
PALETTE(toxic, 2, 1, CACA_LIGHTGREEN, CACA_GREEN, CACA_YELLOW);
PALETTE(candy, 2, 1, CACA_LIGHTMAGENTA, CACA_LIGHTCYAN, CACA_YELLOW,
        CACA_LIGHTGREEN);
PALETTE(ember, 2, 1, CACA_YELLOW, CACA_BROWN, CACA_LIGHTRED);
PALETTE(vapor, 2, 1, CACA_LIGHTMAGENTA, CACA_MAGENTA, CACA_LIGHTCYAN,
        CACA_LIGHTGRAY);
PALETTE(phosphor, 2, 1, CACA_LIGHTGREEN, CACA_GREEN, CACA_CYAN);
PALETTE(ultraviolet, 2, 1, CACA_MAGENTA, CACA_LIGHTMAGENTA,
        CACA_LIGHTBLUE, CACA_BLUE);
PALETTE(blood, 2, 1, CACA_LIGHTRED, CACA_RED, CACA_LIGHTMAGENTA,
        CACA_DARKGRAY);

struct
{
    char const *name;
    void (*function)(context_t *, void const *, char const *);
    void const *data;
    char const *description;
}
const lookup[] =
{
    { "crop", filter_crop, NULL, "crop unused blanks" },
    { "rainbow", filter_palette, &rainbow, "add a rainbow colour effect" },
    { "metal", filter_palette, &metal, "add a metallic colour effect" },
    { "neon", filter_palette, &neon, "add a neon colour effect" },
    { "sunset", filter_palette, &sunset, "add a sunset colour effect" },
    { "ice", filter_palette, &ice, "add an ice colour effect" },
    { "toxic", filter_palette, &toxic, "add a toxic colour effect" },
    { "candy", filter_palette, &candy, "add a candy colour effect" },
    { "ember", filter_palette, &ember, "add an ember colour effect" },
    { "vapor", filter_palette, &vapor, "add a vaporwave colour effect" },
    { "phosphor", filter_palette, &phosphor,
      "add a phosphor colour effect" },
    { "ultraviolet", filter_palette, &ultraviolet,
      "add an ultraviolet colour effect" },
    { "blood", filter_palette, &blood, "add a blood colour effect" },
    { "flip", filter_flip, NULL, "flip horizontally" },
    { "flop", filter_flop, NULL, "flip vertically" },
    { "rotate", filter_180, NULL, NULL }, /* backwards compatibility */
    { "180", filter_180, NULL, "rotate 180 degrees" },
    { "left", filter_left, NULL, "rotate 90 degrees counterclockwise" },
    { "right", filter_right, NULL, "rotate 90 degrees clockwise" },
    { "border", filter_border, NULL, "surround text with a border" },
};

int filter_list(void)
{
    unsigned int i;

    printf("Available filters:\n");
    for(i = 0; i < sizeof(lookup) / sizeof(lookup[0]); i++)
        if(lookup[i].description)
            printf("\"%s\": %s\n", lookup[i].name, lookup[i].description);

    return 0;
}

int filter_add(context_t *cx, char const *filter)
{
    unsigned int n;
    int i;
    char *arg;

    for(;;)
    {
        while(*filter == ':')
            filter++;

        if(*filter == '\0')
            break;

        for(i = sizeof(lookup) / sizeof(lookup[0]); i--; )
            if(!strncmp(filter, lookup[i].name, strlen(lookup[i].name)))
            {
                n = strlen(lookup[i].name);
                break;
            }

        if(i == -1 || (filter[n] != ':' && filter[n] != '='
                       && filter[n] != '\0'))
        {
            fprintf(stderr, "unknown filter near `%s'\n", filter);
            return -1;
        }

        /* An argument follows '=', since ':' chains filters:
         * -F crop:neon=line:border */
        arg = NULL;
        if(filter[n] == '=')
        {
            char const *start = filter + n + 1;
            unsigned int len = strcspn(start, ":");

            if(len == 0)
            {
                fprintf(stderr, "missing argument for filter `%s'\n",
                        lookup[i].name);
                return -1;
            }
            arg = malloc(len + 1);
            memcpy(arg, start, len);
            arg[len] = '\0';
            n += 1 + len;
        }

        if(arg && lookup[i].function != filter_palette)
        {
            fprintf(stderr, "filter `%s' does not take an argument\n",
                    lookup[i].name);
            free(arg);
            return -1;
        }
        if(arg && strcmp(arg, "column") && strcmp(arg, "wide")
           && strcmp(arg, "line") && strcmp(arg, "diag"))
        {
            fprintf(stderr, "unknown palette mode `%s' "
                    "(expected column, wide, line or diag)\n", arg);
            free(arg);
            return -1;
        }

        if((cx->nfilters % 16) == 0)
            cx->filters = realloc(cx->filters, (cx->nfilters + 16)
                                                 * sizeof(*cx->filters));
        cx->filters[cx->nfilters].function = lookup[i].function;
        cx->filters[cx->nfilters].data = lookup[i].data;
        cx->filters[cx->nfilters].arg = arg;
        cx->nfilters++;

        filter += n;
    }

    return 0;
}

int filter_do(context_t *cx)
{
    unsigned int i;

    for(i = 0; i < cx->nfilters; i++)
        cx->filters[i].function(cx, cx->filters[i].data,
                                        cx->filters[i].arg);

    return 0;
}

int filter_end(context_t *cx)
{
    unsigned int i;

    for(i = 0; i < cx->nfilters; i++)
        free(cx->filters[i].arg);
    free(cx->filters);

    return 0;
}

static void filter_crop(context_t *cx, void const *data,
                        char const *arg)
{
    unsigned int x, y, w, h;
    unsigned int xmin, xmax, ymin, ymax;

    xmin = w = caca_get_canvas_width(cx->torender);
    xmax = 0;
    ymin = h = caca_get_canvas_height(cx->torender);
    ymax = 0;

    for(y = 0; y < h; y++)
        for(x = 0; x < w; x++)
    {
        unsigned long int ch = caca_get_char(cx->torender, x, y);
        if(ch != (unsigned char)' ')
        {
            if(x < xmin)
                xmin = x;
            if(x > xmax)
                xmax = x;
            if(y < ymin)
                ymin = y;
            if(y > ymax)
                ymax = y;
        }
    }

    if(xmax < xmin || ymax < ymin)
        return;

    caca_set_canvas_boundaries(cx->torender, xmin, ymin,
                                xmax - xmin + 1, ymax - ymin + 1);
}

static void filter_palette(context_t *cx, void const *data,
                        char const *arg)
{
    struct palette const *palette = data;
    unsigned int x, y, w, h;

    w = caca_get_canvas_width(cx->torender);
    h = caca_get_canvas_height(cx->torender);

    for(y = 0; y < h; y++)
        for(x = 0; x < w; x++)
    {
        unsigned long int ch = caca_get_char(cx->torender, x, y);
        unsigned int i;

        if(ch == (unsigned char)' ')
            continue;

        if(!arg)
            i = ((x / palette->xstep + y + cx->lines) / palette->div)
                % palette->ncolors;
        else if(!strcmp(arg, "column"))
            i = (x / 2) % palette->ncolors;
        else if(!strcmp(arg, "wide"))
            i = (x / 6) % palette->ncolors;
        else if(!strcmp(arg, "line"))
            i = (y + cx->lines) % palette->ncolors;
        else /* diag */
            i = (x / 2 + y + cx->lines) % palette->ncolors;
        caca_set_color_ansi(cx->torender, palette->colors[i],
                            CACA_TRANSPARENT);
        caca_put_char(cx->torender, x, y, ch);
    }
}

static void filter_flip(context_t *cx, void const *data,
                        char const *arg)
{
    caca_flip(cx->torender);
}

static void filter_flop(context_t *cx, void const *data,
                        char const *arg)
{
    caca_flop(cx->torender);
}

static void filter_180(context_t *cx, void const *data,
                        char const *arg)
{
    caca_rotate_180(cx->torender);
}

static void filter_left(context_t *cx, void const *data,
                        char const *arg)
{
    caca_rotate_left(cx->torender);
}

static void filter_right(context_t *cx, void const *data,
                        char const *arg)
{
    caca_rotate_right(cx->torender);
}

static void filter_border(context_t *cx, void const *data,
                        char const *arg)
{
    int w, h;

    w = caca_get_canvas_width(cx->torender);
    h = caca_get_canvas_height(cx->torender);

    caca_set_canvas_boundaries(cx->torender, -1, -1, w + 2, h + 2);

    caca_draw_cp437_box(cx->torender, 0, 0, w + 2, h + 2);
}

