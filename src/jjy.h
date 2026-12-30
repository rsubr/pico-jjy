// JJY time code (60 kHz station). Pure C, no SDK dependencies.
#pragma once
#include <stdint.h>

typedef enum { JJY_ZERO, JJY_ONE, JJY_MARKER, JJY_CALL } jjy_sym_t;
typedef enum { JJY_OFF, JJY_LOW, JJY_FULL } jjy_level_t;

typedef struct {
    int year, month, mday;   // calendar as transmitted
    int hour, min, sec;
    int yday;                // Jan 1 = 1
    int wday;                // Sunday = 0
} jjy_time_t;

typedef struct {
    uint16_t ms;             // offset from the start of the second
    uint8_t level;           // jjy_level_t
} jjy_edge_t;

#define JJY_MAX_EDGES 16

// UTC Unix seconds -> JST (UTC+9, no DST) shifted by offset_min. All fields, date and
// weekday included, belong to the shifted time.
void jjy_civil(int64_t unix_utc, int offset_min, jjy_time_t *t);
// Frame for the minute that begins at its own second 0 (t->sec is ignored)
void jjy_encode(const jjy_time_t *t, uint8_t frame[60]);
// Keying of one second; returns the number of edges, the first always at 0 ms
int jjy_second_edges(jjy_sym_t sym, int sec, jjy_edge_t e[JJY_MAX_EDGES]);
