/* Nordstjernen — civil-date math and HTML date/time string parsing.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "datetime.h"

#include <math.h>
#include <string.h>

#include "ns_quickjs.h"

long
ns_dt_floormod(long a, long b)
{
    long r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}

long
ns_dt_days_from_civil(int y, int m, int d)
{
    int yy = y - (m <= 2);
    long era = (yy >= 0 ? yy : yy - 399) / 400;
    unsigned yoe = (unsigned)(yy - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097L + (long)doe - 719468L;
}

void
ns_dt_civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468L;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int yy = (int)yoe + (int)(era * 400);
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp + (mp < 10 ? 3 : -9);
    *y = yy + (mm <= 2);
    *m = (int)mm;
    *d = (int)dd;
}

static int
ns_dt_days_in_month(int y, int m)
{
    static const int dim[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m < 1 || m > 12) return 0;
    if (m == 2) {
        gboolean leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        return leap ? 29 : 28;
    }
    return dim[m - 1];
}

int
ns_dt_iso_weeks_in_year(int y)
{
    int p  = (y + y / 4 - y / 100 + y / 400) % 7;
    int py = y - 1;
    int p1 = (py + py / 4 - py / 100 + py / 400) % 7;
    return (p == 4 || p1 == 3) ? 53 : 52;
}

long
ns_dt_iso_week1_monday(int y)
{
    long jan4 = ns_dt_days_from_civil(y, 1, 4);
    int m0 = (int)ns_dt_floormod(jan4 + 3, 7);
    return jan4 - m0;
}

const char *
ns_dt_rd_digits(const char *p, int min, int max, int *out)
{
    int val = 0, cnt = 0;
    while (*p >= '0' && *p <= '9' && cnt < max) {
        val = val * 10 + (*p - '0');
        p++;
        cnt++;
    }
    if (cnt < min) return NULL;
    *out = val;
    return p;
}

const char *
ns_dt_rd_date(const char *p, int *y, int *m, int *d)
{
    p = ns_dt_rd_digits(p, 4, 9, y); if (!p || *p != '-') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, m); if (!p || *p != '-') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, d); if (!p) return NULL;
    if (*y < 1 || *y > NS_DT_MAX_YEAR ||
        *m < 1 || *m > 12 || *d < 1 || *d > ns_dt_days_in_month(*y, *m))
        return NULL;
    return p;
}

const char *
ns_dt_rd_time(const char *p, int *ms)
{
    int h, mi, se = 0, frac = 0;
    p = ns_dt_rd_digits(p, 2, 2, &h);  if (!p || *p != ':') return NULL; p++;
    p = ns_dt_rd_digits(p, 2, 2, &mi); if (!p) return NULL;
    if (*p == ':') {
        p++;
        p = ns_dt_rd_digits(p, 2, 2, &se); if (!p) return NULL;
        if (*p == '.') {
            p++;
            int v = 0, c = 0;
            while (*p >= '0' && *p <= '9' && c < 3) {
                v = v * 10 + (*p - '0');
                p++;
                c++;
            }
            if (c == 0) return NULL;
            while (c < 3) {
                v *= 10;
                c++;
            }
            while (*p >= '0' && *p <= '9') p++;
            frac = v;
        }
    }
    if (h > 23 || mi > 59 || se > 59) return NULL;
    *ms = ((h * 60 + mi) * 60 + se) * 1000 + frac;
    return p;
}

static char
dt_field_letter(char c)
{
    if (c == 'y') return 'y';
    if (c == 'M' || c == 'L') return 'M';
    if (c == 'd') return 'd';
    return 0;
}

static void
dt_append_field(GString *out, const char *text)
{
    g_string_append_printf(out, "%c%s%c", NS_DT_FIELD_OPEN, text,
                           NS_DT_FIELD_CLOSE);
}

static void
dt_append_number(GString *out, int value, int digits)
{
    char text[16];
    if (value >= 0) g_snprintf(text, sizeof text, "%0*d", digits, value);
    else            g_snprintf(text, sizeof text, "%.*s", digits, "----");
    dt_append_field(out, text);
}

static void
dt_append_fields(GString *out, const char *locale, char *const fields[3])
{
    const char *p = JS_IntlShortDatePattern(locale);
    while (p && *p) {
        char c = *p;
        if (c == '\'') {
            const char *end = strchr(p + 1, '\'');
            if (!end) break;
            g_string_append_len(out, p + 1, end - p - 1);
            p = end + 1;
            continue;
        }
        int run = 1;
        while (p[run] == c) run++;
        char f = dt_field_letter(c);
        if (f)
            dt_append_field(out, fields[f == 'y' ? 0 : f == 'M' ? 1 : 2]);
        else if (!g_ascii_isalpha(c))
            g_string_append_len(out, p, run);
        p += run;
    }
}

static void
dt_append_date(GString *out, const char *locale, int y, int m, int d)
{
    char *fields[3] = {
        y > 0 ? g_strdup_printf("%04d", y) : g_strdup("yyyy"),
        m > 0 ? g_strdup_printf("%02d", m) : g_strdup("mm"),
        d > 0 ? g_strdup_printf("%02d", d) : g_strdup("dd"),
    };
    dt_append_fields(out, locale, fields);
    for (int i = 0; i < 3; i++) g_free(fields[i]);
}

static void
dt_field_order(const char *locale, char order[3])
{
    const char *p = JS_IntlShortDatePattern(locale);
    int n = 0;
    for (; p && *p && n < 3; p++) {
        char f = dt_field_letter(*p);
        if (!f || (n > 0 && order[n - 1] == f)) continue;
        gboolean seen = FALSE;
        for (int i = 0; i < n; i++) seen |= order[i] == f;
        if (!seen) order[n++] = f;
    }
    if (n != 3) memcpy(order, "yMd", 3);
}

static int
dt_field_width(char f)
{
    return f == 'y' ? 4 : 2;
}

void
ns_dt_date_entry_push(char *digits, gsize cap, char c, const char *locale)
{
    char order[3];
    dt_field_order(locale, order);
    gsize n = strlen(digits), offset = 0;
    char field = 0;
    gsize pos = 0;
    for (int i = 0; i < 3; i++) {
        gsize w = (gsize)dt_field_width(order[i]);
        if (n < offset + w) {
            field = order[i];
            pos = n - offset;
            break;
        }
        offset += w;
    }
    if (!field || n + 2 >= cap) return;
    if (g_ascii_isdigit(c)) {
        if (pos == 0 && ((field == 'M' && c > '1') || (field == 'd' && c > '3')))
            digits[n++] = '0';
        digits[n++] = c;
    } else if (pos == 1 && field != 'y') {
        digits[n] = digits[n - 1];
        digits[n - 1] = '0';
        n++;
    }
    digits[n] = '\0';
}

char *
ns_dt_date_entry_display(const char *digits, const char *locale)
{
    char order[3];
    dt_field_order(locale, order);
    char *fields[3] = { NULL, NULL, NULL };
    gsize n = strlen(digits), offset = 0;
    for (int i = 0; i < 3; i++) {
        gsize w = (gsize)dt_field_width(order[i]);
        const char *blank = order[i] == 'y' ? "yyyy" : order[i] == 'M' ? "mm" : "dd";
        gsize typed = n > offset ? MIN(n - offset, w) : 0;
        char *text = g_strdup_printf("%.*s%s", (int)typed, digits + offset,
                                     blank + typed);
        fields[order[i] == 'y' ? 0 : order[i] == 'M' ? 1 : 2] = text;
        offset += w;
    }
    GString *out = g_string_new(NULL);
    dt_append_fields(out, locale, fields);
    for (int i = 0; i < 3; i++) g_free(fields[i]);
    return g_string_free(out, FALSE);
}

gboolean
ns_dt_date_entry_iso(const char *digits, const char *locale, char *iso,
                     gsize iso_size)
{
    if (strlen(digits) != 8) return FALSE;
    char order[3];
    dt_field_order(locale, order);
    int v[3] = { 0, 0, 0 };
    gsize offset = 0;
    for (int i = 0; i < 3; i++) {
        int w = dt_field_width(order[i]);
        int val = 0;
        for (int k = 0; k < w; k++) val = val * 10 + (digits[offset + k] - '0');
        v[order[i] == 'y' ? 0 : order[i] == 'M' ? 1 : 2] = val;
        offset += (gsize)w;
    }
    g_snprintf(iso, iso_size, "%04d-%02d-%02d", v[0], v[1], v[2]);
    int y, m, d;
    const char *e = ns_dt_rd_date(iso, &y, &m, &d);
    return e && !*e;
}

gboolean
ns_dt_input_type(const char *type)
{
    static const char *const types[] = {
        "date", "time", "datetime-local", "month", "week",
    };
    for (gsize i = 0; type && i < G_N_ELEMENTS(types); i++)
        if (g_ascii_strcasecmp(type, types[i]) == 0) return TRUE;
    return FALSE;
}

ns_dt_precision
ns_dt_input_precision(const char *type, const char *value, const char *step)
{
    double seconds = step ? g_ascii_strtod(step, NULL) : 0;
    ns_dt_precision precision = NS_DT_MINUTES;
    if (seconds > 0 && fmod(seconds, 60) != 0) precision = NS_DT_SECONDS;
    if (seconds > 0 && fmod(seconds, 1) != 0) precision = NS_DT_MILLISECONDS;
    const char *clock = value;
    int ms = 0, y, m, d;
    if (value && g_ascii_strcasecmp(type, "datetime-local") == 0) {
        clock = ns_dt_rd_date(value, &y, &m, &d);
        if (clock && *clock) clock++;
    }
    if (!clock || !ns_dt_rd_time(clock, &ms)) return precision;
    if (ms % 1000) return NS_DT_MILLISECONDS;
    return ms % 60000 ? MAX(precision, NS_DT_SECONDS) : precision;
}

static void
dt_append_time(GString *out, const char *locale, int ms,
               ns_dt_precision precision)
{
    gboolean hour12 = JS_IntlPrefersHour12(locale), known = ms >= 0;
    int h = ms / 3600000;
    int shown_h = hour12 ? (h % 12 ? h % 12 : 12) : h;
    dt_append_number(out, known ? shown_h : -1, 2);
    g_string_append_c(out, ':');
    dt_append_number(out, known ? ms / 60000 % 60 : -1, 2);
    if (precision >= NS_DT_SECONDS) {
        g_string_append_c(out, ':');
        dt_append_number(out, known ? ms / 1000 % 60 : -1, 2);
    }
    if (precision >= NS_DT_MILLISECONDS) {
        g_string_append_c(out, '.');
        dt_append_number(out, known ? ms % 1000 : -1, 3);
    }
    if (hour12) {
        g_string_append_c(out, ' ');
        dt_append_field(out, known ? JS_IntlDayPeriodName(locale, h >= 12)
                                   : "--");
    }
}

char *
ns_dt_input_display(const char *type, const char *value,
                    ns_dt_precision precision, const char *locale)
{
    GString *out = g_string_new(NULL);
    const char *v = value ? value : "";
    int y = 0, m = 0, d = 0, ms = -1, week = 0;
    if (g_ascii_strcasecmp(type, "date") == 0) {
        const char *e = ns_dt_rd_date(v, &y, &m, &d);
        if (!e || *e) y = m = d = 0;
        dt_append_date(out, locale, y, m, d);
    } else if (g_ascii_strcasecmp(type, "time") == 0) {
        const char *e = ns_dt_rd_time(v, &ms);
        if (!e || *e) ms = -1;
        dt_append_time(out, locale, ms, precision);
    } else if (g_ascii_strcasecmp(type, "datetime-local") == 0) {
        const char *e = ns_dt_rd_date(v, &y, &m, &d);
        if (e && (*e == 'T' || *e == ' ')) e = ns_dt_rd_time(e + 1, &ms);
        if (!e || *e || ms < 0) { y = m = d = 0; ms = -1; }
        dt_append_date(out, locale, y, m, d);
        g_string_append(out, ", ");
        dt_append_time(out, locale, ms, precision);
    } else if (g_ascii_strcasecmp(type, "month") == 0) {
        const char *e = ns_dt_rd_digits(v, 4, 9, &y);
        if (e && *e == '-') e = ns_dt_rd_digits(e + 1, 2, 2, &m);
        else e = NULL;
        gboolean known = e && !*e && y > 0 && m >= 1 && m <= 12;
        dt_append_field(out, known ? JS_IntlMonthName(locale, m - 1)
                                   : "---------");
        g_string_append_c(out, ' ');
        dt_append_number(out, known ? y : -1, 4);
    } else {
        const char *e = ns_dt_rd_digits(v, 4, 9, &y);
        if (e && (*e == '-') && (e[1] == 'W' || e[1] == 'w'))
            e = ns_dt_rd_digits(e + 2, 2, 2, &week);
        else e = NULL;
        gboolean known = e && !*e && y > 0 && week >= 1 &&
                         week <= ns_dt_iso_weeks_in_year(y);
        g_string_append(out, "Week ");
        dt_append_number(out, known ? week : -1, 2);
        g_string_append(out, ", ");
        dt_append_number(out, known ? y : -1, 4);
    }
    return g_string_free(out, FALSE);
}
