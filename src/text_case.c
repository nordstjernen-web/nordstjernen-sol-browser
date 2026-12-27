/* Nordstjernen: text-transform case mapping by language. */

#include "text_case.h"

#include <string.h>

typedef enum case_language {
    CASE_ANY,
    CASE_TURKIC,
    CASE_GREEK,
    CASE_DUTCH,
} case_language;

#define ACUTE 0x0301
#define DIAERESIS 0x0308
#define IOTA_BELOW 0x0345

static gboolean
names_other_script(const char *language)
{
    const char *subtag = strchr(language, '-');
    if (!subtag || strcspn(subtag + 1, "-") != 4 ||
        g_ascii_isdigit(subtag[1]))
        return FALSE;
    return g_ascii_strncasecmp(subtag + 1, "Latn", 4) != 0 &&
           g_ascii_strncasecmp(subtag + 1, "Grek", 4) != 0;
}

static case_language
case_language_of(const char *language)
{
    static const struct { char tag[3]; case_language language; } known[] = {
        { "tr", CASE_TURKIC }, { "az", CASE_TURKIC },
        { "el", CASE_GREEK },  { "nl", CASE_DUTCH },
    };
    if (!language || strlen(language) < 2 ||
        (language[2] != '\0' && language[2] != '-' && language[2] != '_') ||
        names_other_script(language))
        return CASE_ANY;
    for (gsize i = 0; i < G_N_ELEMENTS(known); i++)
        if (g_ascii_strncasecmp(language, known[i].tag, 2) == 0)
            return known[i].language;
    return CASE_ANY;
}

static void
append_mapped(GString *out, const char *text, const char *end, gboolean upper)
{
    if (end <= text) return;
    gssize len = (gssize)(end - text);
    char *mapped = upper ? g_utf8_strup(text, len) : g_utf8_strdown(text, len);
    g_string_append(out, mapped);
    g_free(mapped);
}

static void
append_upper(GString *out, const char *text, const char *end,
             case_language language)
{
    const char *run = text;
    for (const char *p = text; p < end; p++) {
        if (*p != 'i') continue;
        append_mapped(out, run, p, TRUE);
        g_string_append(out, language == CASE_TURKIC ? "\u0130" : "I");
        run = p + 1;
    }
    append_mapped(out, run, end, TRUE);
}

static void
append_lower(GString *out, const char *text, case_language language)
{
    static const char dotted[] = "\u0130", dot[] = "\u0307";
    const gsize dotted_len = sizeof dotted - 1, dot_len = sizeof dot - 1;
    gboolean turkic = language == CASE_TURKIC;
    const char *run = text;
    const char *p = text;
    while (*p) {
        gboolean has_dot = strncmp(p, dotted, dotted_len) == 0;
        if (*p != 'I' && !has_dot) {
            p++;
            continue;
        }
        append_mapped(out, run, p, FALSE);
        p += has_dot ? dotted_len : 1;
        if (has_dot) {
            g_string_append(out, turkic ? "i" : "i\u0307");
        } else if (turkic && strncmp(p, dot, dot_len) == 0) {
            g_string_append_c(out, 'i');
            p += dot_len;
        } else {
            g_string_append(out, turkic ? "\u0131" : "i");
        }
        run = p;
    }
    append_mapped(out, run, p, FALSE);
}

static gboolean
is_greek_letter(gunichar c)
{
    return ((c >= 0x0370 && c <= 0x03ff) || (c >= 0x1f00 && c <= 0x1fff)) &&
           g_unichar_isalpha(c);
}

typedef struct greek_letter {
    gunichar base;
    gboolean accent, diaeresis, iota;
} greek_letter;

static gboolean
greek_take_mark(greek_letter *letter, gunichar mark)
{
    switch (mark) {
    case 0x0300: case ACUTE: case 0x0342:
        letter->accent = TRUE;
        return TRUE;
    case 0x0304: case 0x0306: case 0x0313: case 0x0314:
        return TRUE;
    case DIAERESIS:
        letter->diaeresis = TRUE;
        return TRUE;
    case IOTA_BELOW:
        letter->iota = TRUE;
        return TRUE;
    default:
        return FALSE;
    }
}

static const char *
greek_letter_read(const char *p, greek_letter *letter)
{
    gunichar c = g_utf8_get_char(p);
    gunichar parts[G_UNICHAR_MAX_DECOMPOSITION_LENGTH];
    gsize n = g_unichar_fully_decompose(c, FALSE, parts,
                                        G_N_ELEMENTS(parts));
    if (n > G_N_ELEMENTS(parts)) n = G_N_ELEMENTS(parts);
    *letter = (greek_letter){ .base = g_unichar_toupper(n > 0 ? parts[0] : c) };
    for (gsize i = 1; i < n; i++) greek_take_mark(letter, parts[i]);
    p = g_utf8_next_char(p);
    while (*p && greek_take_mark(letter, g_utf8_get_char(p)))
        p = g_utf8_next_char(p);
    return p;
}

