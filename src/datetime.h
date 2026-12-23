/* Nordstjernen — civil-date math and HTML date/time string parsing.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */
#ifndef NS_DATETIME_H
#define NS_DATETIME_H

#include <glib.h>

#define NS_DT_MAX_YEAR 275760

long ns_dt_floormod(long a, long b);
long ns_dt_days_from_civil(int y, int m, int d);
void ns_dt_civil_from_days(long z, int *y, int *m, int *d);
int  ns_dt_iso_weeks_in_year(int y);
long ns_dt_iso_week1_monday(int y);
const char *ns_dt_rd_digits(const char *p, int min, int max, int *out);
const char *ns_dt_rd_date(const char *p, int *y, int *m, int *d);
const char *ns_dt_rd_time(const char *p, int *ms);
#define NS_DT_FIELD_OPEN  '\x02'
#define NS_DT_FIELD_CLOSE '\x03'

typedef enum ns_dt_precision {
    NS_DT_MINUTES,
    NS_DT_SECONDS,
    NS_DT_MILLISECONDS,
} ns_dt_precision;

gboolean ns_dt_input_type(const char *type);
ns_dt_precision ns_dt_input_precision(const char *type, const char *value,
                                      const char *step);
char *ns_dt_input_display(const char *type, const char *value,
                          ns_dt_precision precision, const char *locale);
void ns_dt_date_entry_push(char *digits, gsize cap, char c,
                           const char *locale);
char *ns_dt_date_entry_display(const char *digits, const char *locale);
gboolean ns_dt_date_entry_iso(const char *digits, const char *locale,
                              char *iso, gsize iso_size);

#endif
