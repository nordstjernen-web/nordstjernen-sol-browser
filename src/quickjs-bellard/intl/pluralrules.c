/*
 * QuickJS Intl.PluralRules implementation
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "../quickjs.h"
#include "../cutils.h"
#include "intl_private.h"
#include "plural-data.h"

static JSClassID js_pluralrules_class_id;

enum {
    PR_TYPE_CARDINAL = 0,
    PR_TYPE_ORDINAL,
};
static const char *pr_type_names[] = {"cardinal", "ordinal"};

enum {
    PR_NOTATION_STANDARD = 0,
    PR_NOTATION_SCIENTIFIC,
    PR_NOTATION_ENGINEERING,
    PR_NOTATION_COMPACT,
};
static const char *pr_notation_names[] = {"standard", "scientific", "engineering", "compact"};

enum {
    PR_COMPACT_SHORT = 0,
    PR_COMPACT_LONG,
};
static const char *pr_compactdisplay_names[] = {"short", "long"};

static const char *pr_roundingmode_names[] = {"ceil", "floor", "expand", "trunc", "halfCeil", "halfFloor", "halfExpand", "halfTrunc", "halfEven"};
static const char *pr_roundingpriority_names[] = {"auto", "morePrecision", "lessPrecision"};
static const char *pr_trailingzero_names[] = {"auto", "stripIfInteger"};

#define PR_ROUNDINGMODE_HALFEXPAND 6
#define PR_DIGITS_MODULUS UINT64_C(1000000000000000000)

typedef struct {
    char *locale;
    int type;
    int notation;
    int compactDisplay;
    const PluralRuleSet *rules;
    JSValue formatter;
} JSPluralRulesData;

typedef struct {
    uint64_t low;
    BOOL overflow;
} PluralDigits;

typedef struct {
    PluralDigits i, f, t;
    int v, w, e;
} PluralOperands;

static void js_pluralrules_finalizer(JSRuntime *rt, JSValue val)
{
    JSPluralRulesData *s = JS_GetOpaque(val, js_pluralrules_class_id);
    if (s) {
        JS_FreeValueRT(rt, s->formatter);
        js_free_rt(rt, s->locale);
        js_free_rt(rt, s);
    }
}

static void js_pluralrules_mark(JSRuntime *rt, JSValueConst val,
                                JS_MarkFunc *mark_func)
{
    JSPluralRulesData *s = JS_GetOpaque(val, js_pluralrules_class_id);
    if (s)
        JS_MarkValue(rt, s->formatter, mark_func);
}

static JSClassDef js_pluralrules_class = {
    "PluralRules",
    .finalizer = js_pluralrules_finalizer,
    .gc_mark = js_pluralrules_mark,
};

const char *plural_category_names[PLURAL_COUNT] = {
    "zero", "one", "two", "few", "many", "other"
};

static BOOL plural_list_contains(const char *list, const char *name, size_t len)
{
    while (*list) {
        size_t n = strcspn(list, " ");
        if (n == len && !memcmp(list, name, len))
            return TRUE;
        list += n;
        list += strspn(list, " ");
    }
    return FALSE;
}

static size_t plural_parent_locale_length(const char *locale, size_t len)
{
    while (len > 0 && locale[len - 1] != '-')
        len--;
    return len > 0 ? len - 1 : 0;
}

static const PluralRuleSet *plural_lookup_rules(const PluralRuleSet *sets, size_t count,
                                                const char *locale)
{
    size_t len, i;

    for (len = strlen(locale); len > 0; len = plural_parent_locale_length(locale, len)) {
        for (i = 0; i < count; i++) {
            if (plural_list_contains(sets[i].locales, locale, len))
                return &sets[i];
        }
    }
    return NULL;
}

static const PluralRuleSet *plural_find_rules(const char *locale, int type)
{
    const PluralRuleSet *cardinal =
        plural_lookup_rules(plural_cardinal_rules, countof(plural_cardinal_rules), locale);

    if (!cardinal) {
        locale = "en";
        cardinal = plural_lookup_rules(plural_cardinal_rules, countof(plural_cardinal_rules),
                                       locale);
    }
    if (type == PR_TYPE_ORDINAL)
        return plural_lookup_rules(plural_ordinal_rules, countof(plural_ordinal_rules), locale);
    return cardinal;
}

static int plural_find_range(const char *locale, int start, int end)
{
    static const char letters[] = "zotfmx";
    size_t len, i;

    for (len = strlen(locale); len > 0; len = plural_parent_locale_length(locale, len)) {
        for (i = 0; i < countof(plural_range_rules); i++) {
            const char *p = plural_range_rules[i].triples;
            if (!plural_list_contains(plural_range_rules[i].locales, locale, len))
                continue;
            for (; *p; p += 3, p += strspn(p, " ")) {
                if (p[0] == letters[start] && p[1] == letters[end])
                    return (int)(strchr(letters, p[2]) - letters);
            }
            return PLURAL_OTHER;
        }
    }
    return PLURAL_OTHER;
}

static uint64_t plural_parse_number(const char **pp)
{
    uint64_t n = 0;
    while (**pp >= '0' && **pp <= '9')
        n = n * 10 + (uint64_t)(*(*pp)++ - '0');
    return n;
}

static BOOL plural_match_relation(const char **pp, const PluralOperands *o)
{
    const char *p = *pp;
    char operand = *p++;
    PluralDigits d = { 0, FALSE };
    BOOL integral = TRUE, negate, found = FALSE;

    switch (operand) {
    case 'n':
        d = o->i;
        integral = o->t.low == 0 && !o->t.overflow;
        break;
    case 'i': d = o->i; break;
    case 'f': d = o->f; break;
    case 't': d = o->t; break;
    case 'v': d.low = o->v; break;
    case 'w': d.low = o->w; break;
    case 'e': d.low = o->e; break;
    }
    if (*p == '%') {
        p++;
        d.low %= plural_parse_number(&p);
        d.overflow = FALSE;
    }
    negate = *p == '!';
    p += negate ? 2 : 1;
    for (;;) {
        uint64_t lo = plural_parse_number(&p);
        uint64_t hi = lo;
        if (*p == '.') {
            p += 2;
            hi = plural_parse_number(&p);
        }
        if (integral && !d.overflow && d.low >= lo && d.low <= hi)
            found = TRUE;
        if (*p != ',')
            break;
        p++;
    }
    *pp = p;
    return found != negate;
}

static BOOL plural_match_rule(const char *rule, const PluralOperands *o)
{
    const char *p = rule;
    for (;;) {
        BOOL match = TRUE;
        for (;;) {
            if (!plural_match_relation(&p, o))
                match = FALSE;
            if (*p != '&')
                break;
            p++;
        }
        if (match)
            return TRUE;
        if (*p != '|')
            return FALSE;
        p++;
    }
}

static void plural_push_digit(PluralDigits *d, int digit)
{
    if (d->low >= PR_DIGITS_MODULUS / 10)
        d->overflow = TRUE;
    d->low = (d->low * 10 + (uint64_t)digit) % PR_DIGITS_MODULUS;
}

static int plural_parse_exponent(const char *suffix)
{
    switch (*suffix) {
    case 'K': return 3;
    case 'M': return 6;
    case 'B': return 9;
    case 'T': return 12;
    case 'E': return atoi(suffix + 1);
    }
    return 0;
}

static BOOL plural_parse_operands(PluralOperands *o, const char *str)
{
    size_t len = strcspn(str, "KMBTE");
    int exponent = plural_parse_exponent(str + len);
    int int_digits = 0, seen = 0;
    BOOL has_point = FALSE;
    size_t i;

    memset(o, 0, sizeof(*o));
    for (i = 0; i < len; i++) {
        if (str[i] == '.')
            has_point = TRUE;
        else if (str[i] >= '0' && str[i] <= '9')
            int_digits += !has_point;
        else if (str[i] != ',' && str[i] != '-')
            return FALSE;
    }
    if (int_digits == 0)
        return FALSE;

    int_digits += exponent;
    o->v = max_int(-int_digits, 0);
    for (i = 0; i < len; i++) {
        int digit = str[i] - '0';
        if (digit < 0 || digit > 9)
            continue;
        if (seen++ < int_digits) {
            plural_push_digit(&o->i, digit);
            continue;
        }
        o->v++;
        plural_push_digit(&o->f, digit);
        if (digit) {
            o->t = o->f;
            o->w = o->v;
        }
    }
    for (; seen < int_digits; seen++)
        plural_push_digit(&o->i, 0);
    o->e = max_int(exponent, 0);
    return TRUE;
}

static int plural_category(const JSPluralRulesData *s, const char *formatted)
{
    PluralOperands o;
    int i;

    if (s->rules && plural_parse_operands(&o, formatted)) {
        for (i = 0; i < PLURAL_OTHER; i++) {
            if (s->rules->rules[i] && plural_match_rule(s->rules->rules[i], &o))
                return i;
        }
    }
    return PLURAL_OTHER;
}

static JSValue js_pluralrules_get_categories(JSContext *ctx, const JSPluralRulesData *s)
{
    JSValue arr = JS_NewArray(ctx);
    uint32_t idx = 0;
    int i;

    if (JS_IsException(arr))
        return arr;
    for (i = 0; i < PLURAL_COUNT; i++) {
        JSValue val;
        if (i != PLURAL_OTHER && (!s->rules || !s->rules->rules[i]))
            continue;
        val = JS_NewString(ctx, plural_category_names[i]);
        if (JS_IsException(val) ||
            JS_DefinePropertyValueUint32(ctx, arr, idx++, val, JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, arr);
            return JS_EXCEPTION;
        }
    }
    return arr;
}

static int js_add_prop_str(JSContext *ctx, JSValue obj, const char *name, const char *val)
{
    JSValue v = JS_NewString(ctx, val);
    if (JS_IsException(v))
        return -1;
    return JS_DefinePropertyValueStr(ctx, obj, name, v, JS_PROP_C_W_E);
}

static int js_pluralrules_copy_number_option(JSContext *ctx, JSValue digits, JSValueConst options,
                                             const char *name, int min, int max)
{
    int v;
    int ret = js_intl_get_number_option(ctx, options, name, &v, min, max);
    if (ret > 0)
        ret = JS_DefinePropertyValueStr(ctx, digits, name, JS_NewInt32(ctx, v), JS_PROP_C_W_E);
    return ret;
}

static int js_pluralrules_copy_string_option(JSContext *ctx, JSValue digits, JSValueConst options,
                                             const char *name, const char **names, int count, int def)
{
    int idx = js_intl_get_string_option(ctx, options, name, names, count, def);
    if (idx < 0)
        return -1;
    return js_add_prop_str(ctx, digits, name, names[idx]);
}

static JSValue js_pluralrules_new_formatter(JSContext *ctx, JSValueConst options, int notation)
{
    static const struct {
        const char *name;
        int min, max;
    } number_options[] = {
        { "minimumIntegerDigits", 1, 21 },
        { "minimumFractionDigits", 0, 100 },
        { "maximumFractionDigits", 0, 100 },
        { "minimumSignificantDigits", 1, 21 },
        { "maximumSignificantDigits", 1, 21 },
        { "roundingIncrement", 1, 5000 },
    };
    JSValue args[2], ctor, ret = JS_EXCEPTION;
    size_t i;

    args[0] = JS_NewString(ctx, "en");
    args[1] = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(args[0]) || JS_IsException(args[1]) ||
        js_add_prop_str(ctx, args[1], "notation", pr_notation_names[notation]) < 0 ||
        JS_DefinePropertyValueStr(ctx, args[1], "useGrouping", JS_FALSE, JS_PROP_C_W_E) < 0)
        goto done;
    for (i = 0; i < countof(number_options); i++) {
        if (js_pluralrules_copy_number_option(ctx, args[1], options, number_options[i].name,
                                              number_options[i].min, number_options[i].max) < 0)
            goto done;
    }
    if (js_pluralrules_copy_string_option(ctx, args[1], options, "roundingMode",
                                          pr_roundingmode_names, countof(pr_roundingmode_names),
                                          PR_ROUNDINGMODE_HALFEXPAND) < 0 ||
        js_pluralrules_copy_string_option(ctx, args[1], options, "roundingPriority",
                                          pr_roundingpriority_names,
                                          countof(pr_roundingpriority_names), 0) < 0 ||
        js_pluralrules_copy_string_option(ctx, args[1], options, "trailingZeroDisplay",
                                          pr_trailingzero_names,
                                          countof(pr_trailingzero_names), 0) < 0)
        goto done;
    ctor = JS_GetContextValue(ctx, JS_INTL_CTOR_NUMBERFORMAT);
    ret = JS_CallConstructor(ctx, ctor, 2, args);
    JS_FreeValue(ctx, ctor);
done:
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    return ret;
}

static JSValue js_pluralrules_constructor(JSContext *ctx,
                                           JSValueConst new_target,
                                           int argc, JSValueConst *argv)
{
    JSPluralRulesData *s;
    JSValue obj;
    JSValue options = JS_UNDEFINED;
    int idx;

    s = js_mallocz(ctx, sizeof(*s));
    if (!s)
        return JS_EXCEPTION;
    s->formatter = JS_UNDEFINED;

    s->locale = js_intl_extract_locale(ctx, argc, argv);
    if (!s->locale)
        goto fail;

    if (argc > 1 && !JS_IsUndefined(argv[1]))
        options = JS_ToObject(ctx, argv[1]);
    else
        options = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(options))
        goto fail;

    if (js_intl_get_string_option(ctx, options, "localeMatcher",
                                  intl_localeMatcher_names,
                                  countof(intl_localeMatcher_names),
                                  INTL_LOCALEMATCHER_BESTFIT) < 0)
        goto fail;

    idx = js_intl_get_string_option(ctx, options, "type", pr_type_names,
                                    countof(pr_type_names), PR_TYPE_CARDINAL);
    if (idx < 0)
        goto fail;
    s->type = idx;

    idx = js_intl_get_string_option(ctx, options, "notation", pr_notation_names,
                                    countof(pr_notation_names), PR_NOTATION_STANDARD);
    if (idx < 0)
        goto fail;
    s->notation = idx;

    idx = js_intl_get_string_option(ctx, options, "compactDisplay",
                                    pr_compactdisplay_names,
                                    countof(pr_compactdisplay_names), PR_COMPACT_SHORT);
    if (idx < 0)
        goto fail;
    s->compactDisplay = idx;

    s->formatter = js_pluralrules_new_formatter(ctx, options, s->notation);
    if (JS_IsException(s->formatter))
        goto fail;
    s->rules = plural_find_rules(s->locale, s->type);

    obj = JS_CreateFromConstructor(ctx, new_target, js_pluralrules_class_id);
    if (JS_IsException(obj))
        goto fail;
    JS_FreeValue(ctx, options);
    JS_SetOpaque(obj, s);
    return obj;
 fail:
    JS_FreeValue(ctx, options);
    JS_FreeValue(ctx, s->formatter);
    js_free(ctx, s->locale);
    js_free(ctx, s);
    return JS_EXCEPTION;
}

static const char *js_pluralrules_format(JSContext *ctx, JSPluralRulesData *s, double n)
{
    const char *str;
    JSValue val = js_numberformat_format_value(ctx, s->formatter, n);
    if (JS_IsException(val))
        return NULL;
    str = JS_ToCString(ctx, val);
    JS_FreeValue(ctx, val);
    return str;
}

static JSValue js_pluralrules_select(JSContext *ctx, JSValueConst this_val,
                                      int argc, JSValueConst *argv)
{
    JSPluralRulesData *s = JS_GetOpaque2(ctx, this_val, js_pluralrules_class_id);
    const char *str;
    int category = PLURAL_OTHER;
    double n;

    if (!s)
        return JS_EXCEPTION;
    if (JS_ToFloat64(ctx, &n, argv[0]) < 0)
        return JS_EXCEPTION;
    if (isfinite(n)) {
        str = js_pluralrules_format(ctx, s, n);
        if (!str)
            return JS_EXCEPTION;
        category = plural_category(s, str);
        JS_FreeCString(ctx, str);
    }
    return JS_NewString(ctx, plural_category_names[category]);
}

static JSValue js_pluralrules_selectRange(JSContext *ctx, JSValueConst this_val,
                                           int argc, JSValueConst *argv)
{
    JSPluralRulesData *s = JS_GetOpaque2(ctx, this_val, js_pluralrules_class_id);
    const char *start_str, *end_str;
    double start, end;
    int category;

    if (!s)
        return JS_EXCEPTION;
    if (JS_IsUndefined(argv[0]) || JS_IsUndefined(argv[1]))
        return JS_ThrowTypeError(ctx, "selectRange requires two arguments");
    if (JS_ToFloat64(ctx, &start, argv[0]) < 0 ||
        JS_ToFloat64(ctx, &end, argv[1]) < 0)
        return JS_EXCEPTION;
    if (isnan(start) || isnan(end))
        return JS_ThrowRangeError(ctx, "selectRange argument is NaN");

    start_str = js_pluralrules_format(ctx, s, start);
    if (!start_str)
        return JS_EXCEPTION;
    end_str = js_pluralrules_format(ctx, s, end);
    if (!end_str) {
        JS_FreeCString(ctx, start_str);
        return JS_EXCEPTION;
    }
    category = plural_category(s, start_str);
    if (strcmp(start_str, end_str))
        category = plural_find_range(s->locale, category, plural_category(s, end_str));
    JS_FreeCString(ctx, start_str);
    JS_FreeCString(ctx, end_str);
    return JS_NewString(ctx, plural_category_names[category]);
}

static int js_pluralrules_copy_resolved(JSContext *ctx, JSValue obj, JSValueConst resolved,
                                        const char *name)
{
    JSPropertyDescriptor desc;
    JSAtom atom = JS_NewAtom(ctx, name);
    int ret;

    if (atom == JS_ATOM_NULL)
        return -1;
    ret = JS_GetOwnProperty(ctx, &desc, resolved, atom);
    if (ret > 0) {
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
        ret = JS_DefinePropertyValue(ctx, obj, atom, desc.value, JS_PROP_C_W_E);
    }
    JS_FreeAtom(ctx, atom);
    return ret;
}

static JSValue js_pluralrules_resolvedOptions(JSContext *ctx, JSValueConst this_val,
                                               int argc, JSValueConst *argv)
{
    static const char *digit_names[] = {
        "minimumIntegerDigits", "minimumFractionDigits", "maximumFractionDigits",
        "minimumSignificantDigits", "maximumSignificantDigits",
    };
    static const char *rounding_names[] = {
        "roundingIncrement", "roundingMode", "roundingPriority", "trailingZeroDisplay",
    };
    JSPluralRulesData *s = JS_GetOpaque2(ctx, this_val, js_pluralrules_class_id);
    JSValue obj, resolved, categories;
    size_t i;

    if (!s)
        return JS_EXCEPTION;
    resolved = js_numberformat_resolvedOptions(ctx, s->formatter, 0, NULL);
    if (JS_IsException(resolved))
        return JS_EXCEPTION;
    obj = JS_NewObject(ctx);
    if (JS_IsException(obj))
        goto fail;

    if (js_add_prop_str(ctx, obj, "locale", s->locale) < 0 ||
        js_add_prop_str(ctx, obj, "type", pr_type_names[s->type]) < 0 ||
        js_add_prop_str(ctx, obj, "notation", pr_notation_names[s->notation]) < 0)
        goto fail;
    if (s->notation == PR_NOTATION_COMPACT &&
        js_add_prop_str(ctx, obj, "compactDisplay", pr_compactdisplay_names[s->compactDisplay]) < 0)
        goto fail;
    for (i = 0; i < countof(digit_names); i++) {
        if (js_pluralrules_copy_resolved(ctx, obj, resolved, digit_names[i]) < 0)
            goto fail;
    }
    categories = js_pluralrules_get_categories(ctx, s);
    if (JS_IsException(categories) ||
        JS_DefinePropertyValueStr(ctx, obj, "pluralCategories", categories, JS_PROP_C_W_E) < 0)
        goto fail;
    for (i = 0; i < countof(rounding_names); i++) {
        if (js_pluralrules_copy_resolved(ctx, obj, resolved, rounding_names[i]) < 0)
            goto fail;
    }
    JS_FreeValue(ctx, resolved);
    return obj;
fail:
    JS_FreeValue(ctx, resolved);
    JS_FreeValue(ctx, obj);
    return JS_EXCEPTION;
}

static JSValue js_pluralrules_supportedLocalesOf(JSContext *ctx, JSValueConst this_val,
                                                    int argc, JSValueConst *argv)
{
    return js_intl_supportedLocalesOf(ctx, this_val, argc, argv);
}

static const JSCFunctionListEntry js_pluralrules_proto_funcs[] = {
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "Intl.PluralRules", JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF("select", 1, js_pluralrules_select),
    JS_CFUNC_DEF("selectRange", 2, js_pluralrules_selectRange),
    JS_CFUNC_DEF("resolvedOptions", 0, js_pluralrules_resolvedOptions),
};

static const JSCFunctionListEntry js_pluralrules_static_funcs[] = {
    JS_CFUNC_DEF("supportedLocalesOf", 1, js_pluralrules_supportedLocalesOf),
};

int js_add_pluralrules(JSContext *ctx, JSValue intl_obj)
{
    JS_NewClassID(&js_pluralrules_class_id);
    JS_NewClass(JS_GetRuntime(ctx), js_pluralrules_class_id, &js_pluralrules_class);

    if (JS_IsException(js_intl_new_constructor(ctx, intl_obj,
                                                -1,
                                                js_pluralrules_class_id, "PluralRules",
                                                (JSCFunction *)js_pluralrules_constructor, 0,
                                                JS_CFUNC_constructor, 0,
                                                js_pluralrules_static_funcs, countof(js_pluralrules_static_funcs),
                                                js_pluralrules_proto_funcs, countof(js_pluralrules_proto_funcs))))
        return -1;

    return 0;
}