static void
append_greek_upper(GString *out, const char *text)
{
    enum { ALPHA = 0x391, EPSILON = 0x395, ETA = 0x397, IOTA = 0x399,
           OMICRON = 0x39f, UPSILON = 0x3a5, OMEGA = 0x3a9,
           ETA_ACUTE = 0x389 };
    gboolean after_accent = FALSE, after_letter = FALSE;
    const char *run = text;
    const char *p = text;
    while (*p) {
        gunichar c = g_utf8_get_char(p);
        if (!is_greek_letter(c)) {
            after_accent = FALSE;
            after_letter = g_unichar_isalpha(c);
            p = g_utf8_next_char(p);
            continue;
        }
        append_upper(out, run, p, CASE_GREEK);
        greek_letter letter;
        p = run = greek_letter_read(p, &letter);
        gboolean alone = !after_letter && !g_unichar_isalpha(g_utf8_get_char(p));
        gboolean iota_or_upsilon =
            letter.base == IOTA || letter.base == UPSILON;
        if (iota_or_upsilon && after_accent) letter.diaeresis = TRUE;
        if (letter.base == ETA && letter.accent && alone)
            letter.base = ETA_ACUTE;
        if (letter.diaeresis && iota_or_upsilon)
            g_string_append_unichar(out, letter.base == IOTA ? 0x3aa : 0x3ab);
        else
            g_string_append_unichar(out, letter.base);
        if (letter.iota) g_string_append_unichar(out, IOTA);
        after_accent = letter.accent && !letter.diaeresis &&
            (letter.base == ALPHA || letter.base == EPSILON ||
             letter.base == ETA || letter.base == IOTA ||
             letter.base == OMICRON || letter.base == UPSILON ||
             letter.base == OMEGA);
        after_letter = TRUE;
    }
    append_upper(out, run, p, CASE_GREEK);
}

static const char *
append_title_letter(GString *out, const char *p, case_language language)
{
    const char *next = g_utf8_next_char(p);
    gunichar c = g_utf8_get_char(p);
    if (language == CASE_DUTCH && c == 'i' && *next == 'j') {
        g_string_append(out, "IJ");
        return next + 1;
    }
    if (language == CASE_TURKIC && c == 'i') {
        g_string_append(out, "\u0130");
        return next;
    }
    gunichar title = g_unichar_totitle(c);
    if (title != c || g_unichar_isupper(c) || g_unichar_istitle(c)) {
        g_string_append_unichar(out, title);
        return next;
    }
    char *upper = g_utf8_strup(p, (gssize)(next - p));
    if (!upper) return next;
    const char *rest = *upper ? g_utf8_next_char(upper) : upper;
    g_string_append_len(out, upper, (gssize)(rest - upper));
    append_lower(out, rest, language);
    g_free(upper);
    return next;
}

static gboolean
is_word_letter(gunichar c)
{
    if (c < 0x80) return g_ascii_isalnum((char)c);
    if (g_unichar_type(c) == G_UNICODE_DECIMAL_NUMBER) return TRUE;
    if (!g_unichar_isalpha(c)) return FALSE;
    GUnicodeScript script = g_unichar_get_script(c);
    return script != G_UNICODE_SCRIPT_HAN && script != G_UNICODE_SCRIPT_HANGUL &&
           script != G_UNICODE_SCRIPT_HIRAGANA &&
           script != G_UNICODE_SCRIPT_KATAKANA;
}

static gboolean
is_word_filler(gunichar c)
{
    if (c == '_' || c == 0x203f || c == 0x2040) return TRUE;
    if (c < 0x80 || c == 0x200b) return FALSE;
    GUnicodeType type = g_unichar_type(c);
    return type == G_UNICODE_FORMAT || type == G_UNICODE_NON_SPACING_MARK ||
           type == G_UNICODE_SPACING_MARK || type == G_UNICODE_ENCLOSING_MARK;
}

static gboolean
is_word_joiner(gunichar c)
{
    static const gunichar joiners[] = {
        '\'', 0x00b7, 0x0387, 0x05f3, 0x05f4, 0x2018, 0x2019, 0x2027, 0xfe52,
        0xff07,
    };
    for (gsize i = 0; i < G_N_ELEMENTS(joiners); i++)
        if (c == joiners[i]) return TRUE;
    return FALSE;
}

static void
append_capitalized(GString *out, const char *text, case_language language,
                   gunichar before)
{
    gboolean in_word = is_word_letter(before);
    for (const char *p = text; *p;) {
        gunichar c = g_utf8_get_char(p);
        const char *next = g_utf8_next_char(p);
        if (!in_word && is_word_letter(c)) {
            p = append_title_letter(out, p, language);
            in_word = TRUE;
            continue;
        }
        if (in_word && is_word_joiner(c))
            in_word = is_word_letter(g_utf8_get_char(next));
        else if (!is_word_letter(c) && !is_word_filler(c))
            in_word = FALSE;
        g_string_append_len(out, p, (gssize)(next - p));
        p = next;
    }
}

char *
ns_text_transform(const char *src, const char *transform, const char *language,
                  gunichar before)
{
    if (!src || !transform) return NULL;
    case_language lang = case_language_of(language);
    gboolean upper = strcmp(transform, "uppercase") == 0;
    gboolean lower = strcmp(transform, "lowercase") == 0;
    if (!upper && !lower && strcmp(transform, "capitalize") != 0) return NULL;
    GString *out = g_string_sized_new(strlen(src) + 1);
    if (lower)
        append_lower(out, src, lang);
    else if (!upper)
        append_capitalized(out, src, lang, before);
    else if (lang == CASE_GREEK)
        append_greek_upper(out, src);
    else
        append_upper(out, src, src + strlen(src), lang);
    return g_string_free(out, FALSE);
}
