/* Nordstjernen — DOM data structure.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#define NS_TAG_NAMES_TABLE
#include "dom.h"

#include "css.h"
#include "smil.h"
#include "video.h"
#include "webgl.h"
#ifdef ND_HAVE_WEBGPU
#include "webgpu.h"
#endif
#include "datetime.h"
#include "html.h"

#include <errno.h>
#include <math.h>
#include <string.h>

static void ns_class_set_clear(ns_node *el);

static guint g_dom_tree_serial;

void
ns_dom_tree_changed(void)
{
    g_dom_tree_serial++;
}

static void
ns_dom_attr_changed(const char *name)
{
    if (name && g_ascii_strcasecmp(name, "id") == 0)
        g_dom_tree_serial++;
}

#define NS_ID_INDEX_TRACKED 4

typedef struct ns_id_index_state {
    const ns_node *doc;
    guint complete_serial;
    guint walked_serial;
    gboolean complete;
    gboolean walked;
} ns_id_index_state;

static ns_id_index_state g_id_index_states[NS_ID_INDEX_TRACKED];
static guint g_id_index_state_next;

static ns_id_index_state *
ns_id_index_state_find(const ns_node *doc)
{
    for (guint i = 0; i < NS_ID_INDEX_TRACKED; i++)
        if (g_id_index_states[i].doc == doc) return &g_id_index_states[i];
    return NULL;
}

static ns_id_index_state *
ns_id_index_state_for(const ns_node *doc)
{
    ns_id_index_state *s = ns_id_index_state_find(doc);
    if (s) return s;
    s = &g_id_index_states[g_id_index_state_next++ % NS_ID_INDEX_TRACKED];
    *s = (ns_id_index_state){ .doc = doc };
    return s;
}

static void
ns_id_index_state_forget(const ns_node *doc)
{
    ns_id_index_state *s = ns_id_index_state_find(doc);
    if (s) *s = (ns_id_index_state){ 0 };
}

static gboolean
ns_id_index_complete(const ns_node *doc)
{
    const ns_id_index_state *s = ns_id_index_state_find(doc);
    return s && s->complete && s->complete_serial == g_dom_tree_serial;
}

static gboolean
ns_id_index_walked_unchanged(const ns_node *doc)
{
    const ns_id_index_state *s = ns_id_index_state_find(doc);
    return s && s->walked && s->walked_serial == g_dom_tree_serial;
}

static void
ns_id_index_note_walk(const ns_node *doc)
{
    ns_id_index_state *s = ns_id_index_state_for(doc);
    s->walked = TRUE;
    s->walked_serial = g_dom_tree_serial;
}

static void
ns_id_index_note_complete(const ns_node *doc)
{
    ns_id_index_state *s = ns_id_index_state_for(doc);
    s->complete = TRUE;
    s->complete_serial = g_dom_tree_serial;
}

static gboolean
ns_str_is_ascii_lower(const char *s)
{
    for (; *s; s++)
        if (*s >= 'A' && *s <= 'Z') return FALSE;
    return TRUE;
}

int
ns_parse_int(const char *s, int dflt, int min_v, int max_v)
{
    if (!s || !*s) return dflt;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return dflt;
    errno = 0;
    char *end = NULL;
    gint64 v = g_ascii_strtoll(s, &end, 10);
    if (end == s) return dflt;
    if (errno == ERANGE) v = (v < 0) ? min_v : max_v;
    if (v < (gint64)min_v) v = min_v;
    if (v > (gint64)max_v) v = max_v;
    return (int)v;
}

typedef enum {
    NS_FORM_INPUT_OTHER,
    NS_FORM_INPUT_NUMBER,
    NS_FORM_INPUT_RANGE,
    NS_FORM_INPUT_DATE,
    NS_FORM_INPUT_MONTH,
    NS_FORM_INPUT_WEEK,
    NS_FORM_INPUT_TIME,
    NS_FORM_INPUT_DATETIME,
} ns_form_input_kind;

static ns_form_input_kind
ns_form_input_kind_of_type(const char *type)
{
    if (!type) return NS_FORM_INPUT_OTHER;
    if (!g_ascii_strcasecmp(type, "number"))         return NS_FORM_INPUT_NUMBER;
    if (!g_ascii_strcasecmp(type, "range"))          return NS_FORM_INPUT_RANGE;
    if (!g_ascii_strcasecmp(type, "date"))           return NS_FORM_INPUT_DATE;
    if (!g_ascii_strcasecmp(type, "month"))          return NS_FORM_INPUT_MONTH;
    if (!g_ascii_strcasecmp(type, "week"))           return NS_FORM_INPUT_WEEK;
    if (!g_ascii_strcasecmp(type, "time"))           return NS_FORM_INPUT_TIME;
    if (!g_ascii_strcasecmp(type, "datetime-local")) return NS_FORM_INPUT_DATETIME;
    return NS_FORM_INPUT_OTHER;
}

gboolean
ns_input_type_has_number_value(const char *type)
{
    return ns_form_input_kind_of_type(type) != NS_FORM_INPUT_OTHER;
}

gboolean
ns_input_type_supports_readonly(const char *type)
{
    if (!type || !*type) return TRUE;
    return g_ascii_strcasecmp(type, "text") == 0 ||
           g_ascii_strcasecmp(type, "search") == 0 ||
           g_ascii_strcasecmp(type, "url") == 0 ||
           g_ascii_strcasecmp(type, "tel") == 0 ||
           g_ascii_strcasecmp(type, "email") == 0 ||
           g_ascii_strcasecmp(type, "password") == 0 ||
           g_ascii_strcasecmp(type, "date") == 0 ||
           g_ascii_strcasecmp(type, "month") == 0 ||
           g_ascii_strcasecmp(type, "week") == 0 ||
           g_ascii_strcasecmp(type, "time") == 0 ||
           g_ascii_strcasecmp(type, "datetime-local") == 0 ||
           g_ascii_strcasecmp(type, "number") == 0;
}

gboolean
ns_input_type_supports_text_constraints(const char *type)
{
    if (!type || !*type) return TRUE;
    return g_ascii_strcasecmp(type, "text") == 0 ||
           g_ascii_strcasecmp(type, "search") == 0 ||
           g_ascii_strcasecmp(type, "url") == 0 ||
           g_ascii_strcasecmp(type, "tel") == 0 ||
           g_ascii_strcasecmp(type, "email") == 0 ||
           g_ascii_strcasecmp(type, "password") == 0;
}

gboolean
ns_form_control_readonly_bars_validation(const ns_node *control)
{
    if (!control || control->kind != NS_NODE_ELEMENT || !control->name)
        return FALSE;
    if (!ns_element_get_attr(control, "readonly")) return FALSE;
    if (ns_node_is_tag(control, NS_TAG_TEXTAREA)) return TRUE;
    if (!ns_node_is_tag(control, NS_TAG_INPUT)) return FALSE;
    return ns_input_type_supports_readonly(ns_element_get_attr(control, "type"));
}

gboolean
ns_form_control_length_limits_apply(const ns_node *control)
{
    if (!control || control->kind != NS_NODE_ELEMENT || !control->name)
        return FALSE;
    if (ns_node_is_tag(control, NS_TAG_TEXTAREA)) return TRUE;
    if (!ns_node_is_tag(control, NS_TAG_INPUT)) return FALSE;
    return ns_input_type_supports_text_constraints(ns_element_get_attr(control, "type"));
}

static glong
ns_length_limit(const ns_node *control, const char *attr)
{
    const char *text = ns_element_get_attr(control, attr);
    if (!text || !ns_form_control_length_limits_apply(control)) return -1;
    char *end = NULL;
    gint64 limit = g_ascii_strtoll(text, &end, 10);
    return end != text && limit >= 0 && limit <= G_MAXINT ? (glong)limit : -1;
}

void
ns_form_length_violation(const ns_node *control, const char *value,
                         gboolean *too_short, gboolean *too_long)
{
    *too_short = *too_long = FALSE;
    if (!value || !*value ||
        !ns_element_get_attr(control, "data-nd-user-edited"))
        return;
    glong length = g_utf8_strlen(value, -1);
    glong min = ns_length_limit(control, "minlength");
    glong max = ns_length_limit(control, "maxlength");
    *too_short = min >= 0 && length < min;
    *too_long = max >= 0 && length > max;
}

gsize
ns_form_insert_room(const ns_node *control, const char *value, gsize lo,
                    gsize hi, const char *insert, gsize insert_len)
{
    glong max = ns_length_limit(control, "maxlength");
    if (max < 0) return insert_len;
    glong room = max - g_utf8_strlen(value, (gssize)lo) -
                 g_utf8_strlen(value + hi, -1);
    if (room <= 0) return 0;
    if (g_utf8_strlen(insert, (gssize)insert_len) <= room) return insert_len;
    return (gsize)(g_utf8_offset_to_pointer(insert, room) - insert);
}

void
ns_format_stepped_number(char *buf, gsize size, double value)
{
    gboolean whole = value == floor(value);
    g_ascii_formatd(buf, (int)size, whole ? "%.17g" : "%.15g", value);
}

gboolean
ns_form_control_supports_required(const ns_node *control)
{
    if (!control || control->kind != NS_NODE_ELEMENT || !control->name)
        return FALSE;
    if (ns_node_is_tag(control, NS_TAG_TEXTAREA) ||
        ns_node_is_tag(control, NS_TAG_SELECT))
        return TRUE;
    if (!ns_node_is_tag(control, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(control, "type");
    if (!type || !*type) return TRUE;
    return g_ascii_strcasecmp(type, "hidden") != 0 &&
           g_ascii_strcasecmp(type, "range") != 0 &&
           g_ascii_strcasecmp(type, "color") != 0 &&
           g_ascii_strcasecmp(type, "submit") != 0 &&
           g_ascii_strcasecmp(type, "image") != 0 &&
           g_ascii_strcasecmp(type, "reset") != 0 &&
           g_ascii_strcasecmp(type, "button") != 0;
}

static gboolean
ns_form_parse_finite_double(const char *v, double *out)
{
    if (!v || !*v) return FALSE;
    char *end = NULL;
    double d = g_ascii_strtod(v, &end);
    if (!end || end == v) return FALSE;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0' || !isfinite(d)) return FALSE;
    if (out) *out = d;
    return TRUE;
}

gboolean
ns_input_value_to_number(const char *type, const char *value, double *out)
{
    if (!value || !*value) return FALSE;
    ns_form_input_kind kind = ns_form_input_kind_of_type(type);
    int y, m, d, ms;
    switch (kind) {
    case NS_FORM_INPUT_NUMBER:
    case NS_FORM_INPUT_RANGE:
        return ns_form_parse_finite_double(value, out);
    case NS_FORM_INPUT_DATE: {
        const char *p = ns_dt_rd_date(value, &y, &m, &d);
        if (!p || *p != '\0') return FALSE;
        if (out) *out = (double)ns_dt_days_from_civil(y, m, d) * 86400000.0;
        return TRUE;
    }
    case NS_FORM_INPUT_MONTH: {
        const char *p = ns_dt_rd_digits(value, 4, 9, &y);
        if (!p || *p != '-') return FALSE;
        p++;
        p = ns_dt_rd_digits(p, 2, 2, &m);
        if (!p || *p != '\0' || y < 1 || y > NS_DT_MAX_YEAR ||
            m < 1 || m > 12) return FALSE;
        if (out) *out = (double)((y - 1970) * 12 + (m - 1));
        return TRUE;
    }
    case NS_FORM_INPUT_WEEK: {
        const char *p = ns_dt_rd_digits(value, 4, 9, &y);
        if (!p || *p != '-' || *(p + 1) != 'W') return FALSE;
        p += 2;
        int w;
        p = ns_dt_rd_digits(p, 2, 2, &w);
        if (!p || *p != '\0' || y < 1 || y > NS_DT_MAX_YEAR || w < 1 ||
            w > ns_dt_iso_weeks_in_year(y))
            return FALSE;
        long monday = ns_dt_iso_week1_monday(y) + (long)(w - 1) * 7;
        if (out) *out = (double)monday * 86400000.0;
        return TRUE;
    }
    case NS_FORM_INPUT_TIME: {
        const char *p = ns_dt_rd_time(value, &ms);
        if (!p || *p != '\0') return FALSE;
        if (out) *out = (double)ms;
        return TRUE;
    }
    case NS_FORM_INPUT_DATETIME: {
        const char *p = ns_dt_rd_date(value, &y, &m, &d);
        if (!p || (*p != 'T' && *p != ' ')) return FALSE;
        p++;
        p = ns_dt_rd_time(p, &ms);
        if (!p || *p != '\0') return FALSE;
        if (out) *out = (double)ns_dt_days_from_civil(y, m, d) * 86400000.0 + ms;
        return TRUE;
    }
    default:
        return FALSE;
    }
}

gboolean
ns_input_value_range_state(const ns_node *input, const char *value,
                           gboolean *underflow, gboolean *overflow)
{
    if (underflow) *underflow = FALSE;
    if (overflow) *overflow = FALSE;
    if (!input || !ns_node_is_tag(input, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(input, "type");
    double v;
    if (!ns_input_value_to_number(type, value, &v)) return FALSE;
    double bound;
    const char *min = ns_element_get_attr(input, "min");
    const char *max = ns_element_get_attr(input, "max");
    if (ns_input_value_to_number(type, min, &bound) && v < bound) {
        if (underflow) *underflow = TRUE;
    }
    if (ns_input_value_to_number(type, max, &bound) && v > bound) {
        if (overflow) *overflow = TRUE;
    }
    return TRUE;
}

static double
ns_form_step_scale(ns_form_input_kind kind)
{
    switch (kind) {
    case NS_FORM_INPUT_DATE:     return 86400000.0;
    case NS_FORM_INPUT_WEEK:     return 604800000.0;
    case NS_FORM_INPUT_TIME:
    case NS_FORM_INPUT_DATETIME: return 1000.0;
    default:                     return 1.0;
    }
}

static double
ns_form_default_step(ns_form_input_kind kind)
{
    switch (kind) {
    case NS_FORM_INPUT_TIME:
    case NS_FORM_INPUT_DATETIME:
        return 60.0;
    default:
        return 1.0;
    }
}

static void
ns_form_serialize_time(GString *out, int ms)
{
    int h = ms / 3600000;
    int mi = (ms / 60000) % 60;
    int s = (ms / 1000) % 60;
    int frac = ms % 1000;
    g_string_append_printf(out, "%02d:%02d", h, mi);
    if (s || frac) g_string_append_printf(out, ":%02d", s);
    if (frac) g_string_append_printf(out, ".%03d", frac);
}

static gboolean
ns_input_number_to_value(ns_form_input_kind kind, double v, char *buf,
                         gsize buflen)
{
    if (!isfinite(v)) return FALSE;
    GString *out = g_string_new(NULL);
    gboolean ok = TRUE;
    int y, m, d;
    switch (kind) {
    case NS_FORM_INPUT_NUMBER:
    case NS_FORM_INPUT_RANGE: {
        char num[G_ASCII_DTOSTR_BUF_SIZE];
        ns_format_stepped_number(num, sizeof num, v == 0 ? 0 : v);
        g_string_append(out, num);
        break;
    }
    case NS_FORM_INPUT_DATE: {
        double days = floor(v / 86400000.0 + 0.5);
        ns_dt_civil_from_days((long)days, &y, &m, &d);
        ok = y >= 1 && y <= NS_DT_MAX_YEAR;
        if (ok) g_string_append_printf(out, "%04d-%02d-%02d", y, m, d);
        break;
    }
    case NS_FORM_INPUT_MONTH: {
        long months = (long)floor(v + 0.5);
        y = 1970 + (int)(months >= 0 ? months / 12
                                     : -((-months + 11) / 12));
        m = (int)ns_dt_floormod(months, 12) + 1;
        ok = y >= 1 && y <= NS_DT_MAX_YEAR;
        if (ok) g_string_append_printf(out, "%04d-%02d", y, m);
        break;
    }
    case NS_FORM_INPUT_WEEK: {
        long monday = (long)floor(v / 604800000.0 + 0.5) * 7 - 3;
        ns_dt_civil_from_days(monday + 3, &y, &m, &d);
        long week1 = ns_dt_iso_week1_monday(y);
        int w = (int)((monday - week1) / 7) + 1;
        ok = y >= 1 && y <= NS_DT_MAX_YEAR &&
             w >= 1 && w <= ns_dt_iso_weeks_in_year(y);
        if (ok) g_string_append_printf(out, "%04d-W%02d", y, w);
        break;
    }
    case NS_FORM_INPUT_TIME: {
        long ms = (long)floor(v + 0.5);
        ms = ns_dt_floormod(ms, 86400000L);
        ns_form_serialize_time(out, (int)ms);
        break;
    }
    case NS_FORM_INPUT_DATETIME: {
        double total = floor(v + 0.5);
        long days = (long)floor(total / 86400000.0);
        long ms = (long)(total - (double)days * 86400000.0);
        ns_dt_civil_from_days(days, &y, &m, &d);
        ok = y >= 1 && y <= NS_DT_MAX_YEAR;
        if (ok) {
            g_string_append_printf(out, "%04d-%02d-%02dT", y, m, d);
            ns_form_serialize_time(out, (int)ms);
        }
        break;
    }
    default:
        ok = FALSE;
        break;
    }
    ok = ok && out->len < buflen;
    if (ok) memcpy(buf, out->str, out->len + 1);
    g_string_free(out, TRUE);
    return ok;
}

int
ns_input_step_apply(const ns_node *input, int sign, double n, char *buf,
                    gsize buflen)
{
    if (!input || !ns_node_is_tag(input, NS_TAG_INPUT))
        return NS_STEP_NOT_APPLICABLE;
    const char *type = ns_element_get_attr(input, "type");
    ns_form_input_kind kind = ns_form_input_kind_of_type(type);
    if (kind == NS_FORM_INPUT_OTHER)
        return NS_STEP_NOT_APPLICABLE;
    const char *step_attr = ns_element_get_attr(input, "step");
    if (step_attr && g_ascii_strcasecmp(step_attr, "any") == 0)
        return NS_STEP_NO_STEP;
    double step_value = ns_form_default_step(kind);
    double parsed;
    if (ns_form_parse_finite_double(step_attr, &parsed) && parsed > 0)
        step_value = parsed;
    double step = step_value * ns_form_step_scale(kind);
    if (step <= 0 || !isfinite(step))
        return NS_STEP_NO_STEP;
    double minv, maxv;
    gboolean has_min = ns_input_value_to_number(
        type, ns_element_get_attr(input, "min"), &minv);
    gboolean has_max = ns_input_value_to_number(
        type, ns_element_get_attr(input, "max"), &maxv);
    if (has_min && has_max && minv > maxv)
        return NS_STEP_UNCHANGED;
    double value = 0;
    if (!ns_input_value_to_number(type, ns_input_used_value(input), &value))
        value = 0;
    double before = value;
    double base = kind == NS_FORM_INPUT_WEEK ? -259200000.0 : 0.0;
    if (ns_input_value_to_number(type, ns_element_get_attr(input, "min"),
                                 &parsed))
        base = parsed;
    double q = (value - base) / step;
    double nearest = round(q);
    double tolerance = 1e-7 * (fabs(q) > 1.0 ? fabs(q) : 1.0);
    if (fabs(q - nearest) > tolerance)
        value = base + (sign > 0 ? ceil(q) : floor(q)) * step;
    else
        value += (double)sign * n * step;
    double bound;
    if (ns_input_value_to_number(type, ns_element_get_attr(input, "min"),
                                 &bound) && value < bound)
        value = base + ceil((bound - base) / step) * step;
    if (ns_input_value_to_number(type, ns_element_get_attr(input, "max"),
                                 &bound) && value > bound)
        value = base + floor((bound - base) / step) * step;
    if ((sign > 0 && value < before) || (sign < 0 && value > before))
        return NS_STEP_UNCHANGED;
    if (!ns_input_number_to_value(kind, value, buf, buflen))
        return NS_STEP_UNCHANGED;
    return NS_STEP_OK;
}

gboolean
ns_input_value_step_mismatch(const ns_node *input, const char *value)
{
    if (!input || !ns_node_is_tag(input, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(input, "type");
    ns_form_input_kind kind = ns_form_input_kind_of_type(type);
    if (kind == NS_FORM_INPUT_OTHER) return FALSE;
    const char *step_attr = ns_element_get_attr(input, "step");
    if (step_attr && g_ascii_strcasecmp(step_attr, "any") == 0)
        return FALSE;
    double v;
    if (!ns_input_value_to_number(type, value, &v)) return FALSE;
    double step_value = ns_form_default_step(kind);
    double parsed;
    if (ns_form_parse_finite_double(step_attr, &parsed) && parsed > 0)
        step_value = parsed;
    double step = step_value * ns_form_step_scale(kind);
    if (step <= 0 || !isfinite(step)) return FALSE;
    double base = kind == NS_FORM_INPUT_WEEK ? -259200000.0 : 0.0;
    if (ns_input_value_to_number(type, ns_element_get_attr(input, "min"), &parsed))
        base = parsed;
    double q = (v - base) / step;
    double nearest = round(q);
    double scale = fabs(q) > 1.0 ? fabs(q) : 1.0;
    return fabs(q - nearest) > 1e-7 * scale;
}

static gboolean
ns_input_type_is(const ns_node *node, const char *want)
{
    if (!ns_node_is_tag(node, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(node, "type");
    return type && g_ascii_strcasecmp(type, want) == 0;
}

static gboolean
ns_radio_group_has_checked(const ns_node *scan, const ns_node *doc,
                           const ns_node *owner,
                           const char *name, int depth)
{
    if (!scan || depth >= 512) return FALSE;
    if (ns_input_type_is(scan, "radio")) {
        const char *scan_name = ns_element_get_attr(scan, "name");
        if (!scan_name) scan_name = "";
        if (strcmp(scan_name, name) == 0 &&
            ns_form_owner(scan, doc) == owner &&
            ns_input_is_checked(scan))
            return TRUE;
    }
    for (const ns_node *c = scan->first_child; c; c = c->next_sibling)
        if (ns_radio_group_has_checked(c, doc, owner, name, depth + 1))
            return TRUE;
    return FALSE;
}

gboolean
ns_form_control_value_missing(const ns_node *control, const char *value,
                              const ns_node *doc)
{
    if (!control || control->kind != NS_NODE_ELEMENT || !control->name)
        return FALSE;
    if (ns_input_type_is(control, "checkbox"))
        return !ns_input_is_checked(control);
    if (ns_input_type_is(control, "radio")) {
        const char *name = ns_element_get_attr(control, "name");
        if (!name) name = "";
        const ns_node *root = doc ? doc : ns_node_root(control);
        const ns_node *owner = ns_form_owner(control, root);
        return !ns_radio_group_has_checked(root ? root : control,
                                           root, owner, name, 0);
    }
    return !value || !*value;
}

static gboolean
ns_email_local_char(guchar c)
{
    return g_ascii_isalnum(c) || c == '.' || c == '!' || c == '#' ||
           c == '$' || c == '%' || c == '&' || c == '\'' || c == '*' ||
           c == '+' || c == '/' || c == '=' || c == '?' || c == '^' ||
           c == '_' || c == '`' || c == '{' || c == '|' || c == '}' ||
           c == '~' || c == '-';
}

static gboolean
ns_email_domain_valid(const char *domain)
{
    const char *label = domain;
    while (label && *label) {
        const char *dot = strchr(label, '.');
        gsize len = dot ? (gsize)(dot - label) : strlen(label);
        if (len == 0 || len > 63 || !g_ascii_isalnum((guchar)label[0]) ||
            !g_ascii_isalnum((guchar)label[len - 1]))
            return FALSE;
        for (gsize i = 1; i + 1 < len; i++)
            if (!g_ascii_isalnum((guchar)label[i]) && label[i] != '-')
                return FALSE;
        if (!dot) return TRUE;
        label = dot + 1;
    }
    return FALSE;
}

static gboolean
ns_email_token_valid(const char *start, gsize len)
{
    char *token = g_strndup(start, len);
    char *trimmed = g_strstrip(token);
    const char *at = strchr(trimmed, '@');
    gboolean ok = at && at != trimmed && at[1] && !strchr(at + 1, '@');
    for (const char *p = trimmed; ok && p < at; p++)
        if (!ns_email_local_char((guchar)*p)) ok = FALSE;
    if (ok) ok = ns_email_domain_valid(at + 1);
    g_free(token);
    return ok;
}

gboolean
ns_input_email_value_valid(const ns_node *input, const char *value)
{
    if (!value || !*value) return TRUE;
    if (!input || !ns_element_get_attr(input, "multiple"))
        return ns_email_token_valid(value, strlen(value));
    const char *p = value;
    while (TRUE) {
        const char *comma = strchr(p, ',');
        gsize len = comma ? (gsize)(comma - p) : strlen(p);
        if (!ns_email_token_valid(p, len)) return FALSE;
        if (!comma) return TRUE;
        p = comma + 1;
    }
}

gboolean
ns_ce_attr_enables(const char *ce)
{
    return ce && (!*ce ||
                  g_ascii_strcasecmp(ce, "true") == 0 ||
                  g_ascii_strcasecmp(ce, "plaintext-only") == 0);
}

gboolean
ns_node_is_text_input(const ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT || !n->name) return FALSE;
    if (ns_node_is_tag(n, NS_TAG_TEXTAREA)) return TRUE;
    if (!ns_node_is_tag(n, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(n, "type");
    if (!type || !*type) return TRUE;
    return g_ascii_strcasecmp(type, "text")     == 0 ||
           g_ascii_strcasecmp(type, "search")   == 0 ||
           g_ascii_strcasecmp(type, "email")    == 0 ||
           g_ascii_strcasecmp(type, "url")      == 0 ||
           g_ascii_strcasecmp(type, "tel")      == 0 ||
           g_ascii_strcasecmp(type, "number")   == 0 ||
           g_ascii_strcasecmp(type, "password") == 0;
}

gboolean
ns_node_is_contenteditable_host(const ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT || !n->name) return FALSE;
    if (ns_node_is_tag(n, NS_TAG_INPUT) || ns_node_is_tag(n, NS_TAG_TEXTAREA))
        return FALSE;
    return ns_ce_attr_enables(ns_element_get_attr(n, "contenteditable"));
}

gboolean
ns_node_is_editable(const ns_node *n)
{
    return ns_node_is_text_input(n) || ns_node_is_contenteditable_host(n);
}

gboolean
ns_node_spellcheck_used(const ns_node *n)
{
    for (const ns_node *cur = n; cur; cur = cur->parent) {
        if (cur->kind != NS_NODE_ELEMENT) continue;
        const char *v = ns_element_get_attr(cur, "spellcheck");
        if (!v) continue;
        if (!g_ascii_strcasecmp(v, "false")) return FALSE;
        if (!*v || !g_ascii_strcasecmp(v, "true")) return TRUE;
    }
    return TRUE;
}

void
ns_node_arm_spellcheck(ns_node *n)
{
    for (ns_node *cur = n; cur; cur = cur->parent) {
        if (ns_node_is_editable(cur) || ns_node_is_tag(cur, NS_TAG_INPUT) ||
            ns_node_is_tag(cur, NS_TAG_TEXTAREA)) {
            if (!ns_element_get_attr(cur, NS_SPELLCHECK_ARMED_ATTR))
                ns_element_set_attr(cur, NS_SPELLCHECK_ARMED_ATTR, "");
            return;
        }
    }
}

gboolean
ns_node_spellcheck_armed(const ns_node *n)
{
    for (const ns_node *cur = n; cur; cur = cur->parent)
        if (cur->kind == NS_NODE_ELEMENT &&
            ns_element_get_attr(cur, NS_SPELLCHECK_ARMED_ATTR))
            return TRUE;
    return FALSE;
}

const ns_node *
ns_node_spellcheck_host(const ns_node *n)
{
    for (const ns_node *cur = n; cur; cur = cur->parent)
        if (ns_node_is_editable(cur))
            return ns_node_spellcheck_used(cur) ? cur : NULL;
    return NULL;
}

gboolean
ns_input_value_is_dirty_mode(const ns_node *n)
{
    if (!n || !n->name || !ns_node_is_tag(n, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(n, "type");
    if (!type) return TRUE;
    return !(g_ascii_strcasecmp(type, "checkbox") == 0 ||
             g_ascii_strcasecmp(type, "radio")    == 0 ||
             g_ascii_strcasecmp(type, "submit")   == 0 ||
             g_ascii_strcasecmp(type, "reset")    == 0 ||
             g_ascii_strcasecmp(type, "button")   == 0 ||
             g_ascii_strcasecmp(type, "image")    == 0 ||
             g_ascii_strcasecmp(type, "file")     == 0 ||
             g_ascii_strcasecmp(type, "hidden")   == 0);
}

const char *
ns_input_used_value(const ns_node *n)
{
    if (!n) return NULL;
    if (ns_node_is_tag(n, NS_TAG_TEXTAREA)) {
        const char *dirty = ns_element_get_attr(n, "data-nd-vdirty");
        if (dirty) {
            const char *value = ns_element_get_attr(n, "data-nd-value");
            return value ? value : "";
        }
        for (const ns_node *c = n->first_child; c; c = c->next_sibling)
            if (c->kind == NS_NODE_TEXT && c->text)
                return c->text;
        return "";
    }
    if (ns_input_value_is_dirty_mode(n)) {
        const char *dirty = ns_element_get_attr(n, "data-nd-value");
        if (dirty) return dirty;
    }
    return ns_element_get_attr(n, "value");
}

char *
ns_textarea_default_value_dup(const ns_node *n)
{
    GString *value = g_string_new(NULL);
    if (n && ns_node_is_tag(n, NS_TAG_TEXTAREA)) {
        for (const ns_node *c = n->first_child; c; c = c->next_sibling)
            if (c->kind == NS_NODE_TEXT && c->text)
                g_string_append(value, c->text);
    }
    return g_string_free(value, FALSE);
}

static char *
ns_textarea_normalized_value_dup(const char *value)
{
    GString *normalized = g_string_new(NULL);
    for (const char *p = value ? value : ""; *p; p++) {
        if (*p == '\r') {
            if (p[1] == '\n') p++;
            g_string_append_c(normalized, '\n');
        } else {
            g_string_append_c(normalized, *p);
        }
    }
    return g_string_free(normalized, FALSE);
}

char *
ns_textarea_value_dup(const ns_node *n)
{
    const char *dirty = n ? ns_element_get_attr(n, "data-nd-vdirty") : NULL;
    if (dirty) {
        const char *value = ns_element_get_attr(n, "data-nd-value");
        return ns_textarea_normalized_value_dup(value ? value : "");
    }
    char *default_value = ns_textarea_default_value_dup(n);
    char *value = ns_textarea_normalized_value_dup(default_value);
    g_free(default_value);
    return value;
}

gboolean
ns_input_is_checked(const ns_node *n)
{
    if (!n) return FALSE;
    const char *dirty = ns_element_get_attr(n, "data-nd-checked");
    if (dirty) return strcmp(dirty, "1") == 0;
    return ns_element_get_attr(n, "checked") != NULL;
}

#define NS_EDITABLE_MAX_DEPTH 64

static gboolean
editable_text_is_blank(const ns_node *text)
{
    for (const char *p = text->text; p && *p; p++)
        if (!g_ascii_isspace(*p)) return FALSE;
    return TRUE;
}

static gboolean
editable_holds_children(const ns_node *n)
{
    return n->kind == NS_NODE_ELEMENT && n->name && !ns_html_is_void(n->name);
}

static ns_node *
editable_last_text(const ns_node *n, int depth)
{
    if (depth >= NS_EDITABLE_MAX_DEPTH) return NULL;
    for (ns_node *c = n->last_child; c; c = c->prev_sibling) {
        if (c->kind == NS_NODE_TEXT && c->text && !editable_text_is_blank(c))
            return c;
        ns_node *inner = editable_holds_children(c)
            ? editable_last_text(c, depth + 1) : NULL;
        if (inner) return inner;
    }
    return NULL;
}

ns_node *
ns_node_editable_text_node(const ns_node *host)
{
    if (!ns_node_is_contenteditable_host(host)) return NULL;
    for (ns_node *c = host->first_child; c; c = c->next_sibling)
        if (c->kind == NS_NODE_TEXT && c->text && !editable_text_is_blank(c))
            return c;
    ns_node *text = editable_last_text(host, 0);
    if (text) return text;
    const ns_node *container = ns_node_editable_text_container((ns_node *)host);
    for (ns_node *c = container->last_child; c; c = c->prev_sibling)
        if (c->kind == NS_NODE_TEXT && c->text) return c;
    return NULL;
}

ns_node *
ns_node_editable_text_container(ns_node *host)
{
    ns_node *at = host;
    for (int depth = 0; depth < NS_EDITABLE_MAX_DEPTH; depth++) {
        ns_node *inner = NULL;
        for (ns_node *c = at->last_child; c && !inner; c = c->prev_sibling)
            if (editable_holds_children(c)) inner = c;
        if (!inner) break;
        at = inner;
    }
    return at;
}

const char *
ns_node_editable_value(const ns_node *n)
{
    if (!n) return "";
    if (ns_node_is_tag(n, NS_TAG_TEXTAREA))
        return ns_input_used_value(n);
    if (ns_node_is_contenteditable_host(n)) {
        const ns_node *text = ns_node_editable_text_node(n);
        return text ? text->text : "";
    }
    const char *v = ns_input_used_value(n);
    return v ? v : "";
}

void
ns_node_set_editable_value(ns_node *n, const char *value)
{
    if (!n) return;
    if (ns_node_is_tag(n, NS_TAG_TEXTAREA)) {
        char *normalized = ns_textarea_normalized_value_dup(value);
        ns_element_set_attr(n, "data-nd-value", normalized);
        ns_element_set_attr(n, "data-nd-vdirty", "1");
        ns_element_set_attr(n, "data-nd-user-edited", "1");
        g_free(normalized);
    } else if (ns_node_is_contenteditable_host(n)) {
        ns_node *text = ns_node_editable_text_node(n);
        if (text) {
            ns_node_replace_text_owned(text, g_strdup(value ? value : ""));
            return;
        }
        ns_node *doc = n;
        while (doc->parent) doc = doc->parent;
        ns_node *container = ns_node_editable_text_container(n);
        for (ns_node *c = container->first_child; c; ) {
            ns_node *next = c->next_sibling;
            if (ns_node_is_tag(c, NS_TAG_BR)) {
                ns_node_remove(c);
                ns_doc_id_index_subtree_removed(doc, c);
                ns_doc_class_index_subtree_removed(doc, c);
                ns_doc_tag_index_subtree_removed(doc, c);
                ns_node_free(c);
            }
            c = next;
        }
        ns_node_append_child(container,
                             ns_node_new_text(g_strdup(value ? value : "")));
    } else if (ns_input_value_is_dirty_mode(n)) {
        ns_element_set_attr(n, "data-nd-value", value ? value : "");
        ns_element_set_attr(n, "data-nd-user-edited", "1");
    } else {
        ns_element_set_attr(n, "value", value ? value : "");
    }
}

void
ns_node_flatten_editable(ns_node *n)
{
    if (!ns_node_is_contenteditable_host(n)) return;
    char *txt = ns_node_collect_text(n);
    ns_node_set_editable_value(n, txt ? txt : "");
    g_free(txt);
}

gboolean
ns_node_is_numeric_input(const ns_node *control)
{
    if (!control || control->kind != NS_NODE_ELEMENT || !control->name)
        return FALSE;
    if (!ns_node_is_tag(control, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(control, "type");
    return type && g_ascii_strcasecmp(type, "number") == 0;
}

char *
ns_numeric_filter_insert(const char *insert, gsize len, gsize *out_len)
{
    GString *s = g_string_sized_new(len);
    for (gsize i = 0; insert && i < len; i++) {
        char c = insert[i];
        if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' ||
            c == 'e' || c == 'E')
            g_string_append_c(s, c);
    }
    if (out_len) *out_len = s->len;
    return g_string_free(s, FALSE);
}

static ns_node *
ns_node_new(ns_node_kind kind)
{
    ns_node *n = g_new0(ns_node, 1);
    n->kind = kind;
    return n;
}

ns_node *
ns_node_new_document(void)
{
    return ns_node_new(NS_NODE_DOCUMENT);
}

const char *
ns_element_namespace_uri(const ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT) return NULL;
    if (n->flags & NS_NODE_SVG_NS) return NS_SVG_NAMESPACE;
    if (n->flags & NS_NODE_MATHML_NS) return NS_MATHML_NAMESPACE;
    if (n->flags & NS_NODE_FOREIGN_NS)
        return ns_element_get_attr(n, "data-nd-ns-uri");
    return NULL;
}

ns_tag
ns_tag_lookup(const char *name)
{
    if (!name || !*name) return NS_TAG_UNKNOWN;
    gsize lo = 0, hi = G_N_ELEMENTS(ns_tag_sorted);
    while (lo < hi) {
        gsize mid = (lo + hi) / 2;
        int cmp = strcmp(ns_tag_names[ns_tag_sorted[mid]], name);
        if (cmp == 0) return (ns_tag)ns_tag_sorted[mid];
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return NS_TAG_UNKNOWN;
}

ns_node *
ns_node_new_element(char *name)
{
    ns_node *n = ns_node_new(NS_NODE_ELEMENT);
    n->name = name;
    n->tag = (guint16)ns_tag_lookup(name);
    n->flags |= NS_NODE_OWN_NAME;
    return n;
}

ns_node *
ns_node_new_text_len(char *text, guint32 len)
{
    ns_node *n = ns_node_new(NS_NODE_TEXT);
    n->text = text;
    n->text_len = len;
    n->flags |= NS_NODE_OWN_TEXT;
    return n;
}

ns_node *
ns_node_new_text(char *text)
{
    return ns_node_new_text_len(text, text ? (guint32)strlen(text) : 0);
}

ns_node *
ns_node_new_comment_len(char *text, guint32 len)
{
    ns_node *n = ns_node_new(NS_NODE_COMMENT);
    n->text = text;
    n->text_len = len;
    n->flags |= NS_NODE_OWN_TEXT;
    return n;
}

ns_node *
ns_node_new_comment(char *text)
{
    return ns_node_new_comment_len(text, text ? (guint32)strlen(text) : 0);
}

void
ns_node_set_name_borrow(ns_node *n, const char *name)
{
    if (!n) return;
    ns_node_set_name_borrow_tag(n, name, ns_tag_lookup(name));
}

void
ns_node_set_name_borrow_tag(ns_node *n, const char *name, ns_tag tag)
{
    if (!n) return;
    if (n->flags & NS_NODE_OWN_NAME)
        g_free(n->name);
    n->name = (char *)name;
    n->tag = n->kind == NS_NODE_ELEMENT ? (guint16)tag : 0;
    n->flags &= ~NS_NODE_OWN_NAME;
}

void
ns_node_set_name_owned(ns_node *n, char *name)
{
    if (!n) {
        g_free(name);
        return;
    }
    if (n->flags & NS_NODE_OWN_NAME)
        g_free(n->name);
    n->name = name;
    n->tag = n->kind == NS_NODE_ELEMENT ? (guint16)ns_tag_lookup(name) : 0;
    n->flags |= NS_NODE_OWN_NAME;
}

guint64
ns_text_hash(const char *s, gsize n)
{
    guint64 h = 1469598103934665603ULL;
    gsize i = 0;
    for (; i + 8 <= n; i += 8) {
        guint64 w;
        memcpy(&w, s + i, 8);
        h = (h ^ w) * 1099511628211ULL;
        h ^= h >> 29;
    }
    for (; i < n; i++)
        h = (h ^ (guchar)s[i]) * 1099511628211ULL;
    return h ^ n;
}

static void
node_text_hash_forget(ns_node *n)
{
    if (n->kind != NS_NODE_ELEMENT) n->text_hash = 0;
}

guint64
ns_node_text_hash(ns_node *n)
{
    if (!n || !n->text) return 0;
    if (n->kind == NS_NODE_ELEMENT)
        return ns_text_hash(n->text, n->text_len);
    if (!n->text_hash) {
        guint64 h = ns_text_hash(n->text, n->text_len);
        n->text_hash = h ? h : 1;
    }
    return n->text_hash;
}

void
ns_node_set_text_borrow(ns_node *n, const char *text)
{
    if (!n) return;
    node_text_hash_forget(n);
    if (n->flags & NS_NODE_OWN_TEXT)
        g_free(n->text);
    n->text = (char *)text;
    n->text_len = text ? (guint32)strlen(text) : 0;
    n->flags &= ~NS_NODE_OWN_TEXT;
}

void
ns_node_replace_text_len_owned(ns_node *n, char *text, guint32 len)
{
    if (!n) {
        g_free(text);
        return;
    }
    node_text_hash_forget(n);
    if (n->flags & NS_NODE_OWN_TEXT)
        g_free(n->text);
    n->text = text;
    n->text_len = len;
    n->flags |= NS_NODE_OWN_TEXT;
}

void
ns_node_replace_text_owned(ns_node *n, char *text)
{
    ns_node_replace_text_len_owned(n, text, text ? (guint32)strlen(text) : 0);
}

static void
ns_node_own_strings_one(ns_node *n)
{
    ns_class_set_clear(n);
    if (n->name && !(n->flags & NS_NODE_OWN_NAME)) {
        n->name = g_strdup(n->name);
        n->flags |= NS_NODE_OWN_NAME;
    }
    if (n->text && !(n->flags & NS_NODE_OWN_TEXT)) {
        n->text = g_strdup(n->text);
        n->flags |= NS_NODE_OWN_TEXT;
    }
    for (ns_attr *a = n->attrs; a; a = a->next) {
        if (a->name && !(a->flags & NS_ATTR_OWN_NAME)) {
            a->name = g_strdup(a->name);
            a->flags |= NS_ATTR_OWN_NAME;
        }
        if (a->value && !(a->flags & NS_ATTR_OWN_VALUE)) {
            a->value = ns_value_dup_len(a->value, a->value_len);
            a->flags |= NS_ATTR_OWN_VALUE;
        }
    }
}

void
ns_node_own_strings_deep(ns_node *n)
{
    if (!n) return;
    GPtrArray *stack = g_ptr_array_new();
    g_ptr_array_add(stack, n);
    while (stack->len > 0) {
        ns_node *cur = g_ptr_array_index(stack, stack->len - 1);
        g_ptr_array_set_size(stack, stack->len - 1);
        ns_node_own_strings_one(cur);
        if (ns_node_tpl_content(cur))
            g_ptr_array_add(stack, ns_node_tpl_content(cur));
        for (ns_node *c = cur->first_child; c; c = c->next_sibling)
            g_ptr_array_add(stack, c);
    }
    g_ptr_array_free(stack, TRUE);
}

void
ns_node_take_strings(ns_node *root)
{
    if (!root) return;
    ns_node_own_strings_deep(root);
    if (!root->extra) return;
    if (root->extra->backing && root->extra->backing_free)
        root->extra->backing_free(root->extra->backing);
    root->extra->backing = NULL;
    root->extra->backing_free = NULL;
}

static gboolean g_shadow_marker_seen;

static guint32
ns_attr_presence_bit(const char *name)
{
    if (!name) return 0;
    if ((name[0] | 0x20) == 'i' && (name[1] | 0x20) == 'd' && name[2] == '\0')
        return NS_NODE_ATTR_MAYBE_ID;
    if ((name[0] | 0x20) == 'd' &&
        g_ascii_strcasecmp(name, NS_SHADOW_ATTR) == 0) {
        g_shadow_marker_seen = TRUE;
        return NS_NODE_ATTR_MAYBE_SHADOW;
    }
    return 0;
}

static void
ns_attr_presence_removed(ns_node *el, const char *name)
{
    guint32 bit = ns_attr_presence_bit(name);
    if (!bit) return;
    el->flags &= ~bit;
    for (const ns_attr *a = el->attrs; a; a = a->next)
        el->flags |= ns_attr_presence_bit(a->name) & bit;
}

ns_attr *
ns_element_append_attr_borrow(ns_node *el, ns_attr *tail_hint,
                              const char *name, const char *value)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !name) return NULL;
    if (el->class_set) ns_class_set_clear(el);
    el->attr_bloom = 0;
    el->attr_gen++;
    ns_dom_attr_changed(name);
    ns_attr *a = g_new0(ns_attr, 1);
    a->name  = (char *)name;
    a->value = (char *)(value ? value : "");
    a->value_len = value ? (guint)strlen(value) : 0;
    a->flags = ns_str_is_ascii_lower(name) ? NS_ATTR_NAME_LOWER : 0;
    ns_attr *tail = tail_hint ? tail_hint : el->attrs;
    while (tail && tail->next) tail = tail->next;
    if (tail) tail->next = a;
    else      el->attrs = a;
    el->flags |= ns_attr_presence_bit(a->name);
    return a;
}

void
ns_node_attach_backing(ns_node *root, void *backing, void (*destroy)(void *))
{
    if (!root) {
        if (backing && destroy) destroy(backing);
        return;
    }
    ns_node_extra *extra = ns_node_extra_get(root);
    if (extra->backing && extra->backing_free)
        extra->backing_free(extra->backing);
    extra->backing = backing;
    extra->backing_free = destroy;
}

static void
ns_attr_free_one(ns_attr *a)
{
    if (!a) return;
    if (a->flags & NS_ATTR_OWN_NAME)  g_free(a->name);
    if (a->flags & NS_ATTR_OWN_VALUE) g_free(a->value);
    g_free(a->namespace_uri);
    g_free(a->prefix);
    g_free(a->local_name);
    g_free(a);
}

static void
ns_attr_free(ns_attr *a)
{
    while (a) {
        ns_attr *next = a->next;
        ns_attr_free_one(a);
        a = next;
    }
}

typedef struct ns_class_set {
    guint n;
    struct { const char *p; guint len; } tok[];
} ns_class_set;

static ns_class_set g_nd_empty_class_set;

static inline gboolean
ns_clsset_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static ns_class_set *
ns_class_set_build(const char *cls)
{
    guint n = 0;
    for (const char *s = cls; *s; ) {
        while (*s && ns_clsset_ws(*s)) s++;
        if (!*s) break;
        while (*s && !ns_clsset_ws(*s)) s++;
        n++;
    }
    if (n == 0) return &g_nd_empty_class_set;
    ns_class_set *cs = g_malloc(sizeof *cs + (gsize)n * sizeof cs->tok[0]);
    cs->n = 0;
    for (const char *s = cls; *s; ) {
        while (*s && ns_clsset_ws(*s)) s++;
        if (!*s) break;
        const char *t = s;
        while (*s && !ns_clsset_ws(*s)) s++;
        cs->tok[cs->n].p = t;
        cs->tok[cs->n].len = (guint)(s - t);
        cs->n++;
    }
    return cs;
}

static void
ns_class_set_clear(ns_node *el)
{
    if (el->class_set && el->class_set != &g_nd_empty_class_set)
        g_free(el->class_set);
    el->class_set = NULL;
}

gboolean
ns_node_has_class(const ns_node *el, const char *name, gsize len)
{
    if (!el || el->kind != NS_NODE_ELEMENT) return FALSE;
    ns_class_set *cs = el->class_set;
    if (!cs) {
        const char *cls = ns_element_get_attr(el, "class");
        cs = (cls && *cls) ? ns_class_set_build(cls) : &g_nd_empty_class_set;
        ((ns_node *)el)->class_set = cs;
    }
    for (guint i = 0; i < cs->n; i++)
        if (cs->tok[i].len == len && memcmp(cs->tok[i].p, name, len) == 0)
            return TRUE;
    return FALSE;
}

static ns_node_invalidator g_js_invalidator;

void
ns_node_free(ns_node *node)
{
    if (!node)
        return;

    GPtrArray *stack = g_ptr_array_new();
    g_ptr_array_add(stack, node);

    while (stack->len > 0) {
        ns_node *cur = g_ptr_array_index(stack, stack->len - 1);
        if (ns_node_tpl_content(cur)) {
            ns_node *tc = cur->extra->tpl_content;
            cur->extra->tpl_content = NULL;
            g_ptr_array_add(stack, tc);
            continue;
        }
        if (cur->first_child) {
            ns_node *c = cur->first_child;
            cur->first_child = NULL;
            while (c) {
                ns_node *next = c->next_sibling;
                c->next_sibling = NULL;
                c->parent = NULL;
                g_ptr_array_add(stack, c);
                c = next;
            }
            continue;
        }
        g_ptr_array_set_size(stack, stack->len - 1);
        if ((cur->flags & NS_NODE_JS_ARMED) && g_js_invalidator)
            g_js_invalidator(cur);
        if (cur == ns_dom_active_modal())
            ns_dom_set_active_modal(NULL);
        ns_css_forget_node(cur);
        ns_smil_forget_node(cur);
        if (cur->kind == NS_NODE_ELEMENT) {
            ns_video_forget_node(cur);
            ns_webgl_forget_node(cur);
#ifdef ND_HAVE_WEBGPU
            ns_webgpu_forget_node(cur);
#endif
        }
        if (cur->flags & NS_NODE_OWN_NAME) g_free(cur->name);
        if (cur->flags & NS_NODE_OWN_TEXT) g_free(cur->text);
        ns_class_set_clear(cur);
        ns_attr_free(cur->attrs);
        ns_node_extra *extra = g_steal_pointer(&cur->extra);
        if (extra) {
            if (extra->backing && extra->backing_free)
                extra->backing_free(extra->backing);
            if (extra->id_index) {
                g_hash_table_destroy(extra->id_index);
                ns_id_index_state_forget(cur);
            }
            if (extra->class_index) g_hash_table_destroy(extra->class_index);
            if (extra->tag_index) g_hash_table_destroy(extra->tag_index);
            g_free(extra);
        }
        g_free(cur);
    }
    g_ptr_array_free(stack, TRUE);
}

ns_node_extra *
ns_node_extra_get(ns_node *n)
{
    if (!n->extra) n->extra = g_new0(ns_node_extra, 1);
    return n->extra;
}

void
ns_node_set_source_position(ns_node *n, int line, int col)
{
    ns_node_extra *extra = ns_node_extra_get(n);
    extra->src_line = line;
    extra->src_col = col;
}

void
ns_node_arm_invalidator(ns_node *n, ns_node_invalidator invalidate)
{
    g_js_invalidator = invalidate;
    n->flags |= NS_NODE_JS_ARMED;
}

void
ns_node_disarm_invalidator(ns_node *n)
{
    n->flags &= ~NS_NODE_JS_ARMED;
}

static void
ns_node_detach(ns_node *child)
{
    ns_node *p = child->parent;
    if (!p)
        return;
    g_dom_tree_serial++;
    if (child->prev_sibling)
        child->prev_sibling->next_sibling = child->next_sibling;
    else
        p->first_child = child->next_sibling;
    if (child->next_sibling)
        child->next_sibling->prev_sibling = child->prev_sibling;
    else
        p->last_child = child->prev_sibling;
    child->parent = NULL;
    child->prev_sibling = NULL;
    child->next_sibling = NULL;
}

void
ns_node_append_child(ns_node *parent, ns_node *child)
{
    g_return_if_fail(parent != NULL);
    g_return_if_fail(child != NULL);

    ns_node_detach(child);
    g_dom_tree_serial++;
    child->parent = parent;
    child->prev_sibling = parent->last_child;
    if (parent->last_child)
        parent->last_child->next_sibling = child;
    else
        parent->first_child = child;
    parent->last_child = child;
}

void
ns_node_remove(ns_node *child)
{
    ns_node_detach(child);
}

ns_node *
ns_node_next_in_subtree(const ns_node *node, const ns_node *root,
                        gboolean descend)
{
    if (descend && node->first_child)
        return node->first_child;
    for (const ns_node *n = node; n && n != root; n = n->parent)
        if (n->next_sibling)
            return n->next_sibling;
    return NULL;
}

gboolean
ns_node_is_pdf_embed(const ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT || !n->name ||
        !ns_node_is_tag(n, NS_TAG_EMBED))
        return FALSE;
    const char *type = ns_element_get_attr(n, "type");
    if (type && *type)
        return g_ascii_strncasecmp(type, "application/pdf", 15) == 0;
    const char *src = ns_element_get_attr(n, "src");
    gsize path = src ? strcspn(src, "?#") : 0;
    return path >= 4 && g_ascii_strncasecmp(src + path - 4, ".pdf", 4) == 0;
}

gboolean
ns_attr_name_is_internal(const char *name)
{
    return name && g_ascii_strncasecmp(name, "data-nd-", 8) == 0;
}

const char *
ns_attr_local_name(const ns_attr *attr)
{
    if (!attr) return "";
    return attr->local_name ? attr->local_name : (attr->name ? attr->name : "");
}

static const char *
ns_attr_normalize_namespace(const char *namespace_uri)
{
    return (namespace_uri && *namespace_uri) ? namespace_uri : NULL;
}

static gboolean
ns_attr_namespace_equal(const char *a, const char *b)
{
    a = ns_attr_normalize_namespace(a);
    b = ns_attr_normalize_namespace(b);
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

static gboolean
ns_attr_matches_ns(const ns_attr *attr, const char *namespace_uri,
                   const char *local_name)
{
    if (!attr || !local_name) return FALSE;
    return ns_attr_namespace_equal(attr->namespace_uri, namespace_uri) &&
           strcmp(ns_attr_local_name(attr), local_name) == 0;
}

static gboolean
ns_attr_names_exact(const ns_node *el)
{
    return (el->flags & (NS_NODE_SVG_NS | NS_NODE_KEEP_CASE |
                         NS_NODE_XML_DOC)) != 0;
}

static gboolean
ns_attr_name_is(const ns_node *el, const char *stored, const char *name)
{
    if (ns_attr_names_exact(el)) return strcmp(stored, name) == 0;
    return g_ascii_strcasecmp(stored, name) == 0;
}

static gboolean
ns_node_is_document_root(const ns_node *n)
{
    return n->kind == NS_NODE_DOCUMENT && !(n->flags & NS_NODE_FRAGMENT);
}

gboolean
ns_node_in_html_document(const ns_node *n)
{
    if (!(n->flags & (NS_NODE_XML_DOC | NS_NODE_KEEP_CASE))) return TRUE;
    const ns_node *p = n->parent;
    for (int depth = 0; p && !ns_node_is_document_root(p) &&
                        depth < NS_DOM_MAX_DEPTH; depth++)
        p = p->parent;
    return p && ns_node_is_document_root(p) && !(p->flags & NS_NODE_XML_DOC);
}

char *
ns_value_dup_len(const char *value, gsize len)
{
    char *v = g_malloc(len + 1);
    if (len && value) memcpy(v, value, len);
    v[len] = '\0';
    return v;
}

void
ns_element_set_attr_len(ns_node *el, const char *name,
                        const char *value, gssize len)
{
    g_return_if_fail(el != NULL);
    g_return_if_fail(el->kind == NS_NODE_ELEMENT);
    g_return_if_fail(name != NULL);

    gsize vlen = len < 0 ? (value ? strlen(value) : 0) : (gsize)len;
    if (el->class_set && g_ascii_strcasecmp(name, "class") == 0)
        ns_class_set_clear(el);
    el->attr_bloom = 0;
    el->attr_gen++;
    ns_dom_attr_changed(name);

    ns_attr *tail = NULL;
    for (ns_attr *a = el->attrs; a; a = a->next) {
        if (ns_attr_name_is(el, a->name, name)) {
            if (a->flags & NS_ATTR_OWN_VALUE) g_free(a->value);
            a->value = ns_value_dup_len(value, vlen);
            a->value_len = (guint)vlen;
            a->flags |= NS_ATTR_OWN_VALUE;
            return;
        }
        tail = a;
    }
    ns_attr *a = g_new0(ns_attr, 1);
    a->name = g_strdup(name);
    a->value = ns_value_dup_len(value, vlen);
    a->value_len = (guint)vlen;
    a->flags = NS_ATTR_OWN_NAME | NS_ATTR_OWN_VALUE |
               (ns_str_is_ascii_lower(name) ? NS_ATTR_NAME_LOWER : 0);
    a->next = NULL;
    if (tail) tail->next = a;
    else      el->attrs = a;
    el->flags |= ns_attr_presence_bit(a->name);
}

void
ns_element_set_attr(ns_node *el, const char *name, const char *value)
{
    ns_element_set_attr_len(el, name, value, -1);
}

void
ns_element_set_attr_ns(ns_node *el, const char *namespace_uri,
                       const char *prefix, const char *local_name,
                       const char *name, const char *value)
{
    g_return_if_fail(el != NULL);
    g_return_if_fail(el->kind == NS_NODE_ELEMENT);
    g_return_if_fail(local_name != NULL);

    const char *ns = ns_attr_normalize_namespace(namespace_uri);
    const char *pfx = prefix && *prefix ? prefix : NULL;
    const char *qualified = name && *name ? name : local_name;

    if (el->class_set && (g_ascii_strcasecmp(local_name, "class") == 0 ||
                          g_ascii_strcasecmp(qualified, "class") == 0))
        ns_class_set_clear(el);
    el->attr_bloom = 0;
    el->attr_gen++;
    ns_dom_attr_changed(local_name);
    ns_dom_attr_changed(qualified);

    gsize vlen = value ? strlen(value) : 0;
    ns_attr *tail = NULL;
    for (ns_attr *a = el->attrs; a; a = a->next) {
        if (ns_attr_matches_ns(a, ns, local_name)) {
            if (a->flags & NS_ATTR_OWN_VALUE) g_free(a->value);
            a->value = ns_value_dup_len(value, vlen);
            a->value_len = (guint)vlen;
            a->flags |= NS_ATTR_OWN_VALUE;
            return;
        }
        tail = a;
    }

    ns_attr *a = g_new0(ns_attr, 1);
    a->name = g_strdup(qualified);
    a->value = ns_value_dup_len(value, vlen);
    a->value_len = (guint)vlen;
    a->namespace_uri = ns ? g_strdup(ns) : NULL;
    a->prefix = pfx ? g_strdup(pfx) : NULL;
    a->local_name = g_strdup(local_name);
    a->flags = NS_ATTR_OWN_NAME | NS_ATTR_OWN_VALUE |
               (ns_str_is_ascii_lower(qualified) ? NS_ATTR_NAME_LOWER : 0);
    if (tail) tail->next = a;
    else      el->attrs = a;
    el->flags |= ns_attr_presence_bit(a->name);
}

void
ns_element_remove_attr(ns_node *el, const char *name)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !name) return;
    if (el->class_set && g_ascii_strcasecmp(name, "class") == 0)
        ns_class_set_clear(el);
    el->attr_bloom = 0;
    el->attr_gen++;
    ns_dom_attr_changed(name);
    ns_attr **link = &el->attrs;
    while (*link) {
        if (ns_attr_name_is(el, (*link)->name, name)) {
            ns_attr *dead = *link;
            *link = dead->next;
            ns_attr_presence_removed(el, dead->name);
            ns_attr_free_one(dead);
            return;
        }
        link = &(*link)->next;
    }
}

void
ns_element_remove_attr_ns(ns_node *el, const char *namespace_uri,
                          const char *local_name)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !local_name) return;
    const char *ns = ns_attr_normalize_namespace(namespace_uri);
    if (el->class_set && g_ascii_strcasecmp(local_name, "class") == 0)
        ns_class_set_clear(el);
    el->attr_bloom = 0;
    el->attr_gen++;
    ns_dom_attr_changed(local_name);
    ns_attr **link = &el->attrs;
    while (*link) {
        if (ns_attr_matches_ns(*link, ns, local_name)) {
            ns_attr *dead = *link;
            *link = dead->next;
            ns_attr_presence_removed(el, dead->name);
            ns_attr_free_one(dead);
            return;
        }
        link = &(*link)->next;
    }
}

#define NS_DOM_MAX_DEPTH 512

static ns_node *
ns_node_clone_depth(const ns_node *src, gboolean deep, int depth)
{
    if (!src || depth >= NS_DOM_MAX_DEPTH) return NULL;
    ns_node *out = NULL;
    switch (src->kind) {
    case NS_NODE_ELEMENT:
        out = ns_node_new_element(src->name ? g_strdup(src->name) : g_strdup(""));
        out->flags |= src->flags & (NS_NODE_SVG_NS | NS_NODE_FOREIGN_NS |
                                    NS_NODE_MATHML_NS |
                                    NS_NODE_KEEP_CASE |
                                    NS_NODE_INPUT_INDETERMINATE |
                                    NS_NODE_STYLE_ATTR_TRUSTED);
        for (const ns_attr *a = src->attrs; a; a = a->next)
            ns_element_set_attr_ns(out, a->namespace_uri, a->prefix,
                                   ns_attr_local_name(a), a->name,
                                   a->value ? a->value : "");
        if (ns_element_get_attr(out, NS_CUSTOM_STATES_ATTR))
            ns_element_remove_attr(out, NS_CUSTOM_STATES_ATTR);
        if (ns_element_get_attr(out, "data-nd-frame-referrer"))
            ns_element_remove_attr(out, "data-nd-frame-referrer");
        break;
    case NS_NODE_TEXT:
        out = ns_node_new_text_len(src->text ? g_memdup2(src->text, src->text_len + 1) : g_strdup(""),
                                  src->text_len);
        break;
    case NS_NODE_DOCTYPE:
        out = ns_node_new_element(src->name ? g_strdup(src->name) : g_strdup(""));
        for (const ns_attr *a = src->attrs; a; a = a->next)
            ns_element_set_attr_ns(out, a->namespace_uri, a->prefix,
                                   ns_attr_local_name(a), a->name,
                                   a->value ? a->value : "");
        out->kind = NS_NODE_DOCTYPE;
        break;
    case NS_NODE_DOCUMENT:
    case NS_NODE_COMMENT:
        out = ns_node_new(src->kind);
        if (src->text) {
            out->text = g_memdup2(src->text, src->text_len + 1);
            out->text_len = src->text_len;
            out->flags |= NS_NODE_OWN_TEXT;
        }
        if (src->name) {
            out->name = g_strdup(src->name);
            out->flags |= NS_NODE_OWN_NAME;
        }
        for (const ns_attr *a = src->attrs; a; a = a->next)
            ns_element_set_attr_ns(out, a->namespace_uri, a->prefix,
                                   ns_attr_local_name(a), a->name,
                                   a->value ? a->value : "");
        break;
    }
    if (out) out->flags |= src->flags & (NS_NODE_FRAGMENT | NS_NODE_CDATA |
                                         NS_NODE_PI);
    if (deep && out) {
        for (const ns_node *c = src->first_child; c; c = c->next_sibling) {
            if (ns_node_is_embedded_doc(c)) continue;
            ns_node *cc = ns_node_clone_depth(c, TRUE, depth + 1);
            if (cc) ns_node_append_child(out, cc);
        }
        if (ns_node_tpl_content(src))
            ns_node_extra_get(out)->tpl_content = ns_node_clone_depth(src->extra->tpl_content, TRUE,
                                                   depth + 1);
    }
    return out;
}

ns_node *
ns_node_clone(const ns_node *src, gboolean deep)
{
    return ns_node_clone_depth(src, deep, 0);
}

ns_node *
ns_template_content_get(ns_node *tpl)
{
    if (!tpl) return NULL;
    if (!ns_node_tpl_content(tpl)) {
        ns_node *frag = ns_node_new_document();
        if (!frag) return NULL;
        frag->flags |= NS_NODE_FRAGMENT | NS_NODE_TEMPLATE_CONTENT;
        ns_node_extra_get(tpl)->tpl_content = frag;
    }
    return tpl->extra->tpl_content;
}

guint64
ns_attr_name_bloom_bit(const char *name)
{
    guint32 h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        h ^= *p;
        h *= 16777619u;
    }
    return (guint64)1 << (h & 63);
}

guint64
ns_node_attr_bloom(const ns_node *el)
{
    if (el->attr_bloom) return el->attr_bloom;
    guint64 b = 0;
    for (const ns_attr *a = el->attrs; a; a = a->next)
        if (a->name) b |= ns_attr_name_bloom_bit(a->name);
    ((ns_node *)el)->attr_bloom = b;
    return b;
}

const ns_attr *
ns_element_find_attr(const ns_node *el, const char *name)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !name)
        return NULL;

    if (ns_attr_names_exact(el)) {
        for (const ns_attr *a = el->attrs; a; a = a->next)
            if (a->name && strcmp(a->name, name) == 0)
                return a;
        return NULL;
    }
    if (ns_str_is_ascii_lower(name)) {
        char c0 = name[0];
        for (const ns_attr *a = el->attrs; a; a = a->next) {
            const char *an = a->name;
            if (!an) continue;
            if (a->flags & NS_ATTR_NAME_LOWER) {
                if (an[0] == c0 && strcmp(an, name) == 0) return a;
            } else if (g_ascii_strcasecmp(an, name) == 0) {
                return a;
            }
        }
        return NULL;
    }
    for (const ns_attr *a = el->attrs; a; a = a->next) {
        if (g_ascii_strcasecmp(a->name, name) == 0)
            return a;
    }
    return NULL;
}

gboolean
ns_element_has_shadow_marker(const ns_node *el)
{
    return el && el->kind == NS_NODE_ELEMENT &&
           (el->flags & NS_NODE_ATTR_MAYBE_SHADOW) &&
           ns_element_find_attr(el, NS_SHADOW_ATTR) != NULL;
}

const ns_node *
ns_element_shadow_root(const ns_node *host)
{
    if (!host || host->kind != NS_NODE_ELEMENT) return NULL;
    for (const ns_node *c = host->first_child; c; c = c->next_sibling)
        if (c->kind == NS_NODE_ELEMENT && ns_element_has_shadow_marker(c))
            return c;
    return NULL;
}

gboolean
ns_dom_shadow_marker_seen(void)
{
    return g_shadow_marker_seen;
}

const char *
ns_element_id_attr(const ns_node *el)
{
    if (!el || el->kind != NS_NODE_ELEMENT ||
        !(el->flags & NS_NODE_ATTR_MAYBE_ID))
        return NULL;
    return ns_element_get_attr(el, "id");
}

const char *
ns_element_get_attr(const ns_node *el, const char *name)
{
    const ns_attr *a = ns_element_find_attr(el, name);
    return a ? a->value : NULL;
}

const char *
ns_element_get_attr_len(const ns_node *el, const char *name, gsize *out_len)
{
    const ns_attr *a = ns_element_find_attr(el, name);
    if (!a) { if (out_len) *out_len = 0; return NULL; }
    if (out_len) *out_len = a->value_len;
    return a->value;
}

const ns_attr *
ns_element_find_attr_ns(const ns_node *el, const char *namespace_uri,
                        const char *local_name)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !local_name)
        return NULL;
    const char *ns = ns_attr_normalize_namespace(namespace_uri);
    for (const ns_attr *a = el->attrs; a; a = a->next)
        if (ns_attr_matches_ns(a, ns, local_name))
            return a;
    return NULL;
}

gboolean
ns_node_is_element_named(const ns_node *n, const char *tag)
{
    return n && n->kind == NS_NODE_ELEMENT && n->name && tag &&
           strcmp(n->name, tag) == 0;
}

gboolean
ns_input_is_one_line_text(const ns_node *n)
{
    if (!ns_node_is_tag(n, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(n, "type");
    if (!type) return TRUE;
    static const char *const other_states[] = {
        "button", "checkbox", "color", "date", "datetime-local", "file",
        "hidden", "image", "month", "number", "radio", "range", "reset",
        "submit", "time", "week",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(other_states); i++)
        if (g_ascii_strcasecmp(type, other_states[i]) == 0) return FALSE;
    return TRUE;
}

const ns_node *
ns_node_root(const ns_node *n)
{
    if (!n) return NULL;
    int depth = 0;
    while (n->parent && depth++ < NS_DOM_MAX_DEPTH) n = n->parent;
    return n;
}

const ns_node *
ns_node_document_or_root(const ns_node *n)
{
    int depth = 0;
    for (const ns_node *p = n; p && depth++ < NS_DOM_MAX_DEPTH; p = p->parent)
        if (p->kind == NS_NODE_DOCUMENT) return p;
    return ns_node_root(n);
}

static gboolean
ns_dom_tree_scope_boundary(const ns_node *n)
{
    return n &&
        ((n->kind == NS_NODE_DOCUMENT && n->parent) ||
         ns_element_has_shadow_marker(n));
}

static ns_node *
ns_node_find_first_element_depth(const ns_node *root, const char *tag, int depth)
{
    if (!root || !tag || depth >= NS_DOM_MAX_DEPTH) return NULL;
    if (ns_node_is_element_named(root, tag))
        return (ns_node *)root;
    for (const ns_node *c = root->first_child; c; c = c->next_sibling) {
        if (ns_dom_tree_scope_boundary(c)) continue;
        ns_node *m = ns_node_find_first_element_depth(c, tag, depth + 1);
        if (m) return m;
    }
    return NULL;
}

ns_node *
ns_node_find_first_element(const ns_node *root, const char *tag)
{
    if (root && tag && *tag && ns_node_tag_index(root)) {
        GPtrArray *list = ns_doc_tag_index_lookup(root, tag);
        if (list && list->len > 0) return g_ptr_array_index(list, 0);
        return NULL;
    }
    return ns_node_find_first_element_depth(root, tag, 0);
}

static ns_node *
ns_node_find_by_id_depth(const ns_node *root, const char *id, int depth)
{
    if (!root || !id || depth >= NS_DOM_MAX_DEPTH) return NULL;
    if (root->kind == NS_NODE_ELEMENT) {
        const char *eid = ns_element_id_attr(root);
        if (eid && strcmp(eid, id) == 0) return (ns_node *)root;
    }
    if (ns_node_is_html_tag(root, NS_TAG_TEMPLATE)) return NULL;
    for (const ns_node *c = root->first_child; c; c = c->next_sibling) {
        if (ns_dom_tree_scope_boundary(c)) continue;
        ns_node *m = ns_node_find_by_id_depth(c, id, depth + 1);
        if (m) return m;
    }
    return NULL;
}

typedef void (*ns_doc_index_visit)(ns_node *doc, ns_node *n);

static void
ns_doc_index_walk(ns_node *doc, ns_node *root, gboolean scoped,
                  ns_doc_index_visit visit)
{
    ns_node *n = root;
    while (n) {
        gboolean descend = TRUE;
        if (scoped && n != doc && ns_dom_tree_scope_boundary(n)) {
            descend = FALSE;
        } else {
            visit(doc, n);
            if (scoped && ns_node_is_html_tag(n, NS_TAG_TEMPLATE))
                descend = FALSE;
        }
        n = ns_node_next_in_subtree(n, root, descend);
    }
}

static void
ns_doc_id_index_add_node(ns_node *doc, ns_node *n)
{
    if (n->kind != NS_NODE_ELEMENT) return;
    const char *eid = ns_element_id_attr(n);
    if (eid && *eid && !g_hash_table_contains(ns_node_id_index(doc), eid))
        g_hash_table_insert(ns_node_id_index(doc), g_strdup(eid), n);
}

static void
ns_doc_id_index_remove_node(ns_node *doc, ns_node *n)
{
    if (n->kind != NS_NODE_ELEMENT) return;
    const char *eid = ns_element_id_attr(n);
    if (eid && *eid && g_hash_table_lookup(ns_node_id_index(doc), eid) == n)
        g_hash_table_remove(ns_node_id_index(doc), eid);
}

void
ns_doc_id_index_build(ns_node *doc)
{
    if (!doc) return;
    if (ns_node_id_index(doc)) {
        g_hash_table_remove_all(ns_node_id_index(doc));
    } else {
        ns_node_extra_get(doc)->id_index = g_hash_table_new_full(g_str_hash, g_str_equal,
                                              g_free, NULL);
    }
    ns_doc_index_walk(doc, doc, TRUE, ns_doc_id_index_add_node);
    ns_id_index_note_complete(doc);
}

void
ns_doc_id_index_register(ns_node *doc, const char *id, ns_node *node)
{
    if (!doc || !ns_node_id_index(doc) || !id || !*id || !node) return;
    if (g_hash_table_contains(ns_node_id_index(doc), id)) return;
    g_hash_table_insert(ns_node_id_index(doc), g_strdup(id), node);
}

void
ns_doc_id_index_unregister(ns_node *doc, const char *id, const ns_node *node)
{
    if (!doc || !ns_node_id_index(doc) || !id || !*id) return;
    gpointer cur = g_hash_table_lookup(ns_node_id_index(doc), id);
    if (cur == node) g_hash_table_remove(ns_node_id_index(doc), id);
}

void
ns_doc_id_index_subtree_added(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_id_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, TRUE, ns_doc_id_index_add_node);
}

void
ns_doc_id_index_subtree_removed(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_id_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, FALSE, ns_doc_id_index_remove_node);
}

#define NS_DOC_INDEX_SCAN_MAX 64

typedef struct ns_doc_index_bucket {
    GPtrArray  *nodes;
    GHashTable *members;
    gboolean    unsorted;
} ns_doc_index_bucket;

static ns_doc_index_bucket *
ns_doc_index_bucket_new(void)
{
    ns_doc_index_bucket *b = g_new0(ns_doc_index_bucket, 1);
    b->nodes = g_ptr_array_new();
    return b;
}

static void
ns_doc_index_bucket_free(gpointer p)
{
    ns_doc_index_bucket *b = p;
    g_ptr_array_free(b->nodes, TRUE);
    if (b->members) g_hash_table_destroy(b->members);
    g_free(b);
}

int
ns_node_document_order_cmp(const ns_node *a, const ns_node *b)
{
    if (a == b) return 0;
    int da = 0, db = 0;
    for (const ns_node *p = a; p && da < NS_DOM_MAX_DEPTH; p = p->parent) da++;
    for (const ns_node *p = b; p && db < NS_DOM_MAX_DEPTH; p = p->parent) db++;
    const ns_node *ca = a, *cb = b;
    int x = da, y = db;
    while (x > y && ca) { ca = ca->parent; x--; }
    while (y > x && cb) { cb = cb->parent; y--; }
    if (ca == cb) return da < db ? -1 : 1;
    int guard = 0;
    while (ca && cb && ca->parent != cb->parent && guard++ < NS_DOM_MAX_DEPTH) {
        ca = ca->parent;
        cb = cb->parent;
    }
    if (!ca || !cb) return (a < b) ? -1 : 1;
    const ns_node *par = ca->parent;
    if (par) {
        if (ca == par->first_child || cb == par->last_child) return -1;
        if (cb == par->first_child || ca == par->last_child) return 1;
    }
    const ns_node *fwd = ca->next_sibling;
    const ns_node *back = ca->prev_sibling;
    while (fwd || back) {
        if (fwd == cb) return -1;
        if (back == cb) return 1;
        if (fwd) fwd = fwd->next_sibling;
        if (back) back = back->prev_sibling;
    }
    return 0;
}

static gboolean g_doc_index_building;

static void
ns_doc_index_bucket_track_members(ns_doc_index_bucket *b)
{
    if (b->members) return;
    b->members = g_hash_table_new(g_direct_hash, g_direct_equal);
    for (guint i = 0; i < b->nodes->len; i++)
        g_hash_table_add(b->members, g_ptr_array_index(b->nodes, i));
}

static void
ns_doc_index_bucket_add(ns_doc_index_bucket *b, ns_node *node)
{
    GPtrArray *arr = b->nodes;
    if (g_doc_index_building) {
        if (arr->len == 0 ||
            g_ptr_array_index(arr, arr->len - 1) != node) {
            g_ptr_array_add(arr, node);
            if (b->members) g_hash_table_add(b->members, node);
        }
        return;
    }
    if (b->unsorted) {
        if (g_hash_table_add(b->members, node))
            g_ptr_array_add(arr, node);
        return;
    }
    if (arr->len == 0 ||
        ns_node_document_order_cmp(node, g_ptr_array_index(arr, arr->len - 1)) > 0) {
        g_ptr_array_add(arr, node);
        if (b->members) g_hash_table_add(b->members, node);
        return;
    }
    if (arr->len > NS_DOC_INDEX_SCAN_MAX) {
        ns_doc_index_bucket_track_members(b);
        if (g_hash_table_add(b->members, node)) {
            g_ptr_array_add(arr, node);
            b->unsorted = TRUE;
        }
        return;
    }
    guint lo = 0, hi = arr->len;
    while (lo < hi) {
        guint mid = (lo + hi) / 2;
        int c = ns_node_document_order_cmp(node,
                                           g_ptr_array_index(arr, mid));
        if (c == 0)
            return;
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    g_ptr_array_insert(arr, (gint)lo, node);
    if (b->members) g_hash_table_add(b->members, node);
}

static void
ns_doc_index_bucket_remove(ns_doc_index_bucket *b, ns_node *node)
{
    GPtrArray *arr = b->nodes;
    if (!b->unsorted && arr->len > 0 &&
        g_ptr_array_index(arr, arr->len - 1) == node) {
        g_ptr_array_set_size(arr, arr->len - 1);
        if (b->members) g_hash_table_remove(b->members, node);
        return;
    }
    if (!b->unsorted && arr->len <= NS_DOC_INDEX_SCAN_MAX) {
        for (guint k = 0; k < arr->len; k++) {
            if (g_ptr_array_index(arr, k) == node) {
                g_ptr_array_remove_index(arr, k);
                if (b->members) g_hash_table_remove(b->members, node);
                break;
            }
        }
        return;
    }
    ns_doc_index_bucket_track_members(b);
    if (g_hash_table_remove(b->members, node))
        b->unsorted = TRUE;
}

static gint
ns_doc_index_order_compare(gconstpointer a, gconstpointer b)
{
    return ns_node_document_order_cmp(*(const ns_node *const *)a,
                                      *(const ns_node *const *)b);
}

static void
ns_doc_index_bucket_collect_in_order(const ns_node *doc,
                                     ns_doc_index_bucket *b)
{
    GPtrArray *arr = b->nodes;
    guint want = g_hash_table_size(b->members);
    const ns_node *n = doc;
    while (n && arr->len < want) {
        if (g_hash_table_contains(b->members, n))
            g_ptr_array_add(arr, (gpointer)n);
        if (n->first_child) {
            n = n->first_child;
            continue;
        }
        while (n && n != doc && !n->next_sibling) n = n->parent;
        n = (n && n != doc) ? n->next_sibling : NULL;
    }
    if (arr->len == want) return;
    GHashTable *seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    for (guint i = 0; i < arr->len; i++)
        g_hash_table_add(seen, g_ptr_array_index(arr, i));
    GPtrArray *rest = g_ptr_array_new();
    GHashTableIter it;
    gpointer key;
    g_hash_table_iter_init(&it, b->members);
    while (g_hash_table_iter_next(&it, &key, NULL))
        if (!g_hash_table_contains(seen, key)) g_ptr_array_add(rest, key);
    g_ptr_array_sort(rest, ns_doc_index_order_compare);
    for (guint i = 0; i < rest->len; i++)
        g_ptr_array_add(arr, g_ptr_array_index(rest, i));
    g_ptr_array_free(rest, TRUE);
    g_hash_table_destroy(seen);
}

static GPtrArray *
ns_doc_index_bucket_nodes(const ns_node *doc, ns_doc_index_bucket *b)
{
    if (!b) return NULL;
    if (!b->unsorted) return b->nodes;
    g_ptr_array_set_size(b->nodes, 0);
    if (g_hash_table_size(b->members) <= NS_DOC_INDEX_SCAN_MAX) {
        GHashTableIter it;
        gpointer key;
        g_hash_table_iter_init(&it, b->members);
        while (g_hash_table_iter_next(&it, &key, NULL))
            g_ptr_array_add(b->nodes, key);
        g_ptr_array_sort(b->nodes, ns_doc_index_order_compare);
    } else {
        ns_doc_index_bucket_collect_in_order(doc, b);
    }
    b->unsorted = FALSE;
    return b->nodes;
}

static void
ns_doc_class_index_add_token(GHashTable *map, const char *tok, gsize tok_len,
                             ns_node *node)
{
    if (tok_len == 0) return;
    char stack[96];
    gchar *key;
    if (tok_len < sizeof(stack)) {
        memcpy(stack, tok, tok_len);
        stack[tok_len] = '\0';
        key = stack;
    } else {
        key = g_strndup(tok, tok_len);
    }
    ns_doc_index_bucket *bucket = g_hash_table_lookup(map, key);
    if (bucket) {
        if (key != stack) g_free(key);
        ns_doc_index_bucket_add(bucket, node);
    } else {
        bucket = ns_doc_index_bucket_new();
        g_ptr_array_add(bucket->nodes, node);
        gchar *owned = (key == stack) ? g_strndup(tok, tok_len) : key;
        g_hash_table_insert(map, owned, bucket);
    }
}

static void
ns_doc_class_index_remove_token(GHashTable *map, const char *tok, gsize tok_len,
                                ns_node *node)
{
    if (tok_len == 0) return;
    char stack[96];
    gchar *key;
    if (tok_len < sizeof(stack)) {
        memcpy(stack, tok, tok_len);
        stack[tok_len] = '\0';
        key = stack;
    } else {
        key = g_strndup(tok, tok_len);
    }
    ns_doc_index_bucket *bucket = g_hash_table_lookup(map, key);
    if (key != stack) g_free(key);
    if (bucket) ns_doc_index_bucket_remove(bucket, node);
}

void
ns_doc_class_index_register(ns_node *doc, const char *class_attr, ns_node *node)
{
    if (!doc || !ns_node_class_index(doc) || !class_attr || !node) return;
    const char *p = class_attr;
    while (*p) {
        while (*p && ns_clsset_ws(*p)) p++;
        if (!*p) break;
        const char *tok = p;
        while (*p && !ns_clsset_ws(*p)) p++;
        ns_doc_class_index_add_token(ns_node_class_index(doc), tok, (gsize)(p - tok), node);
    }
}

void
ns_doc_class_index_unregister(ns_node *doc, const char *class_attr, ns_node *node)
{
    if (!doc || !ns_node_class_index(doc) || !class_attr || !node) return;
    const char *p = class_attr;
    while (*p) {
        while (*p && ns_clsset_ws(*p)) p++;
        if (!*p) break;
        const char *tok = p;
        while (*p && !ns_clsset_ws(*p)) p++;
        ns_doc_class_index_remove_token(ns_node_class_index(doc), tok, (gsize)(p - tok), node);
    }
}

static void
ns_doc_class_index_add_node(ns_node *doc, ns_node *n)
{
    if (n->kind != NS_NODE_ELEMENT) return;
    const char *cls = ns_element_get_attr(n, "class");
    if (cls && *cls) ns_doc_class_index_register(doc, cls, n);
}

static void
ns_doc_class_index_remove_node(ns_node *doc, ns_node *n)
{
    if (n->kind != NS_NODE_ELEMENT) return;
    const char *cls = ns_element_get_attr(n, "class");
    if (cls && *cls) ns_doc_class_index_unregister(doc, cls, n);
}

void
ns_doc_class_index_build(ns_node *doc)
{
    if (!doc) return;
    if (ns_node_class_index(doc)) {
        g_hash_table_remove_all(ns_node_class_index(doc));
    } else {
        ns_node_extra_get(doc)->class_index = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                 g_free, ns_doc_index_bucket_free);
    }
    g_doc_index_building = TRUE;
    ns_doc_index_walk(doc, doc, TRUE, ns_doc_class_index_add_node);
    g_doc_index_building = FALSE;
}

void
ns_doc_class_index_subtree_added(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_class_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, TRUE, ns_doc_class_index_add_node);
}

void
ns_doc_class_index_subtree_removed(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_class_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, FALSE, ns_doc_class_index_remove_node);
}

GPtrArray *
ns_doc_class_index_lookup(const ns_node *doc, const char *cls)
{
    if (!doc || !ns_node_class_index(doc) || !cls || !*cls) return NULL;
    return ns_doc_index_bucket_nodes(doc,
                                     g_hash_table_lookup(ns_node_class_index(doc), cls));
}

static void
ns_doc_tag_index_add_single(GHashTable *map, const char *tag, ns_node *node)
{
    if (!tag || !*tag) return;
    gboolean is_lower = ns_str_is_ascii_lower(tag);
    ns_doc_index_bucket *bucket = is_lower
        ? g_hash_table_lookup(map, tag)
        : NULL;
    if (!bucket && !is_lower) {
        gchar *probe = g_ascii_strdown(tag, -1);
        bucket = g_hash_table_lookup(map, probe);
        g_free(probe);
    }
    if (bucket) {
        ns_doc_index_bucket_add(bucket, node);
        return;
    }
    bucket = ns_doc_index_bucket_new();
    g_ptr_array_add(bucket->nodes, node);
    g_hash_table_insert(map,
        is_lower ? g_strdup(tag) : g_ascii_strdown(tag, -1), bucket);
}

static void
ns_doc_tag_index_remove_single(GHashTable *map, const char *tag, ns_node *node)
{
    if (!tag || !*tag) return;
    ns_doc_index_bucket *bucket;
    if (ns_str_is_ascii_lower(tag)) {
        bucket = g_hash_table_lookup(map, tag);
    } else {
        gchar *key = g_ascii_strdown(tag, -1);
        bucket = g_hash_table_lookup(map, key);
        g_free(key);
    }
    if (bucket) ns_doc_index_bucket_remove(bucket, node);
}

static void
ns_doc_tag_index_add_node(ns_node *doc, ns_node *n)
{
    if (n->kind == NS_NODE_ELEMENT && n->name)
        ns_doc_tag_index_add_single(ns_node_tag_index(doc), n->name, n);
}

static void
ns_doc_tag_index_remove_node(ns_node *doc, ns_node *n)
{
    if (n->kind == NS_NODE_ELEMENT && n->name)
        ns_doc_tag_index_remove_single(ns_node_tag_index(doc), n->name, n);
}

void
ns_doc_tag_index_build(ns_node *doc)
{
    if (!doc) return;
    if (ns_node_tag_index(doc)) {
        g_hash_table_remove_all(ns_node_tag_index(doc));
    } else {
        ns_node_extra_get(doc)->tag_index = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, ns_doc_index_bucket_free);
    }
    g_doc_index_building = TRUE;
    ns_doc_index_walk(doc, doc, TRUE, ns_doc_tag_index_add_node);
    g_doc_index_building = FALSE;
}

void
ns_doc_tag_index_subtree_added(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_tag_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, TRUE, ns_doc_tag_index_add_node);
}

void
ns_doc_tag_index_subtree_removed(ns_node *doc, ns_node *root)
{
    if (!doc || !ns_node_tag_index(doc) || !root) return;
    ns_doc_index_walk(doc, root, FALSE, ns_doc_tag_index_remove_node);
}

GPtrArray *
ns_doc_tag_index_lookup(const ns_node *doc, const char *tag)
{
    if (!doc || !ns_node_tag_index(doc) || !tag || !*tag) return NULL;
    if (ns_str_is_ascii_lower(tag))
        return ns_doc_index_bucket_nodes(doc,
                                         g_hash_table_lookup(ns_node_tag_index(doc), tag));
    gchar *key = g_ascii_strdown(tag, -1);
    ns_doc_index_bucket *bucket = g_hash_table_lookup(ns_node_tag_index(doc), key);
    g_free(key);
    return ns_doc_index_bucket_nodes(doc, bucket);
}

ns_node *
ns_node_find_by_id(const ns_node *root, const char *id)
{
    if (!root || !id || !*id) return NULL;
    if (ns_node_id_index(root)) {
        if (ns_id_index_complete(root))
            return g_hash_table_lookup(ns_node_id_index(root), id);
        ns_node *hit = g_hash_table_lookup(ns_node_id_index(root), id);
        if (hit) {
            const char *hid = ns_element_get_attr(hit, "id");
            if (hid && strcmp(hid, id) == 0 && ns_node_contains(root, hit))
                return hit;
        }
        if (ns_id_index_walked_unchanged(root)) {
            ns_doc_id_index_build((ns_node *)root);
            return g_hash_table_lookup(ns_node_id_index(root), id);
        }
        ns_node *found = ns_node_find_by_id_depth(root, id, 0);
        ns_id_index_note_walk(root);
        if (found)
            g_hash_table_replace(ns_node_id_index(root), g_strdup(id), found);
        else
            g_hash_table_remove(ns_node_id_index(root), id);
        return found;
    }
    const ns_node *doc = root;
    while (doc && doc->parent && doc->kind != NS_NODE_DOCUMENT &&
           !ns_dom_tree_scope_boundary(doc))
        doc = doc->parent;
    if (doc && doc != root && doc->kind == NS_NODE_DOCUMENT && ns_node_id_index(doc)) {
        ns_node *hit = g_hash_table_lookup(ns_node_id_index(doc), id);
        if (!hit && ns_id_index_complete(doc)) return NULL;
        if (hit) {
            const char *hid = ns_element_get_attr(hit, "id");
            if (hid && strcmp(hid, id) == 0 && ns_node_contains(root, hit))
                return hit;
        }
        ns_node *found = ns_node_find_by_id_depth(root, id, 0);
        if (found)
            g_hash_table_replace(ns_node_id_index(doc), g_strdup(id), found);
        return found;
    }
    return ns_node_find_by_id_depth(root, id, 0);
}

static ns_node *
ns_node_find_anchor_name_depth(const ns_node *root, const char *name, int depth)
{
    if (!root || !name || depth >= NS_DOM_MAX_DEPTH) return NULL;
    if (ns_node_is_tag(root, NS_TAG_A)) {
        const char *n = ns_element_get_attr(root, "name");
        if (n && strcmp(n, name) == 0) return (ns_node *)root;
    }
    if (ns_node_is_html_tag(root, NS_TAG_TEMPLATE)) return NULL;
    for (const ns_node *c = root->first_child; c; c = c->next_sibling) {
        ns_node *m = ns_node_find_anchor_name_depth(c, name, depth + 1);
        if (m) return m;
    }
    return NULL;
}

ns_node *
ns_node_find_fragment_target(const ns_node *root, const char *frag)
{
    if (!root || !frag || !*frag) return NULL;
    ns_node *by_id = ns_node_find_by_id(root, frag);
    if (by_id) return by_id;
    return ns_node_find_anchor_name_depth(root, frag, 0);
}

gboolean
ns_element_hidden_until_found(const ns_node *el)
{
    if (!el || el->kind != NS_NODE_ELEMENT) return FALSE;
    const char *hidden = ns_element_get_attr(el, "hidden");
    return hidden && g_ascii_strcasecmp(hidden, "until-found") == 0;
}

gboolean
ns_details_fragment_needs_open(const ns_node *details, const ns_node *target)
{
    if (!ns_node_is_tag(details, NS_TAG_DETAILS) ||
        !target || target == details ||
        ns_element_get_attr(details, "open"))
        return FALSE;
    const ns_node *child = target;
    int g = 0;
    while (child && child->parent != details && g++ < NS_DOM_MAX_DEPTH) child = child->parent;
    if (!child || child->parent != details) return FALSE;
    const ns_node *summary = NULL;
    for (const ns_node *c = details->first_child; c; c = c->next_sibling) {
        if (ns_node_is_tag(c, NS_TAG_SUMMARY)) {
            summary = c;
            break;
        }
    }
    return !summary || child != summary;
}

static void
collect_descendant_text_skip_script(const ns_node *n, GString *out, int depth)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return;
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        if (c->kind == NS_NODE_TEXT) {
            if (c->text) g_string_append(out, c->text);
        } else if (c->kind == NS_NODE_ELEMENT && c->name &&
                   g_ascii_strcasecmp(c->name, "script") == 0) {
            continue;
        } else {
            collect_descendant_text_skip_script(c, out, depth + 1);
        }
    }
}

static char *
ns_node_collect_descendant_text_skip_script(const ns_node *root)
{
    GString *out = g_string_new(NULL);
    collect_descendant_text_skip_script(root, out, 0);
    return g_string_free(out, FALSE);
}

static char *
ns_strip_and_collapse_ascii_ws(const char *s)
{
    if (!s) return g_strdup("");
    GString *out = g_string_new(NULL);
    gboolean in_ws = TRUE;
    const char *end = s + strlen(s);
    for (const char *p = s; *p; ) {
        gunichar ch = g_utf8_get_char(p);
        const char *next = g_utf8_next_char(p);
        if (next > end) next = end;
        gboolean is_ws = (ch == 0x09 || ch == 0x0A || ch == 0x0C ||
                          ch == 0x0D || ch == 0x20);
        if (is_ws) {
            if (!in_ws) { g_string_append_c(out, ' '); in_ws = TRUE; }
        } else {
            g_string_append_len(out, p, next - p);
            in_ws = FALSE;
        }
        p = next;
    }
    if (out->len > 0 && out->str[out->len - 1] == ' ')
        g_string_truncate(out, out->len - 1);
    return g_string_free(out, FALSE);
}

char *
ns_option_text_dup(const ns_node *option)
{
    if (!option) return g_strdup("");
    g_autofree char *raw = ns_node_collect_descendant_text_skip_script(option);
    return ns_strip_and_collapse_ascii_ws(raw);
}

char *
ns_option_label_dup(const ns_node *option)
{
    if (!option) return g_strdup("");
    const char *lbl = ns_element_get_attr(option, "label");
    if (lbl) return g_strdup(lbl);
    return ns_option_text_dup(option);
}

char *
ns_option_value_dup(const ns_node *option)
{
    if (!option) return g_strdup("");
    const char *v = ns_element_get_attr(option, "value");
    if (v) return g_strdup(v);
    return ns_option_text_dup(option);
}

ns_node *
ns_select_next_option(const ns_node *select, const ns_node *prev)
{
    const ns_node *c;
    if (!prev) {
        c = select->first_child;
    } else if (prev->parent != select) {
        for (const ns_node *o = prev->next_sibling; o; o = o->next_sibling)
            if (ns_node_is_tag(o, NS_TAG_OPTION)) return (ns_node *)o;
        c = prev->parent->next_sibling;
    } else {
        c = prev->next_sibling;
    }
    for (; c; c = c->next_sibling) {
        if (ns_node_is_tag(c, NS_TAG_OPTION)) return (ns_node *)c;
        if (ns_node_is_tag(c, NS_TAG_OPTGROUP))
            for (const ns_node *o = c->first_child; o; o = o->next_sibling)
                if (ns_node_is_tag(o, NS_TAG_OPTION)) return (ns_node *)o;
    }
    return NULL;
}

const ns_node *
ns_select_first_selected_option(const ns_node *select)
{
    if (!select) return NULL;
    gboolean last_wins = !ns_element_get_attr(select, "multiple");
    const ns_node *found = NULL;
    for (const ns_node *o = ns_select_next_option(select, NULL); o;
         o = ns_select_next_option(select, o)) {
        if (!ns_element_get_attr(o, "selected")) continue;
        if (!last_wins) return o;
        found = o;
    }
    return found;
}

ns_node *
ns_option_select(const ns_node *option)
{
    if (!ns_node_is_tag(option, NS_TAG_OPTION)) return NULL;
    ns_node *p = option->parent;
    if (ns_node_is_tag(p, NS_TAG_OPTGROUP)) p = p->parent;
    return ns_node_is_tag(p, NS_TAG_SELECT) ? p : NULL;
}

void
ns_select_remember_defaults(ns_node *select)
{
    if (!ns_node_is_tag(select, NS_TAG_SELECT) ||
        ns_element_get_attr(select, NS_SELECT_CHANGED_ATTR))
        return;
    ns_element_set_attr(select, NS_SELECT_CHANGED_ATTR, "1");
    for (ns_node *o = ns_select_next_option(select, NULL); o;
         o = ns_select_next_option(select, o)) {
        if (ns_element_get_attr(o, "selected"))
            ns_element_set_attr(o, NS_OPTION_DEFAULT_ATTR, "1");
        else
            ns_element_remove_attr(o, NS_OPTION_DEFAULT_ATTR);
    }
}

static void
ns_select_restore_defaults(ns_node *select)
{
    if (!ns_element_get_attr(select, NS_SELECT_CHANGED_ATTR)) return;
    ns_element_remove_attr(select, NS_SELECT_CHANGED_ATTR);
    for (ns_node *o = ns_select_next_option(select, NULL); o;
         o = ns_select_next_option(select, o)) {
        if (ns_element_get_attr(o, NS_OPTION_DEFAULT_ATTR))
            ns_element_set_attr(o, "selected", "");
        else
            ns_element_remove_attr(o, "selected");
        ns_element_remove_attr(o, NS_OPTION_DEFAULT_ATTR);
    }
}

gboolean
ns_option_default_selected(const ns_node *option)
{
    const ns_node *select = ns_option_select(option);
    gboolean changed = select &&
                       ns_element_get_attr(select, NS_SELECT_CHANGED_ATTR);
    return ns_element_get_attr(option, changed ? NS_OPTION_DEFAULT_ATTR
                                               : "selected") != NULL;
}

gboolean
ns_select_picks_first_option(const ns_node *select)
{
    if (ns_element_get_attr(select, "data-nd-noselect")) return FALSE;
    if (ns_element_get_attr(select, "multiple")) return FALSE;
    const char *size = ns_element_get_attr(select, "size");
    if (size) {
        char *end = NULL;
        long v = strtol(size, &end, 10);
        if (end != size && v > 1) return FALSE;
    }
    return TRUE;
}

int
ns_select_listbox_rows(const ns_node *select)
{
    int size = ns_parse_int(ns_element_get_attr(select, "size"), 0, 0, 1000);
    if (size > 0) return size;
    return ns_element_get_attr(select, "multiple") ? 4 : 1;
}

gboolean
ns_select_is_listbox(const ns_node *select)
{
    return ns_node_is_tag(select, NS_TAG_SELECT) &&
           (ns_element_get_attr(select, "multiple") ||
            ns_select_listbox_rows(select) > 1);
}

gboolean
ns_option_in_dropdown(const ns_node *option)
{
    if (!ns_node_is_tag(option, NS_TAG_OPTION)) return FALSE;
    if (ns_node_is_tag(option->parent, NS_TAG_DATALIST)) return TRUE;
    const ns_node *select = ns_option_select(option);
    if (!select || ns_element_get_attr(select, "multiple")) return FALSE;
    const char *size = ns_element_get_attr(select, "size");
    if (!size) return TRUE;
    char *end = NULL;
    long v = strtol(size, &end, 10);
    return end == size || v <= 1;
}

gboolean
ns_option_selectable(const ns_node *option)
{
    if (ns_element_get_attr(option, "disabled")) return FALSE;
    const ns_node *p = option->parent;
    return !ns_node_is_tag(p, NS_TAG_OPTGROUP) ||
           !ns_element_get_attr(p, "disabled");
}

const ns_node *
ns_select_chosen_option(const ns_node *select)
{
    if (!select) return NULL;
    const ns_node *selected = ns_select_first_selected_option(select);
    if (selected) return selected;
    if (!ns_select_picks_first_option(select)) return NULL;
    for (const ns_node *o = ns_select_next_option(select, NULL); o;
         o = ns_select_next_option(select, o))
        if (ns_option_selectable(o)) return o;
    return NULL;
}

const ns_node *
ns_form_owner(const ns_node *control, const ns_node *doc)
{
    if (!control || control->kind != NS_NODE_ELEMENT) return NULL;
    if (!doc) doc = ns_node_root(control);
    const char *form_id = ns_element_get_attr(control, "form");
    if (form_id) {
        if (*form_id) {
            const ns_node *tree_root = control;
            while (tree_root->parent && tree_root->kind != NS_NODE_DOCUMENT &&
                   !(tree_root->kind == NS_NODE_ELEMENT &&
                     ns_element_get_attr(tree_root, "data-nd-shadow-root") != NULL)) {
                tree_root = tree_root->parent;
            }
            ns_node *owner = ns_node_find_by_id(tree_root, form_id);
            if (ns_node_is_tag(owner, NS_TAG_FORM)) return owner;
        }
        return NULL;
    }
    int depth = 0;
    for (const ns_node *p = control->parent; p && depth++ < NS_DOM_MAX_DEPTH; p = p->parent) {
        if (p->kind == NS_NODE_DOCUMENT) break;
        if (p->kind == NS_NODE_ELEMENT &&
            ns_element_get_attr(p, "data-nd-shadow-root") != NULL)
            break;
        if (ns_node_is_tag(p, NS_TAG_FORM)) return p;
    }
    return NULL;
}

static void
ns_form_reset_control(ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT || !n->name) return;
    if (ns_node_is_tag(n, NS_TAG_INPUT) ||
        ns_node_is_tag(n, NS_TAG_TEXTAREA)) {
        const char *type = ns_element_get_attr(n, "type");
        if (type && (g_ascii_strcasecmp(type, "checkbox") == 0 ||
                     g_ascii_strcasecmp(type, "radio") == 0)) {
            ns_element_remove_attr(n, "data-nd-checked");
        }
        ns_element_remove_attr(n, "data-nd-value");
        ns_element_remove_attr(n, "data-nd-vdirty");
        ns_element_remove_attr(n, "data-nd-user-edited");
    } else if (ns_node_is_tag(n, NS_TAG_SELECT)) {
        ns_element_remove_attr(n, "data-nd-noselect");
        ns_select_restore_defaults(n);
    }
}

static void
ns_form_reset_walk(ns_node *form, ns_node *scan, const ns_node *doc, int depth)
{
    if (!form || !scan || depth >= 512) return;
    if (scan->kind == NS_NODE_ELEMENT && scan->name &&
        ns_form_owner(scan, doc) == form)
        ns_form_reset_control(scan);
    for (ns_node *c = scan->first_child; c; c = c->next_sibling)
        ns_form_reset_walk(form, c, doc, depth + 1);
}

void
ns_form_reset_owned_controls(ns_node *form, ns_node *root, const ns_node *doc)
{
    ns_form_reset_walk(form, root ? root : form, doc ? doc : form, 0);
}

gboolean
ns_node_contains(const ns_node *ancestor, const ns_node *node)
{
    for (const ns_node *p = node; p; p = p->parent)
        if (p == ancestor) return TRUE;
    return FALSE;
}

static const ns_node *
ns_fieldset_first_legend(const ns_node *fieldset)
{
    if (!fieldset) return NULL;
    for (const ns_node *c = fieldset->first_child; c; c = c->next_sibling)
        if (ns_node_is_tag(c, NS_TAG_LEGEND)) return c;
    return NULL;
}

gboolean
ns_element_supports_disabled(const ns_node *el)
{
    if (!el || el->kind != NS_NODE_ELEMENT || !el->name) return FALSE;
    return ns_node_is_tag(el, NS_TAG_BUTTON) ||
           ns_node_is_tag(el, NS_TAG_FIELDSET) ||
           ns_node_is_tag(el, NS_TAG_INPUT) ||
           ns_node_is_tag(el, NS_TAG_OPTGROUP) ||
           ns_node_is_tag(el, NS_TAG_OPTION) ||
           ns_node_is_tag(el, NS_TAG_SELECT) ||
           ns_node_is_tag(el, NS_TAG_TEXTAREA);
}

gboolean
ns_element_effectively_disabled(const ns_node *el)
{
    if (!ns_element_supports_disabled(el)) return FALSE;
    if (ns_element_get_attr(el, "disabled")) return TRUE;
    for (const ns_node *p = el->parent; p; p = p->parent) {
        if (ns_node_is_tag(el, NS_TAG_OPTION) &&
            ns_node_is_tag(p, NS_TAG_OPTGROUP) &&
            ns_element_get_attr(p, "disabled"))
            return TRUE;
        if (!ns_node_is_tag(p, NS_TAG_FIELDSET) ||
            !ns_element_get_attr(p, "disabled"))
            continue;
        const ns_node *legend = ns_fieldset_first_legend(p);
        if (legend && ns_node_contains(legend, el)) continue;
        return TRUE;
    }
    return FALSE;
}

static const ns_node *g_active_modal;

void
ns_dom_set_active_modal(const ns_node *modal)
{
    g_active_modal = modal;
}

const ns_node *
ns_dom_active_modal(void)
{
    return g_active_modal;
}

gboolean
ns_element_effectively_inert(const ns_node *el)
{
    if (!el || el->kind != NS_NODE_ELEMENT) return FALSE;
    for (const ns_node *p = el; p; p = p->parent)
        if (p->kind == NS_NODE_ELEMENT && ns_element_get_attr(p, "inert"))
            return TRUE;
    if (g_active_modal && el != g_active_modal &&
        !ns_node_contains(g_active_modal, el))
        return TRUE;
    return FALSE;
}

static void
collect_text(const ns_node *n, GString *out, int depth, gboolean own_document)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return;
    if (own_document && depth > 0 && n->kind == NS_NODE_DOCUMENT) return;
    if (n->kind == NS_NODE_TEXT) {
        if (n->text) g_string_append(out, n->text);
        return;
    }
    if (n->kind == NS_NODE_ELEMENT && n->name &&
        (ns_node_is_tag(n, NS_TAG_STYLE) ||
         ns_node_is_tag(n, NS_TAG_SCRIPT) ||
         ns_node_is_tag(n, NS_TAG_NOSCRIPT) ||
         ns_node_is_tag(n, NS_TAG_TEMPLATE)))
        return;
    for (const ns_node *c = n->first_child; c; c = c->next_sibling)
        collect_text(c, out, depth + 1, own_document);
}

char *
ns_node_collect_text(const ns_node *root)
{
    GString *out = g_string_new(NULL);
    collect_text(root, out, 0, FALSE);
    return g_string_free(out, FALSE);
}

char *
ns_node_collect_own_text(const ns_node *root)
{
    GString *out = g_string_new(NULL);
    collect_text(root, out, 0, TRUE);
    return g_string_free(out, FALSE);
}

static gboolean
ns_node_is_shadow_root_marked(const ns_node *n)
{
    return ns_element_has_shadow_marker(n);
}

gboolean
ns_node_is_embedded_doc(const ns_node *n)
{
    return n && n->kind == NS_NODE_DOCUMENT && n->parent != NULL;
}

static void
collect_all_text(const ns_node *n, GString *out, int depth)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return;
    if (n->kind == NS_NODE_TEXT) {
        if (n->text) g_string_append_len(out, n->text, (gssize)n->text_len);
        return;
    }
    for (const ns_node *c = n->first_child; c; c = c->next_sibling)
        if (!ns_node_is_shadow_root_marked(c) && !ns_node_is_embedded_doc(c))
            collect_all_text(c, out, depth + 1);
}

char *
ns_node_collect_all_text_len(const ns_node *root, size_t *out_len)
{
    if (!root || !root->first_child) {
        if (out_len) *out_len = 0;
        return g_strdup("");
    }
    if (root->first_child == root->last_child && root->first_child->kind == NS_NODE_TEXT) {
        ns_node *fc = root->first_child;
        if (out_len) *out_len = (size_t)fc->text_len;
        return fc->text ? g_memdup2(fc->text, fc->text_len + 1) : g_strdup("");
    }
    GString *out = g_string_new(NULL);
    collect_all_text(root, out, 0);
    if (out_len) *out_len = (size_t)out->len;
    return g_string_free(out, FALSE);
}

#define is_void_tag ns_html_is_void

static gboolean
serialize_pre_like(const char *name)
{
    return name &&
           (g_ascii_strcasecmp(name, "pre") == 0 ||
            g_ascii_strcasecmp(name, "textarea") == 0 ||
            g_ascii_strcasecmp(name, "listing") == 0);
}

static gboolean
serialize_raw_text(const ns_node *node)
{
    if (!node || node->kind != NS_NODE_ELEMENT || !node->name ||
        !ns_html_is_raw_text(node->name))
        return FALSE;
    if (g_ascii_strcasecmp(node->name, "noscript") != 0)
        return TRUE;
    const ns_node *root = ns_node_root(node);
    return !root || !(root->flags & NS_NODE_SCRIPTING_DISABLED);
}

static const ns_node *
ns_serialize_shadow_child(const ns_node *host)
{
    if (!host) return NULL;
    for (const ns_node *c = host->first_child; c; c = c->next_sibling)
        if (c->kind == NS_NODE_ELEMENT &&
            ns_element_get_attr(c, NS_SHADOW_ATTR))
            return c;
    return NULL;
}

static gboolean
ns_shadow_root_included(const ns_node *sr, const ns_html_ser_opts *opts)
{
    if (!opts || !sr) return FALSE;
    for (int i = 0; i < opts->n_roots; i++)
        if (opts->roots[i] == sr) return TRUE;
    return opts->include_serializable &&
           ns_element_get_attr(sr, "data-nd-shadow-serializable") != NULL;
}

static void serialize_node_opts(const ns_node *n, GString *out,
                                gboolean include_self, int depth,
                                const ns_html_ser_opts *opts);

static void
serialize_shadow_template(const ns_node *sr, GString *out, int depth,
                          const ns_html_ser_opts *opts)
{
    const char *mode = ns_element_get_attr(sr, NS_SHADOW_ATTR);
    g_string_append(out, "<template shadowrootmode=\"");
    g_string_append(out, mode ? mode : "open");
    g_string_append_c(out, '"');
    if (ns_element_get_attr(sr, "data-nd-shadow-delegates"))
        g_string_append(out, " shadowrootdelegatesfocus=\"\"");
    if (ns_element_get_attr(sr, "data-nd-shadow-serializable"))
        g_string_append(out, " shadowrootserializable=\"\"");
    if (ns_element_get_attr(sr, "data-nd-shadow-clonable"))
        g_string_append(out, " shadowrootclonable=\"\"");
    g_string_append_c(out, '>');
    for (const ns_node *c = sr->first_child; c; c = c->next_sibling)
        serialize_node_opts(c, out, TRUE, depth + 1, opts);
    g_string_append(out, "</template>");
}

static void
serialize_qualified_name(const ns_node *n, GString *out)
{
    const char *prefix = ns_element_get_attr(n, "data-nd-ns-prefix");
    if (prefix && *prefix) {
        g_string_append(out, prefix);
        g_string_append_c(out, ':');
    }
    g_string_append(out, n->name ? n->name : "");
}

static void
serialize_node_opts(const ns_node *n, GString *out, gboolean include_self,
                    int depth, const ns_html_ser_opts *opts)
{
    if (n && (n->flags & NS_NODE_UA_OVERLAY)) return;
    if (!n || depth >= NS_DOM_MAX_DEPTH) return;
    if (n->kind == NS_NODE_TEXT) {
        ns_html_escape_append(out, n->text, FALSE);
        return;
    }
    if (n->kind == NS_NODE_COMMENT) {
        if (n->flags & NS_NODE_PI) {
            g_string_append(out, "<?");
            g_string_append(out, n->name ? n->name : "");
            g_string_append_c(out, ' ');
            g_string_append(out, n->text ? n->text : "");
            g_string_append_c(out, '>');
            return;
        }
        g_string_append(out, "<!--");
        g_string_append(out, n->text ? n->text : "");
        g_string_append(out, "-->");
        return;
    }
    if (n->kind == NS_NODE_DOCTYPE) {
        g_string_append_printf(out, "<!DOCTYPE %s>", n->name ? n->name : "");
        return;
    }
    gboolean raw_text = serialize_raw_text(n);
    if (n->kind == NS_NODE_ELEMENT && include_self) {
        g_string_append_c(out, '<');
        serialize_qualified_name(n, out);
        for (const ns_attr *a = n->attrs; a; a = a->next) {
            if (ns_attr_name_is_internal(a->name)) continue;
            g_string_append_c(out, ' ');
            g_string_append(out, a->name);
            g_string_append(out, "=\"");
            ns_html_escape_append(out, a->value, TRUE);
            g_string_append_c(out, '"');
        }
        g_string_append_c(out, '>');
        if (is_void_tag(n->name)) return;
        if (serialize_pre_like(n->name) && n->first_child &&
            n->first_child->kind == NS_NODE_TEXT && n->first_child->text &&
            n->first_child->text[0] == '\n')
            g_string_append_c(out, '\n');
    }
    if (ns_node_tpl_content(n))
        for (const ns_node *c = ns_node_tpl_content(n)->first_child; c;
             c = c->next_sibling)
            serialize_node_opts(c, out, TRUE, depth + 1, opts);
    const ns_node *shadow = ns_serialize_shadow_child(n);
    if (shadow && ns_shadow_root_included(shadow, opts))
        serialize_shadow_template(shadow, out, depth, opts);
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        if (c == shadow || ns_node_is_embedded_doc(c))
            continue;
        if (raw_text && c->kind == NS_NODE_TEXT)
            g_string_append(out, c->text ? c->text : "");
        else
            serialize_node_opts(c, out, TRUE, depth + 1, opts);
    }
    if (n->kind == NS_NODE_ELEMENT && include_self) {
        g_string_append(out, "</");
        serialize_qualified_name(n, out);
        g_string_append_c(out, '>');
    }
}

static void
serialize_node(const ns_node *n, GString *out, gboolean include_self, int depth)
{
    serialize_node_opts(n, out, include_self, depth, NULL);
}

char *
ns_node_inner_html(const ns_node *root)
{
    if (root && root->kind == NS_NODE_ELEMENT && is_void_tag(root->name))
        return g_strdup("");
    GString *out = g_string_new(NULL);
    gboolean raw_text = serialize_raw_text(root);
    if (root && ns_node_tpl_content(root))
        root = ns_node_tpl_content(root);
    const ns_node *shadow = ns_serialize_shadow_child(root);
    if (root)
        for (const ns_node *c = root->first_child; c; c = c->next_sibling) {
            if (c == shadow || ns_node_is_embedded_doc(c)) continue;
            if (raw_text && c->kind == NS_NODE_TEXT)
                g_string_append(out, c->text ? c->text : "");
            else
                serialize_node(c, out, TRUE, 0);
        }
    return g_string_free(out, FALSE);
}

char *
ns_node_get_html(const ns_node *root, const ns_html_ser_opts *opts)
{
    if (root && root->kind == NS_NODE_ELEMENT && is_void_tag(root->name))
        return g_strdup("");
    GString *out = g_string_new(NULL);
    gboolean raw_text = serialize_raw_text(root);
    if (root && ns_node_tpl_content(root))
        root = ns_node_tpl_content(root);
    const ns_node *shadow = ns_serialize_shadow_child(root);
    if (shadow && ns_shadow_root_included(shadow, opts))
        serialize_shadow_template(shadow, out, 0, opts);
    if (root)
        for (const ns_node *c = root->first_child; c; c = c->next_sibling) {
            if (c == shadow || ns_node_is_embedded_doc(c)) continue;
            if (raw_text && c->kind == NS_NODE_TEXT)
                g_string_append(out, c->text ? c->text : "");
            else
                serialize_node_opts(c, out, TRUE, 0, opts);
        }
    return g_string_free(out, FALSE);
}

char *
ns_node_outer_html(const ns_node *node)
{
    GString *out = g_string_new(NULL);
    if (node) serialize_node(node, out, TRUE, 0);
    return g_string_free(out, FALSE);
}

#define NS_HTML_NAMESPACE "http://www.w3.org/1999/xhtml"

static const char *
ns_xml_element_ns(const ns_node *n)
{
    if (n->flags & NS_NODE_SVG_NS) return "http://www.w3.org/2000/svg";
    if (n->flags & NS_NODE_FOREIGN_NS) {
        const char *u = ns_element_namespace_uri(n);
        return u ? u : "";
    }
    return NS_HTML_NAMESPACE;
}

static void
ns_xml_escape_append(GString *out, const char *s, gboolean attr)
{
    for (; s && *s; s++) {
        switch (*s) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"':
            if (attr) g_string_append(out, "&quot;");
            else g_string_append_c(out, '"');
            break;
        default:  g_string_append_c(out, *s);
        }
    }
}

static void
xml_serialize_node(const ns_node *n, GString *out, const char *parent_ns,
                   int depth)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return;
    if (n->kind == NS_NODE_TEXT) {
        ns_xml_escape_append(out, n->text, FALSE);
        return;
    }
    if (n->kind == NS_NODE_COMMENT) {
        if (n->flags & NS_NODE_PI) {
            g_string_append(out, "<?");
            g_string_append(out, n->name ? n->name : "");
            if (n->text && *n->text) {
                g_string_append_c(out, ' ');
                g_string_append(out, n->text);
            }
            g_string_append(out, "?>");
            return;
        }
        g_string_append(out, "<!--");
        g_string_append(out, n->text ? n->text : "");
        g_string_append(out, "-->");
        return;
    }
    if (n->kind != NS_NODE_ELEMENT) return;

    const char *ns = ns_xml_element_ns(n);
    const char *prefix = ns_element_get_attr(n, "data-nd-ns-prefix");
    g_string_append_c(out, '<');
    if (prefix && *prefix) {
        g_string_append(out, prefix);
        g_string_append_c(out, ':');
    }
    g_string_append(out, n->name ? n->name : "");
    if (ns && (!parent_ns || strcmp(ns, parent_ns) != 0)) {
        g_string_append(out, prefix && *prefix ? " xmlns:" : " xmlns");
        if (prefix && *prefix) g_string_append(out, prefix);
        g_string_append(out, "=\"");
        ns_xml_escape_append(out, ns, TRUE);
        g_string_append_c(out, '"');
    }
    for (const ns_attr *a = n->attrs; a; a = a->next) {
        if (ns_attr_name_is_internal(a->name)) continue;
        g_string_append_c(out, ' ');
        g_string_append(out, a->name);
        g_string_append(out, "=\"");
        ns_xml_escape_append(out, a->value, TRUE);
        g_string_append_c(out, '"');
    }
    gboolean html = strcmp(ns, NS_HTML_NAMESPACE) == 0;
    const ns_node *kids = ns_node_tpl_content(n) ? ns_node_tpl_content(n)->first_child
                                         : n->first_child;
    if (!kids) {
        if (html && !is_void_tag(n->name)) {
            g_string_append(out, "></");
            if (prefix && *prefix) {
                g_string_append(out, prefix);
                g_string_append_c(out, ':');
            }
            g_string_append(out, n->name ? n->name : "");
            g_string_append_c(out, '>');
        } else {
            g_string_append(out, " />");
        }
        return;
    }
    g_string_append_c(out, '>');
    for (const ns_node *c = kids; c; c = c->next_sibling)
        if (!ns_node_is_embedded_doc(c))
            xml_serialize_node(c, out, ns, depth + 1);
    g_string_append(out, "</");
    if (prefix && *prefix) {
        g_string_append(out, prefix);
        g_string_append_c(out, ':');
    }
    g_string_append(out, n->name ? n->name : "");
    g_string_append_c(out, '>');
}

char *
ns_node_xml_outer_html(const ns_node *node)
{
    GString *out = g_string_new(NULL);
    if (node) xml_serialize_node(node, out, NULL, 0);
    return g_string_free(out, FALSE);
}

static void
ns_dump_text(GString *out, const char *s, gsize max)
{
    if (!s) return;
    gsize len = strlen(s);
    gboolean truncated = (max > 0 && len > max);
    if (truncated) len = max;
    for (gsize i = 0; i < len; i++) {
        guchar c = (guchar)s[i];
        if (c == '\\')      g_string_append(out, "\\\\");
        else if (c == '\n') g_string_append(out, "\\n");
        else if (c == '\r') g_string_append(out, "\\r");
        else if (c == '\t') g_string_append(out, "\\t");
        else if (c < 0x20)  g_string_append_printf(out, "\\x%02x", c);
        else                g_string_append_c(out, (char)c);
    }
    if (truncated)
        g_string_append(out, "…");
}

static void
ns_dump_node(GString *out, const ns_node *n, int depth)
{
    if (depth >= NS_DOM_MAX_DEPTH) return;
    for (int i = 0; i < depth; i++)
        g_string_append(out, "  ");

    switch (n->kind) {
    case NS_NODE_DOCUMENT:
        g_string_append(out, "#document\n");
        break;
    case NS_NODE_DOCTYPE:
        g_string_append_printf(out, "<!DOCTYPE %s>\n", n->name ? n->name : "");
        break;
    case NS_NODE_ELEMENT:
        g_string_append_printf(out, "<%s", n->name ? n->name : "?");
        for (const ns_attr *a = n->attrs; a; a = a->next) {
            g_string_append_printf(out, " %s=\"", a->name);
            ns_dump_text(out, a->value, 0);
            g_string_append_c(out, '"');
        }
        g_string_append(out, ">\n");
        break;
    case NS_NODE_TEXT:
        g_string_append(out, "\"");
        ns_dump_text(out, n->text, 120);
        g_string_append(out, "\"\n");
        break;
    case NS_NODE_COMMENT:
        if (n->flags & NS_NODE_PI) {
            g_string_append_printf(out, "<?%s ", n->name ? n->name : "");
            ns_dump_text(out, n->text, 120);
            g_string_append(out, "?>\n");
            break;
        }
        g_string_append(out, "<!--");
        ns_dump_text(out, n->text, 120);
        g_string_append(out, "-->\n");
        break;
    }

    for (const ns_node *c = n->first_child; c; c = c->next_sibling)
        ns_dump_node(out, c, depth + 1);
}

GString *
ns_node_dump(const ns_node *node)
{
    GString *out = g_string_new(NULL);
    if (node)
        ns_dump_node(out, node, 0);
    return out;
}

static int
ns_map_parse_coords(const char *s, double *out, int max)
{
    int n = 0;
    const char *p = s;
    while (p && *p && n < max) {
        while (*p == ',' || *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
            p++;
        if (!*p) break;
        char *e = NULL;
        double v = g_ascii_strtod(p, &e);
        if (e == p) break;
        out[n++] = v;
        p = e;
    }
    return n;
}

static gboolean
ns_map_point_in_poly(const double *pts, int npairs, double x, double y)
{
    gboolean in = FALSE;
    for (int i = 0, j = npairs - 1; i < npairs; j = i++) {
        double xi = pts[2 * i], yi = pts[2 * i + 1];
        double xj = pts[2 * j], yj = pts[2 * j + 1];
        if (((yi > y) != (yj > y)) &&
            (x < (xj - xi) * (y - yi) / (yj - yi) + xi))
            in = !in;
    }
    return in;
}

#define NS_MAP_COORDS_MAX 65536

static gboolean
ns_area_hit(const char *shape, const char *coords, double lx, double ly,
            double iw, double ih)
{
    gboolean is_circle = shape && g_ascii_strncasecmp(shape, "circ", 4) == 0;
    gboolean is_poly   = shape && g_ascii_strncasecmp(shape, "poly", 4) == 0;
    gboolean is_default = shape && g_ascii_strcasecmp(shape, "default") == 0;
    if (is_default)
        return lx >= 0 && ly >= 0 && lx <= iw && ly <= ih;
    int max = coords ? (int)MIN(strlen(coords) / 2 + 1, NS_MAP_COORDS_MAX) : 1;
    g_autofree double *c = g_new0(double, max);
    int n = coords ? ns_map_parse_coords(coords, c, max) : 0;
    if (is_circle) {
        if (n < 3) return FALSE;
        double dx = lx - c[0], dy = ly - c[1];
        return dx * dx + dy * dy <= c[2] * c[2];
    }
    if (is_poly) {
        if (n < 6) return FALSE;
        return ns_map_point_in_poly(c, n / 2, lx, ly);
    }
    if (n < 4) return FALSE;
    double x1 = MIN(c[0], c[2]), x2 = MAX(c[0], c[2]);
    double y1 = MIN(c[1], c[3]), y2 = MAX(c[1], c[3]);
    return lx >= x1 && lx <= x2 && ly >= y1 && ly <= y2;
}

static const ns_node *
ns_find_map(const ns_node *n, const char *name, int depth)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return NULL;
    if (ns_node_is_tag(n, NS_TAG_MAP)) {
        const char *mn = ns_element_get_attr(n, "name");
        const char *mid = ns_element_get_attr(n, "id");
        if ((mn && strcmp(mn, name) == 0) || (mid && strcmp(mid, name) == 0))
            return n;
    }
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        const ns_node *r = ns_find_map(c, name, depth + 1);
        if (r) return r;
    }
    return NULL;
}

static const ns_node *
ns_map_first_area(const ns_node *n, double lx, double ly, double iw, double ih,
                  int depth)
{
    if (!n || depth >= NS_DOM_MAX_DEPTH) return NULL;
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        if (ns_node_is_tag(c, NS_TAG_AREA) &&
            ns_area_hit(ns_element_get_attr(c, "shape"),
                        ns_element_get_attr(c, "coords"), lx, ly, iw, ih))
            return c;
        const ns_node *r = ns_map_first_area(c, lx, ly, iw, ih, depth + 1);
        if (r) return r;
    }
    return NULL;
}

char *
ns_image_map_resolve(const ns_node *doc, const char *usemap,
                     double lx, double ly, double iw, double ih,
                     const char **out_target)
{
    if (out_target) *out_target = NULL;
    if (!doc || !usemap || lx < 0 || ly < 0) return NULL;
    const char *name = usemap[0] == '#' ? usemap + 1 : usemap;
    if (!*name) return NULL;
    const ns_node *map = ns_find_map(doc, name, 0);
    if (!map) return NULL;
    const ns_node *area = ns_map_first_area(map, lx, ly, iw, ih, 0);
    if (!area) return NULL;
    const char *href = ns_element_get_attr(area, "href");
    if (!href || !*href) return NULL;
    if (out_target) *out_target = ns_element_get_attr(area, "target");
    return g_strdup(href);
}
