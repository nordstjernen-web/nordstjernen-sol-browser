/* Nordstjernen — HTTP Content-Encoding decoder that passes unknown codings through.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "content_decode.h"

#include <string.h>
#include <zlib.h>
#ifdef NS_HAVE_BROTLI_DEC
#include <brotli/decode.h>
#endif
#ifdef NS_HAVE_ZSTD
#include <zstd.h>
#endif

#define NS_DECODE_CHUNK 16384
#define NS_DECODE_MAX_STAGES 5
#define NS_DEFLATE_PROBE_BYTES 64

typedef enum {
    NS_CODING_GZIP,
    NS_CODING_DEFLATE,
    NS_CODING_BR,
    NS_CODING_ZSTD,
    NS_CODING_DCB,
    NS_CODING_DCZ,
} ns_coding;

#define NS_DICT_HASH_LEN 32
#define NS_DCB_MAGIC_LEN 4
#define NS_DCZ_MAGIC_LEN 8

typedef struct {
    ns_coding   coding;
    gboolean    done;
    gboolean    zlib_ready;
    gboolean    gzip_member_ended;
    gboolean    gzip_later_member;
    gboolean    deflate_raw;
    gboolean    deflate_settled;
    GByteArray *deflate_probe;
    GByteArray *dict_header;
    gboolean    dict_header_done;
    z_stream    zs;
#ifdef NS_HAVE_BROTLI_DEC
    BrotliDecoderState *br;
#endif
#ifdef NS_HAVE_ZSTD
    ZSTD_DStream *zstd;
#endif
} ns_decode_stage;

struct ns_content_decoder {
    ns_decode_stage stages[NS_DECODE_MAX_STAGES];
    int             n_stages;
    gsize           limit;
    gsize           stage_budget;
    gsize           intermediate_out;
    gboolean        stage_budget_set;
    gboolean        in_last_stage;
    gboolean        over_limit;
    const guint8   *dictionary;
    gsize           dictionary_len;
    const guint8   *dictionary_hash;
};

const char *
ns_content_decode_dictionary_codings(void)
{
    return ""
#ifdef NS_HAVE_BROTLI_DEC
           ", dcb"
#endif
#ifdef NS_HAVE_ZSTD
           ", dcz"
#endif
        ;
}

const char *
ns_content_decode_accept_encoding(void)
{
    return "gzip, deflate"
#ifdef NS_HAVE_BROTLI_DEC
           ", br"
#endif
#ifdef NS_HAVE_ZSTD
           ", zstd"
#endif
        ;
}

static gboolean
coding_from_token(const char *tok, gsize len, ns_coding *out)
{
    struct { const char *name; ns_coding coding; } known[] = {
        { "gzip", NS_CODING_GZIP },
        { "x-gzip", NS_CODING_GZIP },
        { "deflate", NS_CODING_DEFLATE },
#ifdef NS_HAVE_BROTLI_DEC
        { "br", NS_CODING_BR },
#endif
#ifdef NS_HAVE_ZSTD
        { "zstd", NS_CODING_ZSTD },
        { "dcz", NS_CODING_DCZ },
#endif
#ifdef NS_HAVE_BROTLI_DEC
        { "dcb", NS_CODING_DCB },
#endif
    };
    for (gsize i = 0; i < G_N_ELEMENTS(known); i++) {
        if (strlen(known[i].name) == len &&
            g_ascii_strncasecmp(tok, known[i].name, len) == 0) {
            *out = known[i].coding;
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean
stage_zlib_init(ns_decode_stage *st, int window_bits)
{
    if (st->zlib_ready) inflateEnd(&st->zs);
    memset(&st->zs, 0, sizeof st->zs);
    st->zlib_ready = inflateInit2(&st->zs, window_bits) == Z_OK;
    return st->zlib_ready;
}

static gboolean
stage_init(const ns_content_decoder *dec, ns_decode_stage *st, ns_coding coding)
{
    memset(st, 0, sizeof *st);
    st->coding = coding;
    switch (coding) {
    case NS_CODING_DCB:
#ifdef NS_HAVE_BROTLI_DEC
        if (!dec->dictionary || !dec->dictionary_hash) return FALSE;
        st->dict_header = g_byte_array_new();
        st->br = BrotliDecoderCreateInstance(NULL, NULL, NULL);
        return st->br &&
               BrotliDecoderAttachDictionary(st->br,
                                             BROTLI_SHARED_DICTIONARY_RAW,
                                             dec->dictionary_len,
                                             dec->dictionary);
#else
        return FALSE;
#endif
    case NS_CODING_DCZ:
#ifdef NS_HAVE_ZSTD
        if (!dec->dictionary || !dec->dictionary_hash) return FALSE;
        st->dict_header = g_byte_array_new();
        st->zstd = ZSTD_createDStream();
        return st->zstd && !ZSTD_isError(ZSTD_initDStream(st->zstd)) &&
               !ZSTD_isError(ZSTD_DCtx_refPrefix(st->zstd, dec->dictionary,
                                                 dec->dictionary_len));
#else
        return FALSE;
#endif
    case NS_CODING_GZIP:
        return stage_zlib_init(st, 15 + 32);
    case NS_CODING_DEFLATE:
        st->deflate_probe = g_byte_array_new();
        return stage_zlib_init(st, 15);
    case NS_CODING_BR:
#ifdef NS_HAVE_BROTLI_DEC
        st->br = BrotliDecoderCreateInstance(NULL, NULL, NULL);
        return st->br != NULL;
#else
        return FALSE;
#endif
    case NS_CODING_ZSTD:
#ifdef NS_HAVE_ZSTD
        st->zstd = ZSTD_createDStream();
        return st->zstd && !ZSTD_isError(ZSTD_initDStream(st->zstd));
#else
        return FALSE;
#endif
    }
    return FALSE;
}

static void
stage_clear(ns_decode_stage *st)
{
    if (st->zlib_ready) inflateEnd(&st->zs);
    if (st->deflate_probe) g_byte_array_free(st->deflate_probe, TRUE);
    if (st->dict_header) g_byte_array_free(st->dict_header, TRUE);
#ifdef NS_HAVE_BROTLI_DEC
    if (st->br) BrotliDecoderDestroyInstance(st->br);
#endif
#ifdef NS_HAVE_ZSTD
    if (st->zstd) ZSTD_freeDStream(st->zstd);
#endif
    memset(st, 0, sizeof *st);
}

static gboolean
append_capped(ns_content_decoder *dec, GByteArray *out, const guint8 *buf,
              gsize n)
{
    if (n > (gsize)(G_MAXUINT - out->len) ||
        out->len > dec->limit || n > dec->limit - out->len ||
        (!dec->in_last_stage &&
         (dec->intermediate_out > dec->stage_budget ||
          n > dec->stage_budget - dec->intermediate_out))) {
        dec->over_limit = TRUE;
        return FALSE;
    }
    if (!dec->in_last_stage)
        dec->intermediate_out += n;
    g_byte_array_append(out, buf, (guint)n);
    return TRUE;
}

static int
zlib_run(ns_content_decoder *dec, ns_decode_stage *st, const guint8 *data,
         gsize len, GByteArray *out, gsize *produced)
{
    guint8 buf[NS_DECODE_CHUNK];
    *produced = 0;
    while (len > 0 && !st->done) {
        uInt chunk = len > G_MAXUINT ? G_MAXUINT : (uInt)len;
        st->zs.next_in = (Bytef *)data;
        st->zs.avail_in = chunk;
        st->zs.avail_out = sizeof buf;
        while ((st->zs.avail_in > 0 || st->zs.avail_out == 0) && !st->done) {
            if (st->gzip_member_ended) {
                if (st->zs.avail_in == 0) break;
                st->gzip_member_ended = FALSE;
                st->gzip_later_member = TRUE;
                if (st->zs.next_in[0] != 0x1f) {
                    st->done = TRUE;
                    break;
                }
            }
            st->zs.next_out = buf;
            st->zs.avail_out = sizeof buf;
            int rc = inflate(&st->zs, Z_NO_FLUSH);
            gsize n = sizeof buf - st->zs.avail_out;
            if (n) {
                if (!append_capped(dec, out, buf, n)) return Z_MEM_ERROR;
                *produced += n;
            }
            if (rc == Z_STREAM_END) {
                st->gzip_member_ended = st->coding == NS_CODING_GZIP &&
                                        inflateReset(&st->zs) == Z_OK;
                st->done = !st->gzip_member_ended;
            } else if (rc == Z_DATA_ERROR && st->gzip_later_member &&
                       st->zs.total_out == 0) {
                st->done = TRUE;
            } else if (rc == Z_BUF_ERROR && n == 0) {
                break;
            } else if (rc != Z_OK) {
                return rc;
            }
        }
        gsize consumed = (gsize)(chunk - st->zs.avail_in);
        data += consumed;
        len -= consumed;
        if (consumed == 0) break;
    }
    return Z_OK;
}

static gboolean
stage_feed_deflate(ns_content_decoder *dec, ns_decode_stage *st,
                   const guint8 *data, gsize len, GByteArray *out)
{
    gsize produced = 0;
    if (st->deflate_settled)
        return zlib_run(dec, st, data, len, out, &produced) == Z_OK;
    if (len > (gsize)(G_MAXUINT - st->deflate_probe->len)) return FALSE;
    g_byte_array_append(st->deflate_probe, data, (guint)len);
    guint mark = out->len;
    int rc = zlib_run(dec, st, data, len, out, &produced);
    if (rc == Z_DATA_ERROR && !st->deflate_raw) {
        g_byte_array_set_size(out, mark);
        st->deflate_raw = TRUE;
        if (!stage_zlib_init(st, -15)) return FALSE;
        rc = zlib_run(dec, st, st->deflate_probe->data, st->deflate_probe->len,
                      out, &produced);
    }
    if (rc != Z_OK) return FALSE;
    if (produced || st->deflate_probe->len > NS_DEFLATE_PROBE_BYTES) {
        st->deflate_settled = TRUE;
        g_byte_array_free(st->deflate_probe, TRUE);
        st->deflate_probe = NULL;
    }
    return TRUE;
}

static gboolean
stage_dictionary_header(const ns_content_decoder *dec, ns_decode_stage *st,
                        const guint8 **data, gsize *len)
{
    static const guint8 dcb_magic[NS_DCB_MAGIC_LEN] = { 0xff, 0x44, 0x43, 0x42 };
    static const guint8 dcz_magic[NS_DCZ_MAGIC_LEN] =
        { 0x5e, 0x2a, 0x4d, 0x18, 0x20, 0x00, 0x00, 0x00 };
    gboolean brotli = st->coding == NS_CODING_DCB;
    gsize magic_len = brotli ? NS_DCB_MAGIC_LEN : NS_DCZ_MAGIC_LEN;
    gsize header_len = magic_len + NS_DICT_HASH_LEN;
    gsize take = MIN(*len, header_len - st->dict_header->len);
    g_byte_array_append(st->dict_header, *data, (guint)take);
    *data += take;
    *len -= take;
    if (st->dict_header->len < header_len) return TRUE;
    st->dict_header_done = TRUE;
    return memcmp(st->dict_header->data, brotli ? dcb_magic : dcz_magic,
                  magic_len) == 0 &&
           memcmp(st->dict_header->data + magic_len, dec->dictionary_hash,
                  NS_DICT_HASH_LEN) == 0;
}

static gboolean
stage_feed(ns_content_decoder *dec, ns_decode_stage *st, const guint8 *data,
           gsize len, GByteArray *out)
{
    if (st->done || len == 0) return TRUE;
    gsize produced = 0;
    if ((st->coding == NS_CODING_DCB || st->coding == NS_CODING_DCZ) &&
        !st->dict_header_done) {
        if (!stage_dictionary_header(dec, st, &data, &len)) return FALSE;
        if (len == 0) return TRUE;
    }
    switch (st->coding) {
    case NS_CODING_GZIP:
        return zlib_run(dec, st, data, len, out, &produced) == Z_OK;
    case NS_CODING_DEFLATE:
        return stage_feed_deflate(dec, st, data, len, out);
    case NS_CODING_DCB:
    case NS_CODING_BR: {
#ifdef NS_HAVE_BROTLI_DEC
        const uint8_t *in = data;
        size_t avail_in = len;
        for (;;) {
            guint8 buf[NS_DECODE_CHUNK];
            uint8_t *next_out = buf;
            size_t avail_out = sizeof buf;
            BrotliDecoderResult r = BrotliDecoderDecompressStream(
                st->br, &avail_in, &in, &avail_out, &next_out, NULL);
            if (sizeof buf - avail_out &&
                !append_capped(dec, out, buf, sizeof buf - avail_out))
                return FALSE;
            if (r == BROTLI_DECODER_RESULT_ERROR) return FALSE;
            if (r == BROTLI_DECODER_RESULT_SUCCESS) { st->done = TRUE; return TRUE; }
            if (r == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT) return TRUE;
        }
#else
        return FALSE;
#endif
    }
    case NS_CODING_DCZ:
    case NS_CODING_ZSTD: {
#ifdef NS_HAVE_ZSTD
        ZSTD_inBuffer in = { data, len, 0 };
        gboolean pending = len > 0;
        while (pending) {
            guint8 buf[NS_DECODE_CHUNK];
            ZSTD_outBuffer o = { buf, sizeof buf, 0 };
            size_t rc = ZSTD_decompressStream(st->zstd, &o, &in);
            if (ZSTD_isError(rc)) return FALSE;
            if (o.pos && !append_capped(dec, out, buf, o.pos)) return FALSE;
            pending = in.pos < in.size || o.pos == sizeof buf;
        }
        return TRUE;
#else
        return FALSE;
#endif
    }
    }
    return FALSE;
}

ns_content_decoder *
ns_content_decoder_new_with_dictionary(const char *content_encoding,
                                       const guint8 *dictionary,
                                       gsize dictionary_len,
                                       const guint8 *dictionary_sha256)
{
    if (!content_encoding || !*content_encoding) return NULL;
    ns_coding listed[NS_DECODE_MAX_STAGES];
    int n = 0;
    const char *p = content_encoding;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        const char *start = p;
        while (*p && *p != ',') p++;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        ns_coding c;
        if (end > start && coding_from_token(start, (gsize)(end - start), &c)) {
            if (n == NS_DECODE_MAX_STAGES) return NULL;
            listed[n++] = c;
        }
    }
    if (n == 0) return NULL;
    ns_content_decoder *dec = g_new0(ns_content_decoder, 1);
    dec->dictionary = dictionary;
    dec->dictionary_len = dictionary_len;
    dec->dictionary_hash = dictionary_sha256;
    for (int i = 0; i < n; i++) {
        if (!stage_init(dec, &dec->stages[i], listed[n - 1 - i])) {
            dec->n_stages = i + 1;
            ns_content_decoder_free(dec);
            return NULL;
        }
        dec->n_stages = i + 1;
    }
    return dec;
}

gboolean
ns_content_decoder_feed(ns_content_decoder *dec, const guint8 *data, gsize len,
                        gsize limit, GByteArray *out)
{
    dec->limit = limit;
    if (!dec->stage_budget_set) {
        dec->stage_budget = limit;
        dec->stage_budget_set = TRUE;
    }
    GByteArray *in = NULL;
    const guint8 *cur = data;
    gsize cur_len = len;
    for (int i = 0; i < dec->n_stages; i++) {
        gboolean last = i == dec->n_stages - 1;
        dec->in_last_stage = last;
        GByteArray *dst = last ? out : g_byte_array_new();
        gboolean ok = stage_feed(dec, &dec->stages[i], cur, cur_len, dst);
        if (in) g_byte_array_free(in, TRUE);
        in = last ? NULL : dst;
        if (!ok) {
            if (in) g_byte_array_free(in, TRUE);
            return FALSE;
        }
        if (in) {
            cur = in->data;
            cur_len = in->len;
        }
    }
    return TRUE;
}

gboolean
ns_content_decoder_over_limit(const ns_content_decoder *dec)
{
    return dec && dec->over_limit;
}

void
ns_content_decoder_free(ns_content_decoder *dec)
{
    if (!dec) return;
    for (int i = 0; i < dec->n_stages; i++) stage_clear(&dec->stages[i]);
    g_free(dec);
}
