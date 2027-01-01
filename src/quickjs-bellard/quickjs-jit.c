/*
 * QuickJS JIT
 *
 * Included at the end of quickjs.c when CONFIG_JIT is defined.
 *
 * A hot function is translated to a list of stencil instances (JITIns), which
 * is then turned into a table of (handler, operands). The handlers are normal
 * functions of the program: no machine code is generated and no memory is ever
 * executable.
 *
 * The tables, the compiler's own data and the stack of the compiled functions
 * are outside the heap cage. A function in the cage only has the index of its
 * code, and the compiler does not trust what it reads from the bytecode.
 */
#if !defined(JS_NAN_BOXING) || INTPTR_MAX < INT64_MAX
#error the JIT needs 64 bit pointers and NaN boxing
#endif

#include "quickjs-jit-stencils.h"

/* possible tags of a value */
#define JIT_T_INT    (1 << 0)
#define JIT_T_DOUBLE (1 << 1)
#define JIT_T_SMALL  (1 << 2) /* boolean, null, undefined */
#define JIT_T_OTHER  (1 << 3) /* everything with a reference count, bigint */
#define JIT_T_UNINIT (1 << 4)
#define JIT_T_CATCH  (1 << 5) /* catch offset, only on the operand stack */
#define JIT_T_NUMBER (JIT_T_INT | JIT_T_DOUBLE)
#define JIT_T_ANY    (JIT_T_NUMBER | JIT_T_SMALL | JIT_T_OTHER)
#define JIT_T_UNKNOWN (JIT_T_ANY | JIT_T_UNINIT) /* of a variable */

/* ---- slow paths called from the stencils ---- */

static JSValue jit_slow_binary(JSContext *ctx, JSStackFrame *sf,
                               const JITExit *x, JSValue a, JSValue b)
{
    JSValue sp[2];
    int ret;

    sf->cur_pc = x->pc;
    if (!(x->own & JIT_OWN_RIGHT))
        JS_DupValue(ctx, b);
    if (x->op == OP_add_loc && JS_IsString(a) && JS_IsString(b)) {
        /* the variable must hold the only reference to append in place */
        if (JS_VALUE_GET_TAG(a) == JS_TAG_STRING &&
            JS_ConcatStringInPlace(ctx, JS_VALUE_GET_STRING(a), b)) {
            JS_FreeValue(ctx, b);
            return JS_DupValue(ctx, a);
        }
    }
    if (!(x->own & JIT_OWN_LEFT))
        JS_DupValue(ctx, a);
    sp[0] = a;
    sp[1] = b;
    switch(x->op) {
    case OP_add:
    case OP_add_loc:
        if (JS_IsString(a) && JS_IsString(b))
            return JS_ConcatString(ctx, a, b);
        ret = js_add_slow(ctx, sp + 2);
        break;
    case OP_shr:
        ret = js_shr_slow(ctx, sp + 2);
        break;
    case OP_or:
    case OP_and:
    case OP_xor:
    case OP_shl:
    case OP_sar:
        ret = js_binary_logic_slow(ctx, sp + 2, x->op);
        break;
    default:
        ret = js_binary_arith_slow(ctx, sp + 2, x->op);
        break;
    }
    return ret ? JS_EXCEPTION : sp[0];
}

/* the operands are freed; sp[-2] is the result */
static int jit_compare_op(JSContext *ctx, JSValue *sp, int op)
{
    BOOL res;

    switch(op) {
    case OP_eq:
    case OP_neq:
        return js_eq_slow(ctx, sp, op == OP_neq);
    case OP_strict_eq:
    case OP_strict_neq:
        res = js_strict_eq2(ctx, sp[-2], sp[-1], JS_EQ_STRICT);
        JS_FreeValue(ctx, sp[-2]);
        JS_FreeValue(ctx, sp[-1]);
        sp[-2] = JS_NewBool(ctx, res ^ (op == OP_strict_neq));
        return 0;
    default:
        return js_relational_slow(ctx, sp, op);
    }
}

static int jit_slow_compare(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                            JSValue a, JSValue b)
{
    JSValue sp[2];

    sf->cur_pc = x->pc;
    sp[0] = (x->own & JIT_OWN_LEFT) ? a : JS_DupValue(ctx, a);
    sp[1] = (x->own & JIT_OWN_RIGHT) ? b : JS_DupValue(ctx, b);
    if (jit_compare_op(ctx, sp + 2, x->op))
        return -1;
    return JS_VALUE_GET_BOOL(sp[0]);
}

static int jit_slow_inc_loc(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                            JSValue *vars)
{
    JSValue *pv = &vars[x->arg], v;

    sf->cur_pc = x->pc;
    v = JS_DupValue(ctx, *pv);
    if (js_unary_arith_slow(ctx, &v + 1, x->op))
        return -1;
    set_value(ctx, pv, v);
    return 0;
}

static JSValue jit_slow_inc(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                            JSValue v)
{
    sf->cur_pc = x->pc;
    return js_unary_arith_slow(ctx, &v + 1, x->op) ? JS_EXCEPTION : v;
}

static JSValue jit_slow_get_var(JSContext *ctx, JITFrame *f, const JITExit *x)
{
    JSClosureVar *cv = &js_cload(JSClosureVar *, f->code->fn.b->closure_var)[x->arg];

    if (x->op == OP_get_var_ref)
        return *f->var_refs[x->arg]->pvalue;
    if (x->op == OP_get_var_ref_check) {
        JS_ThrowReferenceErrorUninitialized2(ctx, f->code->fn.b, x->arg, TRUE);
        return JS_EXCEPTION;
    }
    if (cv->is_lexical) {
        JS_ThrowReferenceErrorUninitialized(ctx, cv->var_name);
        return JS_EXCEPTION;
    }
    f->sf->cur_pc = x->pc;
    return JS_GetPropertyInternal(ctx, ctx->global_obj, cv->var_name,
                                  ctx->global_obj, x->op - OP_get_var_undef);
}

/* assign a property of the global object that has no variable reference */
static int jit_put_global(JSContext *ctx, JITFrame *f, const JITExit *x,
                          JSValue val)
{
    JSAtom name = js_cload(JSClosureVar *, f->code->fn.b->closure_var)[x->arg].var_name;
    int ret;

    f->sf->cur_pc = x->pc;
    ret = JS_HasProperty(ctx, ctx->global_obj, name);
    if (ret == 0 && is_strict_mode(ctx)) {
        JS_ThrowReferenceErrorNotDefined(ctx, name);
        ret = -1;
    }
    if (ret < 0) {
        JS_FreeValue(ctx, val);
        return -1;
    }
    ret = JS_SetPropertyInternal(ctx, ctx->global_obj, name, val,
                                 ctx->global_obj, JS_PROP_THROW_STRICT);
    return ret < 0 ? -1 : 0;
}

/* all the cases of the assignment of a variable reference */
static int jit_slow_put_var(JSContext *ctx, JITFrame *f, const JITExit *x,
                            JSValue val)
{
    JSVarRef *var_ref = f->var_refs[x->arg];
    JSAtom name = js_cload(JSClosureVar *, f->code->fn.b->closure_var)[x->arg].var_name;
    BOOL is_uninit = JS_IsUninitialized(*var_ref->pvalue);

    switch(x->op) {
    case OP_put_var_ref_check:
    case OP_put_var_ref_check_init:
        if (is_uninit == (x->op == OP_put_var_ref_check_init))
            break;
        JS_ThrowReferenceErrorUninitialized2(ctx, f->code->fn.b, x->arg, TRUE);
        goto fail;
    case OP_put_var:
    case OP_put_var_init:
        if (!is_uninit && !var_ref->is_const)
            break;
        if (!var_ref->is_lexical)
            return jit_put_global(ctx, f, x, val);
        if (x->op == OP_put_var_init)
            break;
        if (is_uninit)
            JS_ThrowReferenceErrorUninitialized(ctx, name);
        else
            JS_ThrowTypeErrorReadOnly(ctx, JS_PROP_THROW, name);
        goto fail;
    }
    set_value(ctx, var_ref->pvalue, val);
    return 0;
 fail:
    JS_FreeValue(ctx, val);
    return -1;
}

static void jit_slow_throw_uninitialized(JSContext *ctx, JITFrame *f,
                                         const JITExit *x)
{
    JSContext *ctx1 = x->op == OP_get_loc_checkthis ? f->caller_ctx : ctx;

    JS_ThrowReferenceErrorUninitialized2(ctx1, f->code->fn.b, x->arg, FALSE);
}

static JSValue jit_slow_sloppy_this(JSContext *ctx, JITFrame *f,
                                    const JITExit *x)
{
    f->sf->cur_pc = x->pc;
    if (JS_IsNull(f->this_obj) || JS_IsUndefined(f->this_obj))
        return JS_DupValue(ctx, ctx->global_obj);
    return JS_ToObject(ctx, f->this_obj);
}

/* ---- property caches ---- */

/* a site that sees more shapes than this keeps the last one */
#define JIT_CACHE_MAX_FILLS 8
/* A held shape is copied when its object gets another property, so the shapes
   of large objects are not held. */
#define JIT_CACHE_MAX_PROPS 128
/* The construction of an object with N properties can leave N shapes in the
   caches, so only the first properties are added with a cache. */
#define JIT_CACHE_MAX_ADD 32

static void jit_cache_reset(JSRuntime *rt, JITCache *c)
{
    int i;

    js_free_shape_null(rt, c->shape);
    js_free_shape_null(rt, c->holder_shape);
    c->shape = NULL;
    c->holder_shape = NULL;
    c->holder = NULL;
    for(i = 0; i < JIT_CACHE_PATH; i++) {
        js_free_shape_null(rt, c->u.path[i]);
        c->u.path[i] = NULL;
    }
    c->path_len = 0;
}

/* Return FALSE if the shape cannot be held. A shape that was changed in place
   is not in the hash table. It is put back, so that the next change copies
   it. */
static BOOL jit_hash_shape(JSRuntime *rt, JSShape *sh)
{
    JSShapeProperty *prs;
    uint32_t h;
    int i;

    if (sh->prop_count > JIT_CACHE_MAX_PROPS)
        return FALSE;
    if (sh->is_hashed)
        return TRUE;
    if (sh->deleted_prop_count != 0)
        return FALSE;
    if (2 * (rt->shape_hash_count + 1) > rt->shape_hash_size)
        resize_shape_hash(rt, rt->shape_hash_bits + 1);
    h = shape_initial_hash(js_cload(JSObject *, sh->proto));
    prs = get_shape_prop(sh);
    for(i = 0; i < sh->prop_count; i++)
        h = shape_hash(shape_hash(h, prs[i].atom), prs[i].flags);
    sh->hash = h;
    sh->is_hashed = TRUE;
    js_shape_hash_link(rt, sh);
    return TRUE;
}

static JSShape *jit_hold_shape(JSRuntime *rt, JSShape *sh)
{
    return jit_hash_shape(rt, sh) ? js_dup_shape(sh) : NULL;
}

static JSObject *jit_proto(const JSObject *p)
{
    return js_cload(JSObject *, js_cload(JSShape *, p->shape)->proto);
}

/* number of objects between 'p' and 'holder' or -1 if it cannot be cached */
static int jit_cache_path_len(JSRuntime *rt, JSObject *p, JSObject *holder)
{
    int n;

    for(n = 0; n <= JIT_CACHE_PATH &&
            jit_hash_shape(rt, js_cload(JSShape *, p->shape)); n++) {
        p = jit_proto(p);
        if (p == holder)
            return n;
    }
    return -1;
}

/* 'pr' is a property of 'holder', which is 'p' or one of its prototypes */
static void jit_cache_fill(JSRuntime *rt, JITCache *c, JSObject *p,
                           JSObject *holder, JSProperty *pr)
{
    int i, path_len = 0;

    if (c->fill_count >= JIT_CACHE_MAX_FILLS)
        return;
    if (p != holder) {
        path_len = jit_cache_path_len(rt, p, holder);
        if (path_len < 0)
            return;
    }
    jit_cache_reset(rt, c);
    c->fill_count++;
    c->index = pr - js_cload(JSProperty *, holder->prop);
    c->shape = jit_hold_shape(rt, js_cload(JSShape *, p->shape));
    if (p == holder)
        return;
    c->holder = holder;
    c->holder_shape = jit_hold_shape(rt, js_cload(JSShape *, holder->shape));
    c->class_id = p->class_id;
    c->path_len = path_len;
    for(i = 0; i < path_len; i++) {
        p = jit_proto(p);
        c->u.path[i] = js_dup_shape(js_cload(JSShape *, p->shape));
    }
}

/* return TRUE if an object without the property has no other way to handle
   its name */
static BOOL jit_is_plain(JSContext *ctx, const JITCache *c, const JSObject *p)
{
    return !p->is_exotic ||
        (c->is_name && !js_class_get(ctx->rt, p->class_id)->exotic);
}

static JSValue jit_slow_get_field(JSContext *ctx, JSStackFrame *sf,
                                  const JITExit *x, JITCache *c, JSValue obj)
{
    JSObject *p, *p1;
    JSShapeProperty *prs;
    JSProperty *pr;
    JSValue v;

    if (JS_VALUE_GET_TAG(obj) != JS_TAG_OBJECT ||
        js_atom_is_engine_private(ctx->rt, c->atom))
        goto generic;
    p = p1 = JS_VALUE_GET_OBJ(obj);
    while (!(prs = find_own_property(&pr, p1, c->atom))) {
        if (!jit_is_plain(ctx, c, p1))
            goto generic;
        p1 = jit_proto(p1);
        if (!p1) {
            v = JS_UNDEFINED;
            goto done;
        }
    }
    if ((prs->flags & JS_PROP_TMASK) == JS_PROP_NORMAL) {
        jit_cache_fill(ctx->rt, c, p, p1, pr);
        v = JS_DupValue(ctx, pr->u.value);
    } else {
    generic:
        sf->cur_pc = x->pc;
        v = JS_GetPropertyInternal(ctx, obj, c->atom, obj, FALSE);
    }
 done:
    if (x->own & JIT_OWN_LEFT)
        JS_FreeValue(ctx, obj);
    return v;
}

static JSShapeProperty *jit_find_own(JSProperty **ppr, const JITCache *c,
                                     JSObject *p)
{
    if (js_cload(JSShape *, p->shape) == c->u.add.before)
        return NULL;
    return find_own_property(ppr, p, c->atom);
}

/* Return TRUE if a store to 'p', which does not have the property, does
   nothing else than adding it. The properties of the global object are
   references to variables. */
static BOOL jit_can_add(const JITCache *c, const JSObject *p)
{
    return c->is_name && p->extensible && !p->is_exotic &&
        p->class_id != JS_CLASS_GLOBAL_OBJECT;
}

/* the prototypes can have a setter or a read only property */
static BOOL jit_protos_allow_add(JSContext *ctx, const JITCache *c,
                                 const JSObject *p)
{
    JSObject *p1;
    JSShapeProperty *prs;
    JSProperty *pr;

    for(p1 = jit_proto(p); p1; p1 = jit_proto(p1)) {
        prs = find_own_property(&pr, p1, c->atom);
        if (prs)
            return (prs->flags & (JS_PROP_TMASK | JS_PROP_WRITABLE)) ==
                JS_PROP_WRITABLE;
        if (!jit_is_plain(ctx, c, p1))
            return FALSE;
    }
    return TRUE;
}

/* same as add_property(), but remember the change of the shape */
static JSProperty *jit_add_property(JSContext *ctx, JITCache *c, JSObject *p)
{
    JSShape *sh = js_cload(JSShape *, p->shape), *new_sh = c->u.add.after;
    JSProperty *pr;

    if (sh == c->u.add.before) {
        if (new_sh->prop_size != sh->prop_size) {
            pr = js_realloc(ctx, js_cload(JSProperty *, p->prop),
                            sizeof(pr[0]) * new_sh->prop_size);
            if (!pr)
                return NULL;
            js_cstore(p->prop, pr);
        }
        js_cstore(p->shape, js_dup_shape(new_sh));
        js_free_shape(ctx->rt, sh);
        return &js_cload(JSProperty *, p->prop)[new_sh->prop_count - 1];
    }
    if (c->fill_count >= JIT_CACHE_MAX_FILLS ||
        sh->prop_count >= JIT_CACHE_MAX_ADD || !jit_hash_shape(ctx->rt, sh))
        return add_property(ctx, p, c->atom, JS_PROP_C_W_E);
    js_dup_shape(sh); /* so that it is not changed */
    pr = add_property(ctx, p, c->atom, JS_PROP_C_W_E);
    if (!pr) {
        js_free_shape(ctx->rt, sh);
        return NULL;
    }
    jit_cache_reset(ctx->rt, c);
    c->fill_count++;
    c->index = pr - js_cload(JSProperty *, p->prop);
    c->u.add.before = sh;
    c->u.add.after = js_dup_shape(js_cload(JSShape *, p->shape));
    return pr;
}

static int jit_slow_put_field(JSContext *ctx, JSStackFrame *sf,
                              const JITExit *x, JITCache *c, JSValue obj,
                              JSValue val)
{
    JSObject *p;
    JSShapeProperty *prs;
    JSProperty *pr;

    sf->cur_pc = x->pc;
    if (JS_VALUE_GET_TAG(obj) != JS_TAG_OBJECT ||
        js_atom_is_engine_private(ctx->rt, c->atom))
        goto generic;
    p = JS_VALUE_GET_OBJ(obj);
    prs = jit_find_own(&pr, c, p);
    if (!prs) {
        if (!jit_can_add(c, p) || !jit_protos_allow_add(ctx, c, p))
            goto generic;
        pr = jit_add_property(ctx, c, p);
        if (!pr) {
            JS_FreeValue(ctx, val);
            return -1;
        }
        pr->u.value = val;
        return 0;
    }
    if (jit_has_flags(prs, JIT_PUT_FLAGS)) {
        jit_cache_fill(ctx->rt, c, p, p, pr);
        set_value(ctx, &pr->u.value, val);
        return 0;
    }
 generic:
    return JS_SetPropertyInternal(ctx, obj, c->atom, val, obj,
                                  JS_PROP_THROW_STRICT);
}

/* the object is a literal or an instance that gets its fields */
static int jit_slow_define_field(JSContext *ctx, JSStackFrame *sf,
                                 const JITExit *x, JITCache *c, JSValue obj,
                                 JSValue val)
{
    JSObject *p;
    JSProperty *pr;

    sf->cur_pc = x->pc;
    if (JS_VALUE_GET_TAG(obj) == JS_TAG_OBJECT &&
        !js_atom_is_engine_private(ctx->rt, c->atom)) {
        p = JS_VALUE_GET_OBJ(obj);
        if (jit_can_add(c, p) && !jit_find_own(&pr, c, p)) {
            pr = jit_add_property(ctx, c, p);
            if (!pr) {
                JS_FreeValue(ctx, val);
                return -1;
            }
            pr->u.value = val;
            return 0;
        }
    }
    return JS_DefinePropertyValue(ctx, obj, c->atom, val,
                                  JS_PROP_C_W_E | JS_PROP_THROW);
}

static BOOL jit_is_key(JSValueConst v)
{
    int tag = JS_VALUE_GET_TAG(v);

    return tag == JS_TAG_INT || tag == JS_TAG_STRING || tag == JS_TAG_SYMBOL;
}

static int jit_convert_key(JSContext *ctx, JSValue *pv)
{
    JSValue key;

    if (jit_is_key(*pv))
        return 0;
    key = JS_ToPropertyKey(ctx, *pv);
    if (JS_IsException(key))
        return -1;
    set_value(ctx, pv, key);
    return 0;
}

static JSValue jit_slow_get_array_el(JSContext *ctx, JSStackFrame *sf,
                                     const JITExit *x, JSValue obj,
                                     JSValue prop)
{
    JSValue v, *pv;

    sf->cur_pc = x->pc;
    if (x->op == OP_get_array_el3 && !jit_is_key(prop)) {
        /* The property is used twice, so it is converted only once. It is in
           its stack slot unless it is known to be an integer. */
        if (JS_IsUndefined(obj) || JS_IsNull(obj))
            return JS_ThrowTypeError(ctx, "value has no property");
        pv = &sf->var_buf[x->sp - 1];
        if (jit_convert_key(ctx, pv))
            return JS_EXCEPTION;
        prop = *pv;
    }
    if (!(x->own & JIT_OWN_RIGHT))
        JS_DupValue(ctx, prop);
    v = JS_GetPropertyValue(ctx, obj, prop);
    if (x->own & JIT_OWN_LEFT)
        JS_FreeValue(ctx, obj);
    return v;
}

static int jit_slow_put_array_el(JSContext *ctx, JSStackFrame *sf,
                                 const JITExit *x, JSValue obj, JSValue prop,
                                 JSValue val)
{
    sf->cur_pc = x->pc;
    if (!(x->own & JIT_OWN_RIGHT))
        JS_DupValue(ctx, prop);
    return JS_SetPropertyValue(ctx, obj, prop, val, JS_PROP_THROW_STRICT);
}

/* what JS_CallInternal() does before it enters a C function or a function that
   it interprets */
static JSValue jit_slow_call(JSContext *ctx, const JITExit *x, JSValue *argv)
{
    BOOL is_method = (x->op == OP_call_method || x->op == OP_tail_call_method);
    JSValueConst func = argv[-1];
    JSValueConst this_obj = is_method ? argv[-2] : JS_UNDEFINED;

    if (JS_VALUE_GET_TAG(func) == JS_TAG_OBJECT &&
        JS_VALUE_GET_OBJ(func)->class_id == JS_CLASS_C_FUNCTION) {
        if (js_poll_interrupts(ctx))
            return JS_EXCEPTION;
        return js_call_c_function(ctx, func, this_obj, x->arg,
                                  (JSValueConst *)argv, 0);
    }
    return JS_CallInternal(ctx, func, this_obj, JS_UNDEFINED, x->arg, argv, 0);
}

static JSValue jit_slow_construct(JSContext *ctx, const JITExit *x,
                                  JSValue *argv)
{
    return JS_CallConstructorInternal(ctx, argv[-2], argv[-1], x->arg, argv,
                                      0);
}

/* Return the 'this' object of a constructor, or JS_UNINITIALIZED if compiled
   code cannot enter the constructor. */
static JSValue jit_slow_create_this(JSContext *ctx, JSValueConst func,
                                    JSValueConst new_target)
{
    JSObject *p;

    if (!jit_get_callee(ctx, func))
        return JS_UNINITIALIZED;
    p = JS_VALUE_GET_OBJ(func);
    if (!p->is_constructor)
        return JS_UNINITIALIZED;
    if (js_poll_interrupts(ctx))
        return JS_EXCEPTION;
    if (js_cload(struct JSFunctionBytecode *,
                 p->u.func.function_bytecode)->is_derived_class_constructor)
        return JS_UNDEFINED;
    return JS_CreateFromConstructor(ctx, new_target, JS_CLASS_OBJECT);
}

/* closures keep the captured variables */
static void jit_close_var_refs(JSRuntime *rt, JITFrame *f)
{
    JSVarRef *var_ref;
    int i;

    for(i = 0; i < f->code->fn.var_ref_count; i++) {
        var_ref = f->sf->var_refs[i];
        if (var_ref)
            close_var_ref(rt, f->sf, var_ref);
    }
}

static void jit_close_vars(JSContext *ctx, JITFrame *f)
{
    jit_close_var_refs(ctx->rt, f);
}

/* The function gets its own arguments if some are missing or if the caller
   needs them unchanged. */
static void jit_copy_args(JSContext *ctx, JITFrame *f)
{
    JSStackFrame *sf = f->sf;
    int i, n = f->code->fn.arg_count;

    sf->arg_buf = sf->var_buf;
    sf->arg_count = n;
    sf->var_buf += n;
    for(i = 0; i < n; i++) {
        sf->arg_buf[i] = i < f->argc ? JS_DupValue(ctx, f->argv[i]) :
            JS_UNDEFINED;
    }
}

static void jit_free_args(JSContext *ctx, JITFrame *f)
{
    int i;

    for(i = 0; i < f->code->fn.arg_count; i++)
        JS_FreeValue(ctx, f->sf->arg_buf[i]);
}

/* return NULL if the compiled code cannot be entered at 'pc' */
static const JITEntry *jit_find_entry(const struct JSJitCode *code, int pc)
{
    const JITEntry *entries = code->entries;
    int low = 0, high = code->entry_count - 1, mid;

    while (low <= high) {
        mid = (low + high) / 2;
        if (entries[mid].pc == pc)
            return &entries[mid];
        if (entries[mid].pc < pc)
            low = mid + 1;
        else
            high = mid - 1;
    }
    return NULL;
}

static const JITSlowPaths jit_slow_paths = {
    .free_value = __JS_FreeValue,
    .binary = jit_slow_binary,
    .compare = jit_slow_compare,
    .to_bool = JS_ToBoolFree,
    .inc_loc = jit_slow_inc_loc,
    .get_var = jit_slow_get_var,
    .put_var = jit_slow_put_var,
    .get_field = jit_slow_get_field,
    .put_field = jit_slow_put_field,
    .define_field = jit_slow_define_field,
    .get_array_el = jit_slow_get_array_el,
    .put_array_el = jit_slow_put_array_el,
    .inc = jit_slow_inc,
    .find_entry = jit_find_entry,
    .poll_interrupts = __js_poll_interrupts,
    .throw_uninitialized = jit_slow_throw_uninitialized,
    .sloppy_this = jit_slow_sloppy_this,
    .call = jit_slow_call,
    .construct = jit_slow_construct,
    .create_this = jit_slow_create_this,
    .close_vars = jit_close_vars,
    .copy_args = jit_copy_args,
    .free_args = jit_free_args,
};

/* ---- operations without a stencil of their own (JITHelper) ----

   They do the same as the operation in JS_CallInternal(). An operand that is
   freed or moved is replaced with a value without a reference if the operation
   can still throw. sf->cur_pc is already set. */

#define JIT_HELPER(name)                                                \
    static int jit_op_ ## name(JSContext *ctx, JITFrame *f, JSValue *sp, \
                               const JITExit *x)

static int jit_set_result(JSValue *pv, JSValue v)
{
    *pv = v;
    return JS_IsException(v) ? -1 : 0;
}

JIT_HELPER(apply)
{
    JSValue ret;

    ret = js_function_apply(ctx, sp[-3], 2, (JSValueConst *)&sp[-2], x->arg);
    if (unlikely(JS_IsException(ret)))
        return -1;
    JS_FreeValue(ctx, sp[-3]);
    JS_FreeValue(ctx, sp[-2]);
    JS_FreeValue(ctx, sp[-1]);
    sp[-3] = ret;
    return 0;
}

JIT_HELPER(arith)
{
    return js_binary_arith_slow(ctx, sp, x->op);
}

JIT_HELPER(compare)
{
    return jit_compare_op(ctx, sp, x->op);
}

JIT_HELPER(unary)
{
    switch(x->op) {
    case OP_not:
        return js_not_slow(ctx, sp);
    case OP_lnot:
        sp[-1] = JS_NewBool(ctx, !JS_ToBoolFree(ctx, sp[-1]));
        return 0;
    case OP_post_inc:
    case OP_post_dec:
        return js_post_inc_slow(ctx, sp, x->op);
    default:
        return js_unary_arith_slow(ctx, sp, x->op);
    }
}

JIT_HELPER(typeof_is_function)
{
    BOOL res = js_operator_typeof(ctx, sp[-1]) == JS_ATOM_function;

    JS_FreeValue(ctx, sp[-1]);
    sp[-1] = JS_NewBool(ctx, res);
    return 0;
}

JIT_HELPER(typeof)
{
    JSAtom atom = js_operator_typeof(ctx, sp[-1]);

    JS_FreeValue(ctx, sp[-1]);
    return jit_set_result(&sp[-1], JS_AtomToString(ctx, atom));
}

JIT_HELPER(instanceof)
{
    return js_operator_instanceof(ctx, sp);
}

JIT_HELPER(in)
{
    return js_operator_in(ctx, sp);
}

JIT_HELPER(private_in)
{
    return js_operator_private_in(ctx, sp);
}

JIT_HELPER(delete)
{
    return js_operator_delete(ctx, sp);
}

JIT_HELPER(delete_var)
{
    int ret = JS_DeleteGlobalVar(ctx, x->arg);

    sp[0] = JS_NewBool(ctx, ret);
    return ret < 0 ? -1 : 0;
}

JIT_HELPER(to_object)
{
    JSValue v;

    if (JS_IsObject(sp[-1]))
        return 0;
    v = JS_ToObject(ctx, sp[-1]);
    if (JS_IsException(v))
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    sp[-1] = v;
    return 0;
}

JIT_HELPER(to_propkey)
{
    return jit_convert_key(ctx, &sp[-1]);
}

/* ---- values ---- */

JIT_HELPER(push_atom_value)
{
    return jit_set_result(sp, JS_AtomToValue(ctx, x->arg));
}

JIT_HELPER(private_symbol)
{
    return jit_set_result(sp, JS_NewSymbolFromAtom(ctx, x->arg,
                                                   JS_ATOM_TYPE_PRIVATE));
}

JIT_HELPER(object)
{
    return jit_set_result(sp, JS_NewObject(ctx));
}

JIT_HELPER(fclosure)
{
    JSValue bfunc = JS_DupValue(ctx, js_cload(JSValue *, f->code->fn.b->cpool)[x->arg]);

    return jit_set_result(sp, js_closure(ctx, bfunc, f->var_refs, f->sf,
                                         FALSE));
}

JIT_HELPER(regexp)
{
    JSValue v = JS_NewRegexp(ctx, sp[-2], sp[-1]);

    sp[-1] = JS_UNDEFINED;
    return jit_set_result(&sp[-2], v);
}

static JSValue jit_get_home_object(JSContext *ctx, JITFrame *f)
{
    JSObject *home = js_cload(JSObject *,
                              JS_VALUE_GET_OBJ(f->sf->cur_func)->u.func.home_object);

    return home ? JS_DupValue(ctx, JS_MKPTR(JS_TAG_OBJECT, home)) :
        JS_UNDEFINED;
}

JIT_HELPER(special_object)
{
    JSValue v;

    switch(x->arg) {
    case OP_SPECIAL_OBJECT_ARGUMENTS:
        v = js_build_arguments(ctx, f->argc, f->argv);
        break;
    case OP_SPECIAL_OBJECT_MAPPED_ARGUMENTS:
        v = js_build_mapped_arguments(ctx, f->argc, f->argv, f->sf,
                                      min_int(f->argc, f->code->fn.arg_count));
        break;
    case OP_SPECIAL_OBJECT_THIS_FUNC:
        v = JS_DupValue(ctx, f->sf->cur_func);
        break;
    case OP_SPECIAL_OBJECT_NEW_TARGET:
        v = JS_DupValue(ctx, f->new_target);
        break;
    case OP_SPECIAL_OBJECT_HOME_OBJECT:
        v = jit_get_home_object(ctx, f);
        break;
    case OP_SPECIAL_OBJECT_VAR_OBJECT:
        v = JS_NewObjectProto(ctx, JS_NULL);
        break;
    default: /* OP_SPECIAL_OBJECT_IMPORT_META */
        v = js_import_meta(ctx);
        break;
    }
    return jit_set_result(sp, v);
}

JIT_HELPER(rest)
{
    int first = min_int(x->arg, f->argc);

    return jit_set_result(sp, js_create_array(ctx, f->argc - first,
                                              f->argv + first));
}

JIT_HELPER(array_from)
{
    JSValue *tab = sp - x->arg, ret;
    int i;

    ret = js_create_array_free(ctx, x->arg, tab);
    for(i = 0; i < x->arg; i++)
        tab[i] = JS_UNDEFINED;
    return jit_set_result(tab, ret);
}

/* ---- variables ---- */

JIT_HELPER(put_var)
{
    return jit_slow_put_var(ctx, f, x, sp[-1]) ?
        jit_set_result(&sp[-1], JS_EXCEPTION) : 0;
}

JIT_HELPER(init_var_refs)
{
    JSStackFrame *sf = f->sf;
    int i;

    sf->var_refs = (JSVarRef **)(sf->var_buf + f->code->fn.var_count +
                                 f->code->fn.stack_size);
    for(i = 0; i < f->code->fn.var_ref_count; i++)
        sf->var_refs[i] = NULL;
    return 0;
}

JIT_HELPER(close_loc)
{
    const JITFunction *fn = &f->code->fn;
    int idx = js_cload(JSBytecodeVarDef *, fn->b->vardefs)[fn->arg_count + x->arg].var_ref_idx;

    if (unlikely(idx >= fn->var_ref_count))
        jit_bad_code(f->code->index + 1);
    if (f->sf->var_refs[idx]) {
        close_var_ref(ctx->rt, f->sf, f->sf->var_refs[idx]);
        f->sf->var_refs[idx] = NULL;
    }
    return 0;
}

/* 'this' of a derived class constructor */
JIT_HELPER(put_loc_check_init)
{
    JSValue *pv = &f->sf->var_buf[x->arg];

    if (!JS_IsUninitialized(*pv)) {
        JS_ThrowReferenceError(ctx, "'this' can be initialized only once");
        return -1;
    }
    set_value(ctx, pv, sp[-1]);
    return 0;
}

/* ---- control flow ---- */

JIT_HELPER(throw)
{
    JSValue v = sp[-1];

    sp[-1] = JS_UNDEFINED;
    JS_Throw(ctx, v);
    return -1;
}

JIT_HELPER(throw_error)
{
    JSAtom atom = x->arg;

    switch(x->pc[-1]) {
    case JS_THROW_VAR_RO:
        JS_ThrowTypeErrorReadOnly(ctx, JS_PROP_THROW, atom);
        break;
    case JS_THROW_VAR_REDECL:
        JS_ThrowSyntaxErrorVarRedeclaration(ctx, atom);
        break;
    case JS_THROW_VAR_UNINITIALIZED:
        JS_ThrowReferenceErrorUninitialized(ctx, atom);
        break;
    case JS_THROW_ERROR_DELETE_SUPER:
        JS_ThrowReferenceError(ctx, "unsupported reference to 'super'");
        break;
    case JS_THROW_ERROR_ITERATOR_THROW:
        JS_ThrowTypeError(ctx, "iterator does not have a throw method");
        break;
    default: /* JS_THROW_ERROR_INVALID_LVALUE_CALL */
        JS_ThrowReferenceError(ctx, "invalid assignment left-hand side");
        break;
    }
    return -1;
}

JIT_HELPER(for_in_start)
{
    return js_for_in_start(ctx, sp);
}

JIT_HELPER(for_in_next)
{
    return js_for_in_next(ctx, sp);
}

JIT_HELPER(for_of_start)
{
    sp[1] = JS_NewCatchOffset(ctx, 0);
    return js_for_of_start(ctx, sp, FALSE);
}

JIT_HELPER(for_of_next)
{
    return js_for_of_next(ctx, sp, -3 - (int)x->arg);
}

JIT_HELPER(iterator_close)
{
    /* an exception of the return method must not close the iterator again */
    sp[-1] = JS_UNDEFINED;
    JS_FreeValue(ctx, sp[-2]);
    sp[-2] = JS_UNDEFINED;
    if (!JS_IsUndefined(sp[-3])) {
        if (JS_IteratorClose(ctx, sp[-3], FALSE))
            return -1;
        JS_FreeValue(ctx, sp[-3]);
    }
    return 0;
}

/* ---- objects and classes ---- */

JIT_HELPER(define_array_el)
{
    JSValue val = sp[-1];

    sp[-1] = JS_UNDEFINED;
    return JS_DefinePropertyValueValue(ctx, sp[-3], JS_DupValue(ctx, sp[-2]),
                                       val, JS_PROP_C_W_E |
                                       JS_PROP_THROW) < 0 ? -1 : 0;
}

JIT_HELPER(append)
{
    if (js_append_enumerate(ctx, sp))
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    return 0;
}

JIT_HELPER(copy_data_properties)
{
    int mask = x->arg;

    return JS_CopyDataProperties(ctx, sp[-1 - (mask & 3)],
                                 sp[-1 - ((mask >> 2) & 7)],
                                 sp[-1 - ((mask >> 5) & 7)], 0);
}

JIT_HELPER(set_name)
{
    return JS_DefineObjectName(ctx, sp[-1], x->arg,
                               JS_PROP_CONFIGURABLE) < 0 ? -1 : 0;
}

JIT_HELPER(set_name_computed)
{
    return JS_DefineObjectNameComputed(ctx, sp[-1], sp[-2],
                                       JS_PROP_CONFIGURABLE) < 0 ? -1 : 0;
}

JIT_HELPER(set_proto)
{
    JSValue proto = sp[-1];

    if ((JS_IsObject(proto) || JS_IsNull(proto)) &&
        JS_SetPrototypeInternal(ctx, sp[-2], proto, TRUE) < 0)
        return -1;
    JS_FreeValue(ctx, proto);
    return 0;
}

JIT_HELPER(set_home_object)
{
    js_method_set_home_object(ctx, sp[-1], sp[-2]);
    return 0;
}

static int jit_define_method(JSContext *ctx, JSValueConst obj, JSAtom atom,
                             JSValueConst func, int op_flags)
{
    JSValueConst value = JS_UNDEFINED;
    JSValueConst getter = JS_UNDEFINED, setter = JS_UNDEFINED;
    int flags = JS_PROP_HAS_CONFIGURABLE | JS_PROP_CONFIGURABLE |
        JS_PROP_HAS_ENUMERABLE | JS_PROP_THROW;

    if (op_flags & OP_DEFINE_METHOD_ENUMERABLE)
        flags |= JS_PROP_ENUMERABLE;
    switch(op_flags & 3) {
    case OP_DEFINE_METHOD_METHOD:
        value = func;
        flags |= JS_PROP_HAS_VALUE | JS_PROP_HAS_WRITABLE | JS_PROP_WRITABLE;
        break;
    case OP_DEFINE_METHOD_GETTER:
        getter = func;
        flags |= JS_PROP_HAS_GET;
        break;
    default:
        setter = func;
        flags |= JS_PROP_HAS_SET;
        break;
    }
    if (js_method_set_properties(ctx, func, atom, flags, obj) < 0)
        return -1;
    return JS_DefineProperty(ctx, obj, atom, value, getter, setter,
                             flags) < 0 ? -1 : 0;
}

JIT_HELPER(define_method)
{
    if (jit_define_method(ctx, sp[-2], x->arg, sp[-1], x->pc[-1]))
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    return 0;
}

JIT_HELPER(define_method_computed)
{
    JSAtom atom = JS_ValueToAtom(ctx, sp[-2]);
    int ret;

    if (atom == JS_ATOM_NULL)
        return -1;
    ret = jit_define_method(ctx, sp[-3], atom, sp[-1], x->arg);
    JS_FreeAtom(ctx, atom);
    if (ret)
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    JS_FreeValue(ctx, sp[-2]);
    return 0;
}

JIT_HELPER(define_class)
{
    return js_op_define_class(ctx, sp, x->arg, x->pc[-1], f->var_refs, f->sf,
                              x->op == OP_define_class_computed) < 0 ? -1 : 0;
}

JIT_HELPER(check_ctor)
{
    if (JS_IsUndefined(f->new_target)) {
        JS_ThrowTypeError(ctx,
                          "class constructors must be invoked with 'new'");
        return -1;
    }
    return 0;
}

JIT_HELPER(init_ctor)
{
    JSValue super, ret;

    if (jit_op_check_ctor(ctx, f, sp, x))
        return -1;
    super = JS_GetPrototype(ctx, f->sf->cur_func);
    if (JS_IsException(super))
        return -1;
    ret = JS_CallConstructor2(ctx, super, f->new_target, f->argc, f->argv);
    JS_FreeValue(ctx, super);
    return jit_set_result(sp, ret);
}

/* push TRUE if 'this' should be returned */
JIT_HELPER(check_ctor_return)
{
    BOOL is_object = JS_IsObject(sp[-1]);

    if (!is_object && !JS_IsUndefined(sp[-1])) {
        JS_ThrowTypeError(f->caller_ctx, "derived class constructor must "
                          "return an object or undefined");
        return -1;
    }
    sp[0] = JS_NewBool(ctx, !is_object);
    return 0;
}

JIT_HELPER(check_brand)
{
    int ret = JS_CheckBrand(ctx, sp[-2], sp[-1]);

    if (ret == 0)
        JS_ThrowTypeError(ctx, "invalid brand on object");
    return ret <= 0 ? -1 : 0;
}

JIT_HELPER(add_brand)
{
    if (JS_AddBrand(ctx, sp[-2], sp[-1]) < 0)
        return -1;
    JS_FreeValue(ctx, sp[-2]);
    JS_FreeValue(ctx, sp[-1]);
    return 0;
}

JIT_HELPER(get_private_field)
{
    JSValue v = JS_GetPrivateField(ctx, sp[-2], sp[-1]);

    JS_FreeValue(ctx, sp[-1]);
    JS_FreeValue(ctx, sp[-2]);
    sp[-1] = JS_UNDEFINED;
    return jit_set_result(&sp[-2], v);
}

JIT_HELPER(put_private_field)
{
    JSValue val = sp[-2];
    int ret;

    sp[-2] = JS_UNDEFINED;
    ret = JS_SetPrivateField(ctx, sp[-3], sp[-1], val);
    if (ret < 0)
        return -1;
    JS_FreeValue(ctx, sp[-3]);
    JS_FreeValue(ctx, sp[-1]);
    return 0;
}

JIT_HELPER(define_private_field)
{
    JSValue val = sp[-1];
    int ret;

    sp[-1] = JS_UNDEFINED;
    ret = JS_DefinePrivateField(ctx, sp[-3], sp[-2], val);
    if (ret < 0)
        return -1;
    JS_FreeValue(ctx, sp[-2]);
    return 0;
}

JIT_HELPER(get_super)
{
    JSValue proto = JS_GetPrototype(ctx, sp[-1]);

    if (JS_IsException(proto))
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    sp[-1] = proto;
    return 0;
}

JIT_HELPER(get_super_value)
{
    JSAtom atom = JS_ValueToAtom(ctx, sp[-1]);
    JSValue v;

    if (atom == JS_ATOM_NULL)
        return -1;
    v = JS_GetPropertyInternal(ctx, sp[-2], atom, sp[-3], FALSE);
    JS_FreeAtom(ctx, atom);
    if (JS_IsException(v))
        return -1;
    JS_FreeValue(ctx, sp[-1]);
    JS_FreeValue(ctx, sp[-2]);
    JS_FreeValue(ctx, sp[-3]);
    sp[-3] = v;
    return 0;
}

JIT_HELPER(put_super_value)
{
    JSValue val = sp[-1];
    JSAtom atom;
    int ret;

    if (!JS_IsObject(sp[-3])) {
        JS_ThrowTypeErrorNotAnObject(ctx);
        return -1;
    }
    atom = JS_ValueToAtom(ctx, sp[-2]);
    if (atom == JS_ATOM_NULL)
        return -1;
    sp[-1] = JS_UNDEFINED;
    ret = JS_SetPropertyInternal(ctx, sp[-3], atom, val, sp[-4],
                                 JS_PROP_THROW_STRICT);
    JS_FreeAtom(ctx, atom);
    if (ret < 0)
        return -1;
    JS_FreeValue(ctx, sp[-4]);
    JS_FreeValue(ctx, sp[-3]);
    JS_FreeValue(ctx, sp[-2]);
    return 0;
}

JIT_HELPER(import)
{
    JSValue v = js_dynamic_import(ctx, sp[-2], sp[-1]);

    if (JS_IsException(v))
        return -1;
    JS_FreeValue(ctx, sp[-2]);
    JS_FreeValue(ctx, sp[-1]);
    sp[-2] = v;
    return 0;
}

/* operations whose operands and results are in memory. The number of operands
   is given by quickjs-opcode.h. */
typedef struct JITHelperOp {
    JITHelper *fn; /* NULL if not in this table */
    uint8_t type;  /* of the results */
} JITHelperOp;

static const JITHelperOp jit_helper_ops[OP_COUNT] = {
#define H(op, name, type) [OP_ ## op] = { jit_op_ ## name, JIT_T_ ## type }
    H(apply, apply, ANY),
    H(array_from, array_from, OTHER),
    H(typeof_is_function, typeof_is_function, SMALL),
    H(typeof, typeof, OTHER),
    H(instanceof, instanceof, SMALL),
    H(in, in, SMALL),
    H(private_in, private_in, SMALL),
    H(delete, delete, SMALL),
    H(delete_var, delete_var, SMALL),
    H(to_object, to_object, OTHER),
    H(to_propkey, to_propkey, ANY),
    H(private_symbol, private_symbol, OTHER),
    H(object, object, OTHER),
    H(fclosure, fclosure, OTHER),
    H(regexp, regexp, OTHER),
    H(special_object, special_object, ANY),
    H(rest, rest, OTHER),
    H(put_var_ref_check_init, put_var, ANY),
    H(close_loc, close_loc, ANY),
    H(throw, throw, ANY),
    H(throw_error, throw_error, ANY),
    H(for_in_start, for_in_start, OTHER),
    H(for_in_next, for_in_next, ANY),
    H(for_of_start, for_of_start, ANY),
    H(for_of_next, for_of_next, ANY),
    H(iterator_close, iterator_close, ANY),
    H(define_array_el, define_array_el, ANY),
    H(append, append, ANY),
    H(copy_data_properties, copy_data_properties, ANY),
    H(set_name, set_name, ANY),
    H(set_name_computed, set_name_computed, ANY),
    H(set_proto, set_proto, OTHER),
    H(set_home_object, set_home_object, ANY),
    H(define_method, define_method, OTHER),
    H(define_method_computed, define_method_computed, OTHER),
    H(define_class, define_class, OTHER),
    H(define_class_computed, define_class, ANY),
    H(check_ctor, check_ctor, ANY),
    H(init_ctor, init_ctor, ANY),
    H(check_ctor_return, check_ctor_return, ANY),
    H(check_brand, check_brand, ANY),
    H(add_brand, add_brand, ANY),
    H(get_private_field, get_private_field, ANY),
    H(put_private_field, put_private_field, ANY),
    H(define_private_field, define_private_field, OTHER),
    H(get_super, get_super, ANY),
    H(get_super_value, get_super_value, ANY),
    H(put_super_value, put_super_value, ANY),
    H(import, import, OTHER),
#undef H
};

/* ---- translation of the bytecode to stencil instances ---- */

#define JIT_TARGET_NONE (-1)
#define JIT_TARGET_SKIP (-2) /* jump over the next instance */

typedef struct JITIns {
    uint16_t id; /* JIT_ST_x */
    uint16_t a, b;
    int target;  /* block index or JIT_TARGET_x */
    uint64_t k;
    const JITExit *exit;
} JITIns;

typedef struct JITBlock {
    int pc;
    int ins;   /* index of the first instance */
    int depth;
    BOOL reached : 8;
    BOOL is_entry : 8;
    /* types at the start: arguments, local variables, operand stack */
    uint8_t *types;
} JITBlock;

/* The bytecode is translated repeatedly until the variable types at the start
   of the blocks are stable. Only the result of the last pass is used. */
typedef struct JITCompiler {
    JSContext *ctx;
    JITFunction fn;
    uint8_t *byte_code;     /* copy outside the heap cage */
    uint8_t *captured;      /* arguments and local variables: same */
    struct JSJitCode *code; /* NULL until the last pass */
    int *block_at;          /* bytecode position to block index or -1 */
    JITBlock *blocks;
    int block_count;
    int block_size;
    uint8_t *types;         /* of the arguments and local variables */
    uint8_t *unknown_types;
    uint8_t captured_type;
    JITVal *stack;
    int depth;
    JITIns *ins;
    int ins_count;
    int ins_size;
    JITIns dummy_ins;       /* returned by jit_emit() in case of error */
    size_t exit_size;
    size_t exit_capacity;   /* of the last pass */
    int cache_count;
    BOOL reachable : 8;
    BOOL changed : 8;
    BOOL failed : 8;
    /* current instruction, without its short forms */
    int pc, next_pc;
    int op;
    uint32_t arg;           /* a bytecode position if 'op' is a jump */
} JITCompiler;

static void jit_decode_short_var(JITCompiler *c, int op)
{
    int n = op - OP_get_loc0;

    /* get, put, set for loc, arg and var_ref are in the same order */
    c->op = OP_get_loc + n / 4;
    c->arg = n & 3;
}

static void jit_decode_operand(JITCompiler *c, int op, const uint8_t *p)
{
    const JSOpCode *oi = &short_opcode_info(op);

    c->op = op;
    if (oi->size == 2)
        c->arg = *p;
    else if (oi->size == 3)
        c->arg = get_u16(p);
    else if (oi->size >= 5)
        c->arg = get_u32(p); /* the helpers read a second operand */
    if (oi->fmt == OP_FMT_label)
        c->arg += c->pc + 1;
}

static void jit_decode(JITCompiler *c, int pc)
{
    const uint8_t *p = c->byte_code + pc;
    int op = *p++;

    c->pc = pc;
    c->next_pc = pc + short_opcode_info(op).size;
    c->arg = 0;
    if (op >= OP_push_minus1 && op <= OP_push_7) {
        c->op = OP_push_i32;
        c->arg = op - OP_push_0;
    } else if (op >= OP_get_loc0 && op <= OP_set_var_ref3) {
        jit_decode_short_var(c, op);
    } else if (op >= OP_get_loc8 && op <= OP_set_loc8) {
        c->op = OP_get_loc + op - OP_get_loc8;
        c->arg = *p;
    } else if (op >= OP_if_false8 && op <= OP_goto8) {
        c->op = OP_if_false + op - OP_if_false8;
        c->arg = pc + 1 + get_i8(p);
    } else if (op >= OP_call0 && op <= OP_call3) {
        c->op = OP_call;
        c->arg = op - OP_call0;
    } else {
        switch(op) {
        case OP_push_i8:
            c->op = OP_push_i32;
            c->arg = get_i8(p);
            break;
        case OP_push_i16:
            c->op = OP_push_i32;
            c->arg = (int16_t)get_u16(p);
            break;
        case OP_push_const8:
            c->op = OP_push_const;
            c->arg = *p;
            break;
        case OP_fclosure8:
            c->op = OP_fclosure;
            c->arg = *p;
            break;
        case OP_goto16:
            c->op = OP_goto;
            c->arg = pc + 1 + (int16_t)get_u16(p);
            break;
        case OP_get_length:
            c->op = OP_get_field;
            c->arg = JS_ATOM_length;
            break;
        default:
            jit_decode_operand(c, op, p);
            break;
        }
    }
}

/* The allocations of the compiler do not throw: the function can always run
   without the JIT. */
static int jit_grow(JITCompiler *c, void **parray, size_t elem_size,
                    int *psize, int count)
{
    int new_size;
    void *new_array;

    if (count <= *psize)
        return 0;
    new_size = max_int(count, *psize * 3 / 2);
    new_array = js_trusted_realloc(*parray, new_size * elem_size);
    if (!new_array) {
        c->failed = TRUE;
        return -1;
    }
    *parray = new_array;
    *psize = new_size;
    return 0;
}

static JITIns *jit_emit(JITCompiler *c, int id, int a, int b, uint64_t k)
{
    JITIns *ins;

    if (jit_grow(c, (void **)&c->ins, sizeof(c->ins[0]), &c->ins_size,
                 c->ins_count + 1))
        return &c->dummy_ins;
    ins = &c->ins[c->ins_count++];
    ins->id = id;
    ins->a = a;
    ins->b = b;
    ins->k = k;
    ins->target = JIT_TARGET_NONE;
    ins->exit = NULL;
    return ins;
}

/* The compiler uses more memory than this only for functions with an unusual
   number of variables or operands. They are not compiled. */
static size_t jit_memory_limit(const JITFunction *fn)
{
    return 65536 + (size_t)fn->byte_code_len * 256;
}

/* describe the current operation; 'depth' is the number of stack entries left
   if it throws */
static const JITExit *jit_exit(JITCompiler *c, int depth, int own)
{
    size_t size = sizeof(JITExit) + depth * sizeof(JITVal);
    JITExit *x = NULL;

    if (c->code && c->exit_size + size > c->exit_capacity) {
        c->failed = TRUE;
        return NULL;
    }
    if (c->code) {
        x = (JITExit *)(c->code->exits + c->exit_size);
        x->pc = c->fn.byte_code + c->next_pc;
        x->arg = c->arg;
        x->sp = c->fn.var_count + c->depth;
        x->op = c->op;
        x->own = own;
        x->val_count = depth;
        memcpy(x->vals, c->stack, depth * sizeof(JITVal));
    }
    c->exit_size += size;
    if (c->exit_size > jit_memory_limit(&c->fn))
        c->failed = TRUE;
    return x;
}

/* return TRUE if arrays and typed arrays have no special behavior for the
   name */
static BOOL jit_is_name(JSContext *ctx, JSAtom atom)
{
    int ret = JS_AtomIsNumericIndex(ctx, atom);

    if (ret < 0)
        JS_FreeValue(ctx, JS_GetException(ctx));
    return ret == 0;
}

static JITCache *jit_new_cache(JITCompiler *c, JSAtom atom)
{
    int idx = c->cache_count++;
    JITCache *cache;

    if (!c->code)
        return NULL;
    if (idx >= c->code->cache_count) {
        c->failed = TRUE;
        return NULL;
    }
    cache = &c->code->caches[idx];
    cache->atom = atom;
    cache->is_name = jit_is_name(c->ctx, atom);
    return cache;
}

static int jit_const_type(JSValue v)
{
    int tag = JS_VALUE_GET_NORM_TAG(v);

    switch(tag) {
    case JS_TAG_INT:
        return JIT_T_INT;
    case JS_TAG_FLOAT64:
        return JIT_T_DOUBLE;
    case JS_TAG_BOOL:
    case JS_TAG_NULL:
    case JS_TAG_UNDEFINED:
        return JIT_T_SMALL;
    case JS_TAG_CATCH_OFFSET:
        return JIT_T_CATCH;
    case JS_TAG_UNINITIALIZED:
        return JIT_T_UNINIT;
    default:
        return JIT_T_OTHER;
    }
}

static JITVal *jit_push(JITCompiler *c, int where, int type)
{
    JITVal *v = &c->stack[c->depth++];

    v->where = where;
    v->type = type;
    v->idx = 0;
    v->k = 0;
    return v;
}

static void jit_push_const(JITCompiler *c, JSValue k)
{
    jit_push(c, JIT_CONST, jit_const_type(k))->k = k;
}

/* A closure can change a captured variable at any time, so its type is not
   tracked and no operand stands for it. */
static BOOL jit_is_captured(JITCompiler *c, int where, int idx)
{
    return c->captured[where == JIT_ARG ? idx : c->fn.arg_count + idx];
}

static uint8_t *jit_type_of(JITCompiler *c, int where, int idx)
{
    if (jit_is_captured(c, where, idx)) {
        c->captured_type = JIT_T_UNKNOWN;
        return &c->captured_type;
    }
    return &c->types[where == JIT_ARG ? idx : c->fn.arg_count + idx];
}

static int jit_slot(JITCompiler *c, int i)
{
    return c->fn.var_count + i;
}

/* store the entry in its stack slot. t0 and d0 are kept if they hold another
   entry. */
static void jit_spill(JITCompiler *c, int i)
{
    JITVal *v = &c->stack[i];
    int slot = jit_slot(c, i);
    BOOL counted = (v->type & JIT_T_OTHER) != 0;

    switch(v->where) {
    case JIT_MEM:
        break;
    case JIT_REG:
        jit_emit(c, JIT_ST_st_V_R, slot, 0, 0);
        break;
    case JIT_FREG:
        jit_emit(c, JIT_ST_st_V_D, slot, 0, 0);
        break;
    case JIT_VAR:
        jit_emit(c, counted ? JIT_ST_dup_V_V : JIT_ST_cp_V_V, slot, v->idx, 0);
        break;
    case JIT_ARG:
        jit_emit(c, counted ? JIT_ST_dup_V_A : JIT_ST_cp_V_A, slot, v->idx, 0);
        break;
    case JIT_CONST:
        jit_emit(c, counted ? JIT_ST_dup_V_K : JIT_ST_st_V_K, slot, 0, v->k);
        break;
    }
    v->where = JIT_MEM;
}

/* 'n' is the number of top entries to leave alone */
static void jit_flush(JITCompiler *c, int n)
{
    int i;

    for(i = 0; i < c->depth - n; i++)
        jit_spill(c, i);
}

static void jit_spill_regs(JITCompiler *c, int n)
{
    int i;

    for(i = 0; i < c->depth - n; i++) {
        if (c->stack[i].where == JIT_REG || c->stack[i].where == JIT_FREG)
            jit_spill(c, i);
    }
}

/* load the top entry in t0 with its own reference */
static void jit_load_top(JITCompiler *c)
{
    int i = c->depth - 1;
    JITVal *v = &c->stack[i];
    BOOL counted = (v->type & JIT_T_OTHER) != 0;

    jit_spill_regs(c, 1);
    switch(v->where) {
    case JIT_REG:
        break;
    case JIT_FREG:
        jit_emit(c, JIT_ST_box, 0, 0, 0);
        break;
    case JIT_MEM:
        jit_emit(c, JIT_ST_ld_R_V, jit_slot(c, i), 0, 0);
        break;
    case JIT_VAR:
        jit_emit(c, counted ? JIT_ST_dup_R_V : JIT_ST_ld_R_V, v->idx, 0, 0);
        break;
    case JIT_ARG:
        jit_emit(c, counted ? JIT_ST_dup_R_A : JIT_ST_ld_R_A, v->idx, 0, 0);
        break;
    case JIT_CONST:
        jit_emit(c, counted ? JIT_ST_dup_R_K : JIT_ST_ld_R_K, 0, 0, v->k);
        break;
    }
    v->where = JIT_REG;
}

/* ---- stack manipulation ---- */

/* release the reference of an entry that is removed from the stack */
static void jit_free_entry(JITCompiler *c, int i)
{
    JITVal *v = &c->stack[i];

    if (!(v->type & JIT_T_OTHER))
        return;
    if (v->where == JIT_REG)
        jit_emit(c, JIT_ST_free_R, 0, 0, 0);
    else if (v->where == JIT_MEM)
        jit_emit(c, JIT_ST_free_V, jit_slot(c, i), 0, 0);
}

#define JIT_SHUFFLE_MAX 6

/* new entry -> old entry, the lowest one first. The number of entries is given
   by quickjs-opcode.h. */
static const uint8_t jit_shuffles[][JIT_SHUFFLE_MAX] = {
    [OP_nip - OP_nip] = { 1 },
    [OP_nip1 - OP_nip] = { 1, 2 },
    [OP_dup - OP_nip] = { 0, 0 },
    [OP_dup1 - OP_nip] = { 0, 0, 1 },
    [OP_dup2 - OP_nip] = { 0, 1, 0, 1 },
    [OP_dup3 - OP_nip] = { 0, 1, 2, 0, 1, 2 },
    [OP_insert2 - OP_nip] = { 1, 0, 1 },
    [OP_insert3 - OP_nip] = { 2, 0, 1, 2 },
    [OP_insert4 - OP_nip] = { 3, 0, 1, 2, 3 },
    [OP_perm3 - OP_nip] = { 1, 0, 2 },
    [OP_perm4 - OP_nip] = { 2, 0, 1, 3 },
    [OP_perm5 - OP_nip] = { 3, 0, 1, 2, 4 },
    [OP_swap - OP_nip] = { 1, 0 },
    [OP_swap2 - OP_nip] = { 2, 3, 0, 1 },
    [OP_rot3l - OP_nip] = { 1, 2, 0 },
    [OP_rot3r - OP_nip] = { 2, 0, 1 },
    [OP_rot4l - OP_nip] = { 1, 2, 3, 0 },
    [OP_rot5l - OP_nip] = { 1, 2, 3, 4, 0 },
};

/* Move the values that are in memory to the slot of the first new entry that
   needs them. slots[i] is the slot of the old entry 'i' or -1. */
static void jit_shuffle_memory(JITCompiler *c, const uint8_t *map, int n_out,
                               int *slots, int n_in, int base)
{
    int i, j, k, placed = 0;

    for(j = 0; j < n_out; j++) {
        i = map[j];
        if (slots[i] < 0 || (placed & (1 << i)))
            continue;
        placed |= 1 << i;
        if (slots[i] == base + j)
            continue;
        for(k = 0; k < n_in && slots[k] != base + j; k++)
            continue;
        if (k < n_in) {
            jit_emit(c, JIT_ST_swap_V_V, base + j, slots[i], 0);
            slots[k] = slots[i];
        } else {
            jit_emit(c, JIT_ST_cp_V_V, base + j, slots[i], 0);
        }
        slots[i] = base + j;
    }
}

static BOOL jit_is_reg_live(JITCompiler *c)
{
    int i;

    for(i = 0; i < c->depth; i++) {
        if (c->stack[i].where == JIT_REG || c->stack[i].where == JIT_FREG)
            return TRUE;
    }
    return FALSE;
}

/* push another reference to a value that is in memory */
static void jit_push_copy(JITCompiler *c, int slot, int type, BOOL is_top)
{
    BOOL counted = (type & JIT_T_OTHER) != 0;

    if (is_top && !jit_is_reg_live(c)) {
        jit_emit(c, counted ? JIT_ST_dup_R_V : JIT_ST_ld_R_V, slot, 0, 0);
        jit_push(c, JIT_REG, type);
    } else {
        jit_emit(c, counted ? JIT_ST_dup_V_V : JIT_ST_cp_V_V,
                 jit_slot(c, c->depth), slot, 0);
        jit_push(c, JIT_MEM, type);
    }
}

/* replace the 'n_in' top entries */
static void jit_shuffle(JITCompiler *c, const uint8_t *map, int n_in, int n_out)
{
    JITVal old[JIT_SHUFFLE_MAX], *v;
    int slots[JIT_SHUFFLE_MAX], uses[JIT_SHUFFLE_MAX] = { 0 }, base, i, j;

    for(j = 0; j < n_out; j++)
        uses[map[j]]++;
    c->depth -= n_in;
    base = jit_slot(c, c->depth);
    for(i = 0; i < n_in; i++) {
        old[i] = c->stack[c->depth + i];
        slots[i] = uses[i] && old[i].where == JIT_MEM ? base + i : -1;
    }
    jit_shuffle_memory(c, map, n_out, slots, n_in, base);
    for(j = 0; j < n_out; j++) {
        i = map[j];
        v = &old[i];
        if (v->where == JIT_MEM && slots[i] != base + j) {
            jit_push_copy(c, slots[i], v->type, j == n_out - 1);
            continue;
        }
        c->stack[c->depth++] = *v;
        if (uses[i] > 1 && (v->where == JIT_REG || v->where == JIT_FREG)) {
            jit_spill(c, c->depth - 1);
            v->where = JIT_MEM;
            slots[i] = base + j;
        }
    }
}

static void jit_shuffle_op(JITCompiler *c, int op)
{
    const JSOpCode *oi = &short_opcode_info(op);

    if (op == OP_nip || op == OP_nip1)
        jit_free_entry(c, c->depth - oi->n_pop);
    jit_shuffle(c, jit_shuffles[op - OP_nip], oi->n_pop, oi->n_push);
}

/* ---- operands of the two operand stencils ---- */

typedef struct JITOperand {
    int kind; /* 0: t0 or d0, 1: slot, 2: argument, 3: constant */
    int idx;
    uint64_t k;
} JITOperand;

static JITOperand jit_get_operand(JITCompiler *c, int i, BOOL allow_const)
{
    JITVal *v = &c->stack[i];
    JITOperand r = { 1, jit_slot(c, i), 0 };

    if (v->where == JIT_FREG) {
        jit_emit(c, JIT_ST_box, 0, 0, 0);
        v->where = JIT_REG;
    }
    if (v->where == JIT_CONST && !(allow_const && v->type == JIT_T_INT))
        jit_spill(c, i);
    switch(v->where) {
    case JIT_REG:
        r.kind = 0;
        break;
    case JIT_VAR:
        r.idx = v->idx;
        break;
    case JIT_ARG:
        r.kind = 2;
        r.idx = v->idx;
        break;
    case JIT_CONST:
        r.kind = 3;
        r.k = v->k;
        break;
    }
    return r;
}

static BOOL jit_is_owned(const JITVal *v)
{
    return v->where == JIT_MEM || v->where == JIT_REG;
}

/* 'id' is the first stencil of a JIT_OPERANDS() list. 'keep' is the number of
   operands left on the stack if the operation throws. */
static JITIns *jit_emit_operands(JITCompiler *c, int id, int keep, int own)
{
    int i = c->depth - 2;
    JITOperand l, r;
    const JITExit *x;
    JITIns *ins;

    l = jit_get_operand(c, i, FALSE);
    r = jit_get_operand(c, i + 1, TRUE);
    if (l.kind == 0)
        id += r.kind - 1;
    else
        id += 4 * l.kind - 1 + r.kind;
    x = jit_exit(c, i + keep, own);
    ins = jit_emit(c, id, l.idx, r.idx, r.k);
    ins->exit = x;
    return ins;
}

static JITIns *jit_emit_binary(JITCompiler *c, int id)
{
    JITVal *v = &c->stack[c->depth - 2];
    JITIns *ins;
    int own;

    jit_spill_regs(c, 2);
    /* a constant with a reference is copied to memory */
    own = (jit_is_owned(&v[0]) || v[0].where == JIT_CONST) * JIT_OWN_LEFT |
        (jit_is_owned(&v[1]) || v[1].where == JIT_CONST) * JIT_OWN_RIGHT;
    ins = jit_emit_operands(c, id, 0, own);
    c->depth -= 2;
    return ins;
}

static BOOL jit_is_double_operand(const JITVal *v)
{
    return v->type == JIT_T_DOUBLE ||
        (v->type == JIT_T_INT && v->where == JIT_CONST);
}

static JITOperand jit_get_double_operand(JITCompiler *c, int i, BOOL is_right)
{
    JITVal *v = &c->stack[i];
    JITOperand r = { 1, jit_slot(c, i), 0 };
    JSFloat64Union u;

    if (v->where == JIT_CONST) {
        jit_get_number(v->k, &u.d);
        v->k = __JS_NewFloat64(c->ctx, u.d);
        v->type = JIT_T_DOUBLE;
        if (is_right) {
            r.kind = 3;
            r.k = u.u64;
            return r;
        }
    }
    if (v->where == JIT_CONST || v->where == JIT_ARG)
        jit_spill(c, i);
    if (v->where == JIT_REG) {
        jit_emit(c, JIT_ST_unbox, 0, 0, 0);
        v->where = JIT_FREG;
    }
    if (v->where == JIT_FREG)
        r.kind = 0;
    else if (v->where == JIT_VAR)
        r.idx = v->idx;
    return r;
}

/* 'id' is the first stencil of a JIT_DOUBLE_OPERANDS() list */
static void jit_emit_double(JITCompiler *c, int id)
{
    int i = c->depth - 2;
    JITOperand l, r;

    jit_spill_regs(c, 2);
    l = jit_get_double_operand(c, i, FALSE);
    r = jit_get_double_operand(c, i + 1, TRUE);
    if (l.kind == 0)
        id += (r.kind == 3);
    else
        id += r.kind == 3 ? 4 : 2 + r.kind;
    jit_emit(c, id, l.idx, r.idx, r.k);
    c->depth -= 2;
    jit_push(c, JIT_FREG, JIT_T_DOUBLE);
}

/* ---- arithmetic ---- */

static int jit_result_type(int op, int t1, int t2)
{
    int t = t1 | t2;

    switch(op) {
    case OP_or:
    case OP_and:
    case OP_xor:
    case OP_shl:
    case OP_sar:
        return JIT_T_INT | (t & JIT_T_OTHER);
    case OP_shr:
        return JIT_T_NUMBER;
    case OP_add:
    case OP_add_loc:
    case OP_sub:
    case OP_mul:
        if (!(t & ~JIT_T_NUMBER) && (t1 == JIT_T_DOUBLE || t2 == JIT_T_DOUBLE))
            return JIT_T_DOUBLE;
        break;
    }
    return JIT_T_NUMBER | (t & JIT_T_OTHER);
}

static BOOL jit_try_double(JITCompiler *c)
{
    JITVal *v = &c->stack[c->depth - 2];
    int id;

    if (!jit_is_double_operand(&v[0]) || !jit_is_double_operand(&v[1]) ||
        (v[0].where == JIT_CONST && v[1].where == JIT_CONST))
        return FALSE;
    switch(c->op) {
    case OP_add:
    case OP_add_loc:
        id = JIT_ST_dadd_DV;
        break;
    case OP_sub:
        id = JIT_ST_dsub_DV;
        break;
    case OP_mul:
        id = JIT_ST_dmul_DV;
        break;
    case OP_div:
        id = JIT_ST_ddiv_DV;
        break;
    default:
        return FALSE;
    }
    jit_emit_double(c, id);
    return TRUE;
}

/* 'type' is the type of the results */
static void jit_helper(JITCompiler *c, JITHelper *fn, int n_pop, int n_push,
                       int type)
{
    const JITExit *x;
    int i;

    jit_spill_regs(c, 0);
    for(i = c->depth - n_pop; i < c->depth; i++)
        jit_spill(c, i);
    x = jit_exit(c, c->depth, 0);
    jit_emit(c, JIT_ST_helper, 0, 0, (uintptr_t)fn)->exit = x;
    c->depth -= n_pop;
    while (n_push-- > 0)
        jit_push(c, JIT_MEM, type);
}

static BOOL jit_binary(JITCompiler *c)
{
    static const uint16_t ids[] = {
        [OP_add - OP_mul] = JIT_ST_add_RV,
        [OP_sub - OP_mul] = JIT_ST_sub_RV,
        [OP_mul - OP_mul] = JIT_ST_mul_RV,
        [OP_shl - OP_mul] = JIT_ST_shl_RV,
        [OP_sar - OP_mul] = JIT_ST_sar_RV,
        [OP_shr - OP_mul] = JIT_ST_shr_RV,
        [OP_and - OP_mul] = JIT_ST_and_RV,
        [OP_xor - OP_mul] = JIT_ST_xor_RV,
        [OP_or - OP_mul] = JIT_ST_or_RV,
    };
    JITVal *v = &c->stack[c->depth - 2];
    int op = c->op == OP_add_loc ? OP_add : c->op;
    int type = jit_result_type(op, v[0].type, v[1].type);

    if (jit_try_double(c))
        return TRUE;
    if (op == OP_div || op == OP_mod || op == OP_pow) {
        jit_helper(c, jit_op_arith, 2, 1, type);
        return TRUE;
    }
    /* x | 0 is only a conversion to int32 */
    if (op == OP_or && v[0].type == JIT_T_INT && v[1].where == JIT_CONST &&
        v[1].k == JS_MKVAL(JS_TAG_INT, 0)) {
        c->depth--;
        return TRUE;
    }
    jit_emit_binary(c, ids[op - OP_mul]);
    jit_push(c, JIT_REG, type);
    return TRUE;
}

/* ---- local variables and arguments ---- */

static void jit_get_local(JITCompiler *c, int where)
{
    int type = *jit_type_of(c, where, c->arg) & ~JIT_T_UNINIT;

    jit_push(c, where, type ? type : JIT_T_SMALL)->idx = c->arg;
    if (jit_is_captured(c, where, c->arg))
        jit_load_top(c);
}

/* the variable is about to change: the stack entries that stand for its
   current value need a copy. 'n' top entries are left alone. */
static void jit_unalias(JITCompiler *c, int where, int idx, int n)
{
    int i;

    for(i = 0; i < c->depth - n; i++) {
        if (c->stack[i].where == where && c->stack[i].idx == idx)
            jit_spill(c, i);
    }
}

/* move the top entry to a variable */
static void jit_put_local(JITCompiler *c, int where, int idx)
{
    JITVal *v = &c->stack[c->depth - 1];
    uint8_t *ptype = jit_type_of(c, where, idx);
    BOOL free_old = (*ptype & JIT_T_OTHER) != 0;

    if (v->where == where && v->idx == idx) {
        c->depth--;
        return;
    }
    jit_unalias(c, where, idx, 1);
    if (where == JIT_VAR && !free_old && v->where == JIT_FREG) {
        jit_emit(c, JIT_ST_st_V_D, idx, 0, 0);
    } else if (where == JIT_VAR && !free_old && v->where == JIT_CONST &&
               !(v->type & JIT_T_OTHER)) {
        jit_emit(c, JIT_ST_st_V_K, idx, 0, v->k);
    } else {
        jit_load_top(c);
        if (where == JIT_VAR)
            jit_emit(c, free_old ? JIT_ST_set_V_R : JIT_ST_st_V_R, idx, 0, 0);
        else
            jit_emit(c, free_old ? JIT_ST_set_A_R : JIT_ST_st_A_R, idx, 0, 0);
    }
    *ptype = v->type;
    c->depth--;
}

static void jit_check_initialized(JITCompiler *c)
{
    uint8_t *ptype = jit_type_of(c, JIT_VAR, c->arg);
    const JITExit *x;

    /* the check does not keep t0 */
    if (*ptype & JIT_T_UNINIT) {
        jit_spill_regs(c, 0);
        x = jit_exit(c, c->depth, 0);
        jit_emit(c, JIT_ST_check_V, c->arg, 0, 0)->exit = x;
        *ptype &= ~JIT_T_UNINIT;
        if (*ptype == 0)
            *ptype = JIT_T_SMALL; /* always throws */
    }
}

/* 'op' is OP_inc or OP_dec */
static void jit_inc_local(JITCompiler *c, int op, int idx)
{
    uint8_t *ptype = jit_type_of(c, JIT_VAR, idx);
    const JITExit *x;
    int delta = op == OP_inc ? 1 : -1;

    jit_unalias(c, JIT_VAR, idx, 0);
    jit_spill_regs(c, 0);
    c->op = op;
    c->arg = idx;
    x = jit_exit(c, c->depth, 0);
    jit_emit(c, JIT_ST_inc_V, idx, 0, (uint32_t)delta)->exit = x;
    *ptype = JIT_T_NUMBER | (*ptype & JIT_T_OTHER);
}

/* var += top entry */
static void jit_add_local(JITCompiler *c, int idx)
{
    int i = c->depth - 1;
    JITVal *v = &c->stack[i];

    /* a string can be extended in place */
    jit_unalias(c, JIT_VAR, idx, 1);
    if (!(v->where == JIT_VAR ||
          (v->where == JIT_CONST && v->type == JIT_T_INT)))
        jit_load_top(c);
    /* Insert the variable as left operand. The frame has no stack slot for
       the additional entry, so neither of the two may be spilled. */
    c->stack[i + 1] = *v;
    v->where = JIT_VAR;
    v->type = *jit_type_of(c, JIT_VAR, idx);
    v->idx = idx;
    c->depth++;
    jit_binary(c);
    jit_put_local(c, JIT_VAR, idx);
}

/* recognize "x++" and "x--" whose value is not used */
static BOOL jit_try_inc_statement(JITCompiler *c)
{
    JITVal *v = &c->stack[c->depth - 1];
    int op = c->op == OP_post_inc ? OP_inc : OP_dec;
    int pc = c->pc, next_pc = c->next_pc, idx = v->idx, saved_op = c->op;
    BOOL found = FALSE;

    if (v->where != JIT_VAR || c->block_at[next_pc] >= 0)
        return FALSE;
    jit_decode(c, next_pc);
    if ((c->op == OP_put_loc || c->op == OP_put_loc_check) && c->arg == idx &&
        c->block_at[c->next_pc] < 0) {
        jit_decode(c, c->next_pc);
        found = (c->op == OP_drop);
    }
    if (found) {
        c->depth--;
        jit_inc_local(c, op, idx);
    } else {
        c->pc = pc;
        c->next_pc = next_pc;
        c->op = saved_op;
        c->arg = 0;
    }
    return found;
}

static BOOL jit_op_local(JITCompiler *c)
{
    switch(c->op) {
    case OP_get_loc_check:
    case OP_get_loc_checkthis:
        jit_check_initialized(c);
        /* fall thru */
    case OP_get_loc:
        jit_get_local(c, JIT_VAR);
        break;
    case OP_get_arg:
        jit_get_local(c, JIT_ARG);
        break;
    case OP_put_loc_check:
        jit_check_initialized(c);
        /* fall thru */
    case OP_put_loc:
        jit_put_local(c, JIT_VAR, c->arg);
        break;
    case OP_put_arg:
        jit_put_local(c, JIT_ARG, c->arg);
        break;
    case OP_set_loc_check:
        jit_check_initialized(c);
        /* fall thru */
    case OP_set_loc:
        jit_put_local(c, JIT_VAR, c->arg);
        jit_get_local(c, JIT_VAR);
        break;
    case OP_set_arg:
        jit_put_local(c, JIT_ARG, c->arg);
        jit_get_local(c, JIT_ARG);
        break;
    case OP_set_loc_uninitialized:
        jit_push_const(c, JS_UNINITIALIZED);
        jit_put_local(c, JIT_VAR, c->arg);
        break;
    case OP_put_loc_check_init:
        jit_helper(c, jit_op_put_loc_check_init, 1, 0, 0);
        *jit_type_of(c, JIT_VAR, c->arg) = JIT_T_ANY;
        break;
    case OP_inc_loc:
        jit_inc_local(c, OP_inc, c->arg);
        break;
    case OP_dec_loc:
        jit_inc_local(c, OP_dec, c->arg);
        break;
    case OP_add_loc:
        jit_add_local(c, c->arg);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

/* ---- control flow ---- */

/* type of a variable or, after them, of an operand stack entry */
static uint8_t *jit_state_type(JITCompiler *c, int i)
{
    int n = c->fn.arg_count + c->fn.var_count;

    return i < n ? &c->types[i] : &c->stack[i - n].type;
}

/* record that the current state reaches the block at 'pc' */
static void jit_edge(JITCompiler *c, int pc)
{
    JITBlock *bl = &c->blocks[c->block_at[pc]];
    int i, type, n = c->fn.arg_count + c->fn.var_count + c->depth;

    if (!bl->reached) {
        bl->reached = TRUE;
        bl->depth = c->depth;
        for(i = 0; i < n; i++)
            bl->types[i] = *jit_state_type(c, i);
        c->changed = TRUE;
        return;
    }
    if (bl->depth != c->depth) {
        c->failed = TRUE;
        return;
    }
    for(i = 0; i < n; i++) {
        type = *jit_state_type(c, i);
        if (type & ~bl->types[i]) {
            bl->types[i] |= type;
            c->changed = TRUE;
        }
    }
}

/* same if nothing is known about the variables */
static void jit_edge_unknown(JITCompiler *c, int pc)
{
    uint8_t *types = c->types;

    c->types = c->unknown_types;
    jit_edge(c, pc);
    c->types = types;
}

static void jit_begin_block(JITCompiler *c, int pc)
{
    JITBlock *bl = &c->blocks[c->block_at[pc]];
    int i, n = c->fn.arg_count + c->fn.var_count;

    if (c->reachable) {
        jit_flush(c, 0);
        jit_edge(c, pc);
    }
    bl->ins = c->ins_count;
    c->reachable = bl->reached;
    if (bl->reached) {
        c->depth = 0;
        for(i = 0; i < bl->depth; i++)
            jit_push(c, JIT_MEM, bl->types[n + i]);
        memcpy(c->types, bl->types, n);
    }
}

/* jump to the block at 'pc'; the stack is already flushed */
static void jit_jump(JITCompiler *c, int pc)
{
    const JITExit *x = NULL;
    BOOL is_loop = pc <= c->pc;
    int next_pc = c->next_pc;
    JITIns *ins;

    if (is_loop) {
        c->next_pc = pc; /* the interpreter polls after the jump */
        x = jit_exit(c, c->depth, 0);
        c->next_pc = next_pc;
    }
    ins = jit_emit(c, is_loop ? JIT_ST_jump_poll : JIT_ST_jump, 0, 0, 0);
    ins->exit = x;
    ins->target = c->block_at[pc];
    jit_edge(c, pc);
}

static void jit_poll(JITCompiler *c)
{
    const JITExit *x;

    jit_flush(c, 0);
    x = jit_exit(c, c->depth, 0);
    jit_emit(c, JIT_ST_poll, 0, 0, 0)->exit = x;
}

/* if_true and if_false */
static void jit_branch(JITCompiler *c)
{
    int target = c->arg;

    if (target <= c->pc)
        jit_poll(c);
    jit_flush(c, 1);
    jit_load_top(c);
    c->depth--;
    jit_emit(c, c->op == OP_if_true ? JIT_ST_br_true : JIT_ST_br_false,
             0, 0, 0)->target = c->block_at[target];
    jit_edge(c, target);
}

/* compare the top entry with null or undefined */
static void jit_test(JITCompiler *c, int k)
{
    jit_load_top(c);
    jit_emit(c, JIT_ST_test, 0, 0, k);
    c->stack[c->depth - 1].type = JIT_T_SMALL;
}

static BOOL jit_is_nullish(const JITVal *v)
{
    return v->where == JIT_CONST && (JS_IsNull(v->k) || JS_IsUndefined(v->k));
}

/* equality with a constant that is null or undefined */
static BOOL jit_compare_nullish(JITCompiler *c)
{
    JITVal *v = &c->stack[c->depth - 2];
    int k, i = jit_is_nullish(&v[0]) ? 0 : 1;

    if (c->op < OP_eq || !jit_is_nullish(&v[i]))
        return FALSE;
    if (c->op == OP_eq || c->op == OP_neq)
        k = JIT_TEST_NULL | JIT_TEST_UNDEFINED | JIT_TEST_HTMLDDA;
    else
        k = JS_IsNull(v[i].k) ? JIT_TEST_NULL : JIT_TEST_UNDEFINED;
    if (c->op == OP_neq || c->op == OP_strict_neq)
        k |= JIT_TEST_NOT;
    if (i == 0) {
        jit_load_top(c);
        v[0] = v[1];
    }
    c->depth--;
    jit_test(c, k);
    return TRUE;
}

static BOOL jit_op_test(JITCompiler *c)
{
    int k;

    switch(c->op) {
    case OP_is_undefined:
        k = JIT_TEST_UNDEFINED;
        break;
    case OP_is_null:
        k = JIT_TEST_NULL;
        break;
    case OP_is_undefined_or_null:
        k = JIT_TEST_NULL | JIT_TEST_UNDEFINED;
        break;
    case OP_typeof_is_undefined:
        k = JIT_TEST_UNDEFINED | JIT_TEST_HTMLDDA;
        break;
    default:
        return FALSE;
    }
    jit_test(c, k);
    return TRUE;
}

static BOOL jit_compare(JITCompiler *c)
{
    static const uint16_t ids[] = {
        [OP_lt - OP_lt] = JIT_ST_br_lt_RV,
        [OP_lte - OP_lt] = JIT_ST_br_lte_RV,
        [OP_gt - OP_lt] = JIT_ST_br_gt_RV,
        [OP_gte - OP_lt] = JIT_ST_br_gte_RV,
        [OP_eq - OP_lt] = JIT_ST_br_eq_RV,
        [OP_neq - OP_lt] = JIT_ST_br_neq_RV,
        [OP_strict_eq - OP_lt] = JIT_ST_br_eq_RV,
        [OP_strict_neq - OP_lt] = JIT_ST_br_neq_RV,
    };
    JITCompiler next = *c;
    JITIns *ins;
    BOOL is_loop;

    if (jit_compare_nullish(c))
        return TRUE;
    jit_decode(&next, c->next_pc);
    is_loop = (int)next.arg <= next.pc;
    if (c->block_at[next.pc] >= 0 ||
        !(next.op == OP_if_true || (next.op == OP_if_false && !is_loop))) {
        jit_helper(c, jit_op_compare, 2, 1, JIT_T_SMALL);
        return TRUE;
    }
    jit_flush(c, 2);
    ins = jit_emit_binary(c, ids[c->op - OP_lt]);
    c->pc = next.pc;
    c->next_pc = next.next_pc;
    if (next.op == OP_if_false) {
        ins->target = c->block_at[next.arg];
        jit_edge(c, next.arg);
    } else {
        ins->target = JIT_TARGET_SKIP;
        jit_jump(c, next.arg);
    }
    return TRUE;
}

/* An exception leaves the compiled code, which is entered again at the
   handler. */
static void jit_catch(JITCompiler *c)
{
    JITVal *v;

    jit_push_const(c, JS_NewCatchOffset(c->ctx, c->arg));
    v = &c->stack[c->depth - 1];
    v->type = JIT_T_ANY; /* the handler finds the exception there */
    jit_edge_unknown(c, c->arg);
    v->type = JIT_T_CATCH;
}

/* call the code of a 'finally' block */
static void jit_gosub(JITCompiler *c)
{
    jit_push_const(c, JS_MKVAL(JS_TAG_INT, c->next_pc));
    jit_flush(c, 0);
    jit_emit(c, JIT_ST_jump, 0, 0, 0)->target = c->block_at[c->arg];
    jit_edge(c, c->arg);
    c->depth--;
    jit_edge_unknown(c, c->next_pc);
    c->reachable = FALSE;
}

/* return from a 'finally' block to the position on the stack */
static void jit_ret(JITCompiler *c)
{
    jit_flush(c, 1);
    jit_load_top(c);
    jit_emit(c, JIT_ST_jump_entry, 0, 0, 0);
    c->depth--;
    c->reachable = FALSE;
}

/* catch_offset ... value -> value */
static void jit_nip_catch(JITCompiler *c)
{
    int i, top = c->depth - 1;

    for(i = top - 1; i >= 0 && c->stack[i].type != JIT_T_CATCH; i--)
        jit_free_entry(c, i);
    if (i < 0) {
        c->failed = TRUE;
        return;
    }
    c->stack[i] = c->stack[top];
    if (c->stack[i].where == JIT_MEM)
        jit_emit(c, JIT_ST_cp_V_V, jit_slot(c, i), jit_slot(c, top), 0);
    c->depth = i + 1;
}

/* Release everything in the same order as the interpreter. The caller releases
   the arguments, except the copies. */
static void jit_return(JITCompiler *c)
{
    int i, top = c->depth - 1, moved = -1;
    JITVal *v = &c->stack[top];

    if (v->where == JIT_VAR) {
        /* take the reference of the variable */
        moved = v->idx;
        jit_spill_regs(c, 1);
        jit_emit(c, JIT_ST_ld_R_V, moved, 0, 0);
    } else {
        jit_load_top(c);
    }
    if (c->fn.var_ref_count != 0)
        jit_emit(c, JIT_ST_close_vars, 0, 0, 0);
    if (c->fn.arg_count != 0)
        jit_emit(c, JIT_ST_free_args, 0, 0, 0);
    for(i = 0; i < c->fn.var_count; i++) {
        if (i != moved && (*jit_type_of(c, JIT_VAR, i) & JIT_T_OTHER))
            jit_emit(c, JIT_ST_free_V, i, 0, 0);
    }
    for(i = 0; i < top; i++)
        jit_free_entry(c, i);
    jit_emit(c, JIT_ST_ret, 0, 0, 0);
    c->depth--;
    c->reachable = FALSE;
}

/* calls and constructor calls; the result is in t0 */
static void jit_call(JITCompiler *c)
{
    BOOL is_tail = c->op == OP_tail_call || c->op == OP_tail_call_method;
    int i, id, base = c->depth - c->arg - 2;
    const JITExit *x;
    JITIns *ins;

    if (c->op == OP_call || c->op == OP_tail_call) {
        id = JIT_ST_call;
        base++;
    } else {
        id = c->op == OP_call_constructor ? JIT_ST_call_constructor :
            JIT_ST_call_method;
    }
    jit_spill_regs(c, 0);
    for(i = base; i < c->depth; i++)
        jit_spill(c, i);
    /* the called function can change its arguments */
    for(i = c->depth - c->arg; i < c->depth; i++)
        c->stack[i].type = JIT_T_ANY;
    x = jit_exit(c, c->depth, 0);
    ins = jit_emit(c, id, 0, 0, 0);
    ins->exit = x;
    if (id == JIT_ST_call_constructor) {
        ins->target = JIT_TARGET_SKIP;
        jit_emit(c, JIT_ST_end_construct, 0, 0, 0);
    }
    if (!is_tail) {
        for(i = base; i < c->depth; i++)
            jit_free_entry(c, i);
        c->depth = base;
    }
    jit_push(c, JIT_REG, JIT_T_ANY);
    if (is_tail)
        jit_return(c);
}

static BOOL jit_op_control(JITCompiler *c)
{
    switch(c->op) {
    case OP_goto:
        jit_flush(c, 0);
        jit_jump(c, c->arg);
        c->reachable = FALSE;
        break;
    case OP_if_false:
    case OP_if_true:
        jit_branch(c);
        break;
    case OP_catch:
        jit_catch(c);
        break;
    case OP_gosub:
        jit_gosub(c);
        break;
    case OP_ret:
        jit_ret(c);
        break;
    case OP_nip_catch:
        jit_nip_catch(c);
        break;
    case OP_return_undef:
        jit_push_const(c, JS_UNDEFINED);
        /* fall thru */
    case OP_return:
        jit_return(c);
        break;
    case OP_call:
    case OP_tail_call:
    case OP_call_method:
    case OP_tail_call_method:
    case OP_call_constructor:
        jit_call(c);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

/* ---- objects ---- */

static void jit_get_field(JITCompiler *c, BOOL keep)
{
    int i = c->depth - 1, id, idx;
    JITVal *v = &c->stack[i];
    const JITExit *x;

    if (!keep && v->where != JIT_VAR && v->where != JIT_ARG)
        jit_load_top(c);
    jit_spill_regs(c, !keep);
    if (v->where == JIT_CONST)
        jit_spill(c, i);
    idx = v->where == JIT_MEM ? jit_slot(c, i) : v->idx;
    id = v->where == JIT_REG ? JIT_ST_get_field_R :
        v->where == JIT_ARG ? JIT_ST_get_field_A : JIT_ST_get_field_V;
    x = jit_exit(c, i + keep, v->where == JIT_REG ? JIT_OWN_LEFT : 0);
    jit_emit(c, id, idx, 0, (uintptr_t)jit_new_cache(c, c->arg))->exit = x;
    if (!keep)
        c->depth--;
    jit_push(c, JIT_REG, JIT_T_ANY);
}

static void jit_put_field(JITCompiler *c)
{
    int i = c->depth - 2;
    JITVal *v = &c->stack[i];
    BOOL is_mem;
    const JITExit *x;

    jit_spill_regs(c, 1);
    if (v->where == JIT_CONST)
        jit_spill(c, i);
    jit_load_top(c);
    is_mem = v->where == JIT_MEM;
    /* an object in memory is still on the stack if an exception occurs */
    x = jit_exit(c, i + is_mem, 0);
    jit_emit(c, v->where == JIT_ARG ? JIT_ST_put_field_A : JIT_ST_put_field_V,
             is_mem ? jit_slot(c, i) : v->idx, 0,
             (uintptr_t)jit_new_cache(c, c->arg))->exit = x;
    if (is_mem)
        jit_emit(c, JIT_ST_free_V, jit_slot(c, i), 0, 0);
    c->depth -= 2;
}

/* obj val -> obj */
static void jit_define_field(JITCompiler *c)
{
    int i = c->depth - 2;
    const JITExit *x;

    jit_spill(c, i);
    jit_spill_regs(c, 1);
    jit_load_top(c);
    x = jit_exit(c, i + 1, 0);
    jit_emit(c, JIT_ST_define_field, jit_slot(c, i), 0,
             (uintptr_t)jit_new_cache(c, c->arg))->exit = x;
    c->depth--;
}

static void jit_get_array_el(JITCompiler *c, BOOL keep)
{
    int i = c->depth - 2;
    JITVal *v = &c->stack[i];
    BOOL is_mem;
    int own;

    jit_spill_regs(c, keep ? 1 : 2);
    if (v->where == JIT_CONST)
        jit_spill(c, i);
    is_mem = v->where == JIT_MEM;
    own = (v->where == JIT_REG) * JIT_OWN_LEFT |
        (jit_is_owned(&v[1]) || v[1].where == JIT_CONST) * JIT_OWN_RIGHT;
    jit_emit_operands(c, JIT_ST_get_el_RV, keep || is_mem, own);
    if (is_mem && !keep)
        jit_emit(c, JIT_ST_free_V, jit_slot(c, i), 0, 0);
    c->depth -= 2 - keep;
    jit_push(c, JIT_REG, JIT_T_ANY);
}

/* obj prop -> obj prop value */
static void jit_get_array_el3(JITCompiler *c)
{
    JITVal *v = &c->stack[c->depth - 2];

    jit_spill_regs(c, 0);
    if (v[0].where == JIT_CONST)
        jit_spill(c, c->depth - 2);
    /* the slow path may convert it in its slot */
    if (v[1].type != JIT_T_INT)
        jit_spill(c, c->depth - 1);
    jit_emit_operands(c, JIT_ST_get_el_RV, 2, 0);
    if (v[1].type != JIT_T_INT)
        v[1].type = JIT_T_ANY;
    jit_push(c, JIT_REG, JIT_T_ANY);
}

static void jit_put_array_el(JITCompiler *c)
{
    int i = c->depth - 3;
    JITVal *v = &c->stack[i];
    JITOperand obj, prop;
    BOOL is_mem;
    const JITExit *x;
    JITIns *ins;

    jit_spill_regs(c, 1);
    obj = jit_get_operand(c, i, FALSE);
    prop = jit_get_operand(c, i + 1, TRUE);
    jit_load_top(c);
    is_mem = v->where == JIT_MEM;
    x = jit_exit(c, i + is_mem, jit_is_owned(&v[1]) ? JIT_OWN_RIGHT : 0);
    ins = jit_emit(c, JIT_ST_put_el_VV + 3 * (obj.kind - 1) + prop.kind - 1,
                   obj.idx, prop.idx, prop.k);
    ins->exit = x;
    if (is_mem)
        jit_emit(c, JIT_ST_free_V, jit_slot(c, i), 0, 0);
    c->depth -= 3;
}

static BOOL jit_op_property(JITCompiler *c)
{
    switch(c->op) {
    case OP_get_field:
        jit_get_field(c, FALSE);
        break;
    case OP_get_field2:
        jit_get_field(c, TRUE);
        break;
    case OP_put_field:
        jit_put_field(c);
        break;
    case OP_define_field:
        jit_define_field(c);
        break;
    case OP_get_array_el:
        jit_get_array_el(c, FALSE);
        break;
    case OP_get_array_el2:
        jit_get_array_el(c, TRUE);
        break;
    case OP_get_array_el3:
        jit_get_array_el3(c);
        break;
    case OP_put_array_el:
        jit_put_array_el(c);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

/* ---- other values ---- */

static void jit_put_var(JITCompiler *c)
{
    const JITExit *x;

    jit_load_top(c);
    x = jit_exit(c, c->depth - 1, 0);
    jit_emit(c, JIT_ST_put_var, c->arg, 0, 0)->exit = x;
    c->depth--;
}

static void jit_get_var(JITCompiler *c)
{
    const JITExit *x;

    jit_spill_regs(c, 0);
    x = jit_exit(c, c->depth, 0);
    jit_emit(c, JIT_ST_get_var, c->arg, 0, 0)->exit = x;
    jit_push(c, JIT_REG, JIT_T_ANY);
}

static void jit_push_this(JITCompiler *c)
{
    const JITExit *x;

    jit_spill_regs(c, 0);
    if (c->fn.js_mode & JS_MODE_STRICT) {
        jit_emit(c, JIT_ST_dup_this, 0, 0, 0);
        jit_push(c, JIT_REG, JIT_T_ANY);
    } else {
        x = jit_exit(c, c->depth, 0);
        jit_emit(c, JIT_ST_sloppy_this, 0, 0, 0)->exit = x;
        jit_push(c, JIT_REG, JIT_T_OTHER);
    }
}

static void jit_push_atom_value(JITCompiler *c, JSAtom atom)
{
    JSValue v;

    if (__JS_AtomIsTaggedInt(atom)) {
        jit_helper(c, jit_op_push_atom_value, 0, 1, JIT_T_ANY);
        return;
    }
    /* the bytecode keeps the string of the atom alive */
    v = JS_AtomToValue(c->ctx, atom);
    JS_FreeValue(c->ctx, v);
    jit_push_const(c, v);
}

static BOOL jit_op_constant(JITCompiler *c)
{
    switch(c->op) {
    case OP_push_i32:
        jit_push_const(c, JS_MKVAL(JS_TAG_INT, (int32_t)c->arg));
        break;
    case OP_push_const:
        jit_push_const(c, js_cload(JSValue *, c->fn.b->cpool)[c->arg]);
        break;
    case OP_push_bigint_i32:
        jit_push_const(c, __JS_NewShortBigInt(c->ctx, (int32_t)c->arg));
        break;
    case OP_push_atom_value:
        jit_push_atom_value(c, c->arg);
        break;
    case OP_push_empty_string:
        jit_push_atom_value(c, JS_ATOM_empty_string);
        break;
    case OP_undefined:
        jit_push_const(c, JS_UNDEFINED);
        break;
    case OP_null:
        jit_push_const(c, JS_NULL);
        break;
    case OP_push_false:
        jit_push_const(c, JS_FALSE);
        break;
    case OP_push_true:
        jit_push_const(c, JS_TRUE);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

static BOOL jit_op_value(JITCompiler *c)
{
    switch(c->op) {
    case OP_push_this:
        jit_push_this(c);
        break;
    case OP_get_var:
    case OP_get_var_undef:
    case OP_get_var_ref:
    case OP_get_var_ref_check:
        jit_get_var(c);
        break;
    case OP_put_var:
    case OP_put_var_init:
    case OP_put_var_ref:
    case OP_put_var_ref_check:
        jit_put_var(c);
        break;
    case OP_set_var_ref:
        jit_put_var(c);
        jit_get_var(c);
        break;
    case OP_nop:
        break;
    case OP_drop:
        jit_free_entry(c, c->depth - 1);
        c->depth--;
        break;
    default:
        if (c->op < OP_nip || c->op > OP_rot5l)
            return jit_op_constant(c);
        jit_shuffle_op(c, c->op);
        break;
    }
    return TRUE;
}

/* inc and dec of the top entry */
static void jit_inc_top(JITCompiler *c, int op)
{
    int delta = op == OP_inc ? 1 : -1, type = c->stack[c->depth - 1].type;
    const JITExit *x;

    if (!(type & ~JIT_T_NUMBER)) {
        c->op = OP_add;
        jit_push_const(c, JS_MKVAL(JS_TAG_INT, delta));
        jit_binary(c);
        return;
    }
    jit_load_top(c);
    c->op = op;
    x = jit_exit(c, c->depth - 1, 0);
    jit_emit(c, JIT_ST_inc_R, 0, 0, (uint32_t)delta)->exit = x;
    c->stack[c->depth - 1].type = JIT_T_NUMBER | (type & JIT_T_OTHER);
}

/* x -> old_x new_x */
static void jit_post_inc(JITCompiler *c)
{
    int op = c->op, type = c->stack[c->depth - 1].type;

    if (jit_try_inc_statement(c))
        return;
    if (type & ~JIT_T_NUMBER) {
        /* the old value is converted too */
        jit_helper(c, jit_op_unary, 1, 2, JIT_T_NUMBER | (type & JIT_T_OTHER));
    } else {
        jit_shuffle_op(c, OP_dup);
        jit_inc_top(c, op == OP_post_inc ? OP_inc : OP_dec);
    }
}

static BOOL jit_op_operator(JITCompiler *c)
{
    int type = c->depth > 0 ? c->stack[c->depth - 1].type : 0;

    type = JIT_T_NUMBER | (type & JIT_T_OTHER);
    switch(c->op) {
    case OP_mul: case OP_div: case OP_mod: case OP_add: case OP_sub:
    case OP_pow: case OP_shl: case OP_sar: case OP_shr:
    case OP_and: case OP_xor: case OP_or:
        return jit_binary(c);
    case OP_lt: case OP_lte: case OP_gt: case OP_gte:
    case OP_eq: case OP_neq: case OP_strict_eq: case OP_strict_neq:
        return jit_compare(c);
    case OP_post_inc:
    case OP_post_dec:
        jit_post_inc(c);
        return TRUE;
    case OP_inc:
    case OP_dec:
        jit_inc_top(c, c->op);
        return TRUE;
    case OP_neg: case OP_plus: case OP_not:
        jit_helper(c, jit_op_unary, 1, 1, type);
        return TRUE;
    case OP_lnot:
        jit_helper(c, jit_op_unary, 1, 1, JIT_T_SMALL);
        return TRUE;
    default:
        return FALSE;
    }
}

/* operations that are a call of a C function */
static BOOL jit_op_helper(JITCompiler *c)
{
    const JITHelperOp *h = &jit_helper_ops[c->op];
    const JSOpCode *oi = &short_opcode_info(c->op);
    int n_pop = oi->n_pop, n_push = oi->n_push, op = c->op;

    if (!h->fn)
        return FALSE;
    if (oi->fmt == OP_FMT_npop)
        n_pop += c->arg;
    if (op == OP_for_of_next || op == OP_copy_data_properties) {
        /* they access deeper entries, but keep them on the stack */
        jit_flush(c, 0);
        n_push -= n_pop;
        n_pop = 0;
    }
    jit_helper(c, h->fn, n_pop, n_push, h->type);
    if (op == OP_for_of_start)
        c->stack[c->depth - 1].type = JIT_T_CATCH;
    if (op == OP_throw || op == OP_throw_error)
        c->reachable = FALSE;
    return TRUE;
}

/* ---- driver ---- */

/* what JS_CallInternal() does before the first instruction */
static void jit_start_function(JITCompiler *c)
{
    c->pc = c->next_pc = 0;
    c->op = OP_nop;
    c->arg = 0;
    if (c->fn.var_count != 0)
        jit_emit(c, JIT_ST_init_vars, 0, 0, c->fn.var_count);
    if (c->fn.var_ref_count != 0)
        jit_helper(c, jit_op_init_var_refs, 0, 0, 0);
}

/* return TRUE if the current instruction stays inside the operand stack */
static BOOL jit_check_stack(const JITCompiler *c)
{
    const JSOpCode *oi = &short_opcode_info(c->op);
    int n_pop = oi->n_pop, n_push = oi->n_push, n_read;

    if (oi->fmt == OP_FMT_npop)
        n_pop += c->arg;
    n_read = n_pop;
    if (c->op == OP_for_of_next)
        n_read = 3 + c->arg;
    else if (c->op == OP_copy_data_properties)
        n_read = 1 + max_int(c->arg & 3, max_int((c->arg >> 2) & 7,
                                                 (c->arg >> 5) & 7));
    if (c->op == OP_gosub)
        n_push = 1; /* the return position */
    return c->depth >= n_read &&
        c->depth - n_pop + n_push <= c->fn.stack_size;
}

/* one pass over the bytecode */
static void jit_translate(JITCompiler *c)
{
    int pc;

    c->ins_count = 0;
    c->exit_size = 0;
    c->cache_count = 0;
    c->changed = FALSE;
    c->reachable = TRUE;
    c->depth = 0;
    memset(c->types, JIT_T_ANY, c->fn.arg_count);
    memset(c->types + c->fn.arg_count, JIT_T_SMALL, c->fn.var_count);
    jit_start_function(c);
    for(pc = 0; pc < c->fn.byte_code_len && !c->failed; pc = c->next_pc) {
        if (c->block_at[pc] >= 0)
            jit_begin_block(c, pc);
        jit_decode(c, pc);
        if (c->reachable &&
            (!jit_check_stack(c) ||
             (!jit_op_value(c) && !jit_op_local(c) && !jit_op_test(c) &&
              !jit_op_operator(c) && !jit_op_property(c) &&
              !jit_op_control(c) && !jit_op_helper(c))))
            c->failed = TRUE;
    }
    if (c->reachable)
        c->failed = TRUE;
}

static int jit_add_block(JITCompiler *c, int pc)
{
    int i = c->block_at[pc];

    if (i >= 0)
        return i;
    if (jit_grow(c, (void **)&c->blocks, sizeof(c->blocks[0]), &c->block_size,
                 c->block_count + 1))
        return -1;
    i = c->block_count++;
    memset(&c->blocks[i], 0, sizeof(c->blocks[i]));
    c->blocks[i].pc = pc;
    c->block_at[pc] = i;
    return i;
}

/* the blocks which the current instruction can reach other than by going to the
   next one */
static int jit_add_targets(JITCompiler *c)
{
    int i, pc = c->pc;

    if (short_opcode_info(c->op).fmt != OP_FMT_label)
        return 0;
    i = jit_add_block(c, c->arg);
    if (i < 0)
        return -1;
    if ((int)c->arg <= pc || c->op == OP_catch)
        c->blocks[i].is_entry = TRUE;
    if (c->op == OP_gosub) {
        i = jit_add_block(c, c->next_pc);
        if (i < 0)
            return -1;
        c->blocks[i].is_entry = TRUE;
    }
    return 0;
}

/* return TRUE if the operand of the current instruction exists */
static BOOL jit_check_operand(const JITCompiler *c)
{
    switch(short_opcode_info(c->op).fmt) {
    case OP_FMT_loc:
        return c->arg < c->fn.var_count;
    case OP_FMT_arg:
        return c->arg < c->fn.arg_count;
    case OP_FMT_var_ref:
        return c->arg < c->fn.closure_var_count;
    case OP_FMT_const:
        return c->arg < c->fn.cpool_count;
    case OP_FMT_label:
        return c->arg < c->fn.byte_code_len;
    default:
        return TRUE;
    }
}

static int jit_find_blocks(JITCompiler *c)
{
    size_t size = c->fn.arg_count + c->fn.var_count + c->fn.stack_size + 1;
    int pc, i, n = 0;

    for(pc = 0; pc <= c->fn.byte_code_len; pc++)
        c->block_at[pc] = -1;
    for(pc = 0; pc < c->fn.byte_code_len; pc = c->next_pc) {
        if (c->byte_code[pc] >= OP_COUNT)
            return -1;
        jit_decode(c, pc);
        if (c->next_pc > c->fn.byte_code_len || !jit_check_operand(c) ||
            jit_add_targets(c))
            return -1;
    }
    for(pc = 0; pc < c->fn.byte_code_len; pc = c->next_pc) {
        n += c->block_at[pc] >= 0;
        jit_decode(c, pc);
    }
    if (n != c->block_count)
        return -1; /* a jump into an instruction */
    if (c->block_count * size > jit_memory_limit(&c->fn))
        return -1;
    for(i = 0; i < c->block_count; i++) {
        c->blocks[i].types = js_trusted_mallocz(size);
        if (!c->blocks[i].types)
            return -1;
    }
    return 0;
}

static int jit_compiler_init(JITCompiler *c, JSContext *ctx,
                             const JITFunction *fn)
{
    const JSBytecodeVarDef *vardefs = js_cload(JSBytecodeVarDef *,
                                               fn->b->vardefs);
    int i, n = fn->arg_count + fn->var_count;

    memset(c, 0, sizeof(*c));
    c->ctx = ctx;
    c->fn = *fn;
    /* the longest instruction can be read at the end */
    c->byte_code = js_trusted_mallocz(fn->byte_code_len + 16);
    c->block_at = js_trusted_mallocz(sizeof(c->block_at[0]) *
                                     (fn->byte_code_len + 1));
    c->captured = js_trusted_mallocz(n + 1);
    c->types = js_trusted_mallocz(n + 1);
    c->unknown_types = js_trusted_mallocz(n + 1);
    /* one more entry for jit_add_local() */
    c->stack = js_trusted_mallocz(sizeof(c->stack[0]) * (fn->stack_size + 1));
    if (!c->byte_code || !c->block_at || !c->captured || !c->types ||
        !c->unknown_types || !c->stack)
        return -1;
    for(i = 0; i < n; i++)
        c->captured[i] = vardefs[i].is_captured;
    memcpy(c->byte_code, fn->byte_code, fn->byte_code_len);
    memset(c->unknown_types, JIT_T_UNKNOWN, n);
    return jit_find_blocks(c);
}

static void jit_compiler_free(JITCompiler *c)
{
    int i;

    for(i = 0; i < c->block_count; i++)
        js_free_rt(c->ctx->rt, c->blocks[i].types);
    js_free_rt(c->ctx->rt, c->blocks);
    js_free_rt(c->ctx->rt, c->byte_code);
    js_free_rt(c->ctx->rt, c->captured);
    js_free_rt(c->ctx->rt, c->block_at);
    js_free_rt(c->ctx->rt, c->types);
    js_free_rt(c->ctx->rt, c->unknown_types);
    js_free_rt(c->ctx->rt, c->stack);
    js_free_rt(c->ctx->rt, c->ins);
}

/* index of the instance a jump goes to */
static int jit_target_ins(const JITCompiler *c, int i)
{
    int target = c->ins[i].target;

    return target == JIT_TARGET_SKIP ? i + 2 : c->blocks[target].ins;
}

/* ---- table of handlers ---- */

#define JIT_HANDLER(name) [JIT_ST_ ## name] = jit_st_ ## name,
#define JIT_HANDLER2(op, l, r)                                          \
    [JIT_ST_ ## op ## _ ## l ## r] = jit_st_ ## op ## _ ## l ## r,
#define JIT_HANDLER_OP(op) JIT_OPERANDS(JIT_HANDLER2, op)
#define JIT_HANDLER_DOUBLE_OP(op) JIT_DOUBLE_OPERANDS(JIT_HANDLER2, op)
#define JIT_HANDLER_STORE_OP(op) JIT_STORE_OPERANDS(JIT_HANDLER2, op)

static JITFn * const jit_handlers[JIT_ST_COUNT] = {
    JIT_INT_OPS(JIT_HANDLER_OP)
    JIT_BRANCH_OPS(JIT_HANDLER_OP)
    JIT_HANDLER_OP(get_el)
    JIT_HANDLER_STORE_OP(put_el)
    JIT_DOUBLE_OPS(JIT_HANDLER_DOUBLE_OP)
    JIT_SINGLE_STENCILS(JIT_HANDLER)
};

static void jit_finish_table(JITCompiler *c)
{
    struct JSJitCode *code = c->code;
    const JITIns *ins;
    JITOp *op;
    JITEntry *e;
    int i;

    for(i = 0; i < c->ins_count; i++) {
        ins = &c->ins[i];
        op = &code->ops[i];
        op->fn = jit_handlers[ins->id];
        op->a = ins->a;
        op->b = ins->b;
        op->k = ins->k;
        op->exit = ins->exit;
        if (ins->target != JIT_TARGET_NONE)
            op->target = &code->ops[jit_target_ins(c, i)];
    }
    code->start.ip = code->ops;
    code->start.fn = code->ops[0].fn;
    for(i = 0; i < code->entry_count; i++) {
        e = &code->entries[i];
        e->ip = &code->ops[c->blocks[c->block_at[e->pc]].ins];
        e->fn = e->ip->fn;
    }
}

/* limit of the compiled code of a runtime, which does not count as memory of
   the scripts */
#define JIT_MAX_CODE_SIZE (64 << 20)

/* allocate the result once its size is known */
static struct JSJitCode *jit_new_code(JITCompiler *c)
{
    struct JSJitCode *code;
    const JITFunction *fn = &c->fn;
    size_t caches, entries, exits, ops, size;
    int i, pc, n = 0;

    for(i = 0; i < c->block_count; i++)
        n += c->blocks[i].is_entry && c->blocks[i].reached;
    caches = sizeof(*code);
    entries = caches + c->cache_count * sizeof(JITCache);
    ops = entries + n * sizeof(JITEntry);
    exits = ops + c->ins_count * sizeof(JITOp);
    size = exits + c->exit_size;
    if (c->ctx->rt->jit_code_size + size > JIT_MAX_CODE_SIZE)
        return NULL;
    code = js_trusted_mallocz(size);
    if (!code)
        return NULL;
    code->fn = *fn;
    code->size = size;
    code->cache_count = c->cache_count;
    code->caches = (JITCache *)((uint8_t *)code + caches);
    code->entries = (JITEntry *)((uint8_t *)code + entries);
    code->ops = (JITOp *)((uint8_t *)code + ops);
    code->exits = (uint8_t *)code + exits;
    code->frame_size = sizeof(JITFrame) + sizeof(JSValue) *
        (fn->var_count + fn->stack_size + fn->var_ref_count);
    code->max_frame_size = code->frame_size + sizeof(JSValue) * fn->arg_count;
    for(pc = 0; pc < fn->byte_code_len; pc++) {
        i = c->block_at[pc];
        if (i >= 0 && c->blocks[i].is_entry && c->blocks[i].reached)
            code->entries[code->entry_count++].pc = pc;
    }
    return code;
}

#define JIT_MAX_PASSES 10

/* Translate the bytecode until the types do not change any more. A type can
   need one pass per variable to get through a loop, so after a number of
   passes nothing is assumed about the variables. */
static void jit_find_types(JITCompiler *c)
{
    int i, pass, n = c->fn.arg_count + c->fn.var_count;

    for(pass = 1; ; pass++) {
        jit_translate(c);
        if (!c->changed || c->failed)
            return;
        if (pass == JIT_MAX_PASSES) {
            for(i = 0; i < c->block_count; i++)
                memset(c->blocks[i].types, JIT_T_UNKNOWN, n);
        } else if (pass == JIT_MAX_PASSES * 2) {
            c->failed = TRUE;
        }
    }
}

/* return NULL if the function cannot be compiled */
static struct JSJitCode *jit_compile1(JITCompiler *c)
{
    int i, ins_count;

    jit_find_types(c);
    if (c->failed)
        return NULL;
    c->code = jit_new_code(c);
    if (!c->code)
        return NULL;
    ins_count = c->ins_count;
    c->exit_capacity = c->exit_size;
    /* A thread that shares the heap cage can change what the bytecode refers
       to, so the last pass may differ from the one that gave the sizes. */
    jit_translate(c);
    if (c->ins_count != ins_count || c->changed)
        c->failed = TRUE;
    for(i = 0; i < c->block_count; i++) {
        if (c->blocks[i].reached && c->blocks[i].ins >= ins_count)
            c->failed = TRUE;
    }
    if (c->failed) {
        js_free_rt(c->ctx->rt, c->code);
        return NULL;
    }
    jit_finish_table(c);
    return c->code;
}

/* arguments or variables; larger functions are not worth their frame */
#define JIT_MAX_SLOTS 4096
/* limit of the compile time: most operations look at the whole operand stack */
#define JIT_MAX_WORK (64 << 20)

static BOOL jit_is_eligible(const JITFunction *fn)
{
    return fn->byte_code_len > 0 &&
        fn->var_count + fn->stack_size < JIT_MAX_SLOTS &&
        fn->arg_count < JIT_MAX_SLOTS &&
        fn->closure_var_count < JIT_MAX_SLOTS &&
        (int64_t)fn->stack_size * fn->byte_code_len < JIT_MAX_WORK;
}

/* Calls beyond the end of this stack use the C stack, so a part of the size of
   the C stack is enough to reach the recursion depth of the interpreter. */
static void jit_init_stack(JSRuntime *rt)
{
    size_t size = (rt->stack_size ? rt->stack_size : JS_DEFAULT_STACK_SIZE) / 4;

    if (rt->jit_stack)
        return;
    rt->jit_stack = js_trusted_mallocz(size);
    if (rt->jit_stack) {
        rt->jit_stack_ptr = rt->jit_stack;
        rt->jit_stack_end = rt->jit_stack + size;
    }
}

/* make room for one more entry of rt->jit_codes */
static int jit_grow_codes(JSRuntime *rt)
{
    struct JSJitCode **codes;
    uint32_t size;

    if (rt->jit_code_count < rt->jit_codes_size)
        return 0;
    size = max_int(16, rt->jit_codes_size * 2);
    codes = js_trusted_realloc(rt->jit_codes, size * sizeof(codes[0]));
    if (!codes)
        return -1;
    rt->jit_codes = codes;
    rt->jit_codes_size = size;
    return 0;
}

/* Set b->jit if the function can be compiled. It is tried only once. Return
   TRUE if the function is compiled. */
static BOOL js_jit_compile(JSContext *ctx, JSFunctionBytecode *b)
{
    JSRuntime *rt = ctx->rt;
    struct JSJitCode *code = NULL;
    JITCompiler c;
    JITFunction fn;

    if (b->jit_tried)
        return b->jit != 0;
    b->jit_tried = TRUE;
    if (rt->jit_off || b->func_kind != JS_FUNC_NORMAL)
        return FALSE;
    fn.b = b;
    fn.realm = js_ctx_get(rt, b->realm);
    fn.byte_code = js_cload(uint8_t *, b->byte_code_buf);
    fn.byte_code_len = b->byte_code_len;
    fn.arg_count = b->arg_count;
    fn.var_count = b->var_count;
    fn.stack_size = b->stack_size;
    fn.var_ref_count = b->var_ref_count;
    fn.closure_var_count = b->closure_var_count;
    fn.cpool_count = b->cpool_count;
    fn.js_mode = b->js_mode;
    if (!jit_is_eligible(&fn) || jit_grow_codes(rt))
        return FALSE;
    jit_init_stack(rt);
    if (!jit_compiler_init(&c, ctx, &fn))
        code = jit_compile1(&c);
    jit_compiler_free(&c);
    if (!code)
        return FALSE;
    code->index = rt->jit_code_count;
    rt->jit_codes[rt->jit_code_count++] = code;
    rt->jit_code_size += code->size;
    b->jit = rt->jit_code_count;
    return TRUE;
}

/* ---- interface with quickjs.c ---- */

/* The interrupt counter reached zero at the call of 'func_obj'. It also
   selects the functions to compile, because this happens mostly in the hot
   ones. */
static no_inline int js_jit_poll_call(JSContext *ctx, JSValueConst func_obj)
{
    JSObject *p;

    if (__js_poll_interrupts(ctx))
        return -1;
    if (JS_VALUE_GET_TAG(func_obj) == JS_TAG_OBJECT) {
        p = JS_VALUE_GET_OBJ(func_obj);
        if (p->class_id == JS_CLASS_BYTECODE_FUNCTION)
            js_jit_compile(ctx, js_cload(struct JSFunctionBytecode *,
                                         p->u.func.function_bytecode));
    }
    return 0;
}

/* The interrupt counter reached zero at a jump. The interpreter goes to its
   exception handler to enter the compiled code because another edge would
   cost it registers everywhere. */
static no_inline int js_jit_poll_branch(JSContext *ctx)
{
    JSRuntime *rt = ctx->rt;
    JSObject *p = JS_VALUE_GET_OBJ(rt->current_stack_frame->cur_func);

    if (__js_poll_interrupts(ctx))
        return -1;
    if (!js_jit_compile(ctx, js_cload(struct JSFunctionBytecode *,
                                      p->u.func.function_bytecode)))
        return 0;
    rt->jit_loop = TRUE;
    return -1;
}

static BOOL js_jit_has_entry(JSRuntime *rt, JSFunctionBytecode *b,
                             const uint8_t *pc)
{
    const struct JSJitCode *code = jit_get_code(rt, b);

    return jit_find_entry(code, pc - code->fn.byte_code) != NULL;
}

/* put the operand stack in the state that the exception handler expects */
static void jit_restore_stack(JSContext *ctx, const JSStackFrame *sf,
                              const JITExit *x, JSValue *stack)
{
    const JITVal *v;
    int i;

    for(i = 0; i < x->val_count; i++) {
        v = &x->vals[i];
        switch(v->where) {
        case JIT_VAR:
            stack[i] = JS_DupValue(ctx, sf->var_buf[v->idx]);
            break;
        case JIT_ARG:
            stack[i] = JS_DupValue(ctx, sf->arg_buf[v->idx]);
            break;
        case JIT_CONST:
            stack[i] = JS_DupValue(ctx, v->k);
            break;
        }
    }
}

/* Look for the handler of the current exception as the interpreter does. If
   there is none, sf->cur_sp is the end of the values to free. */
static const JITEntry *jit_find_handler(JITFrame *f)
{
    JSStackFrame *sf = f->sf;
    const struct JSJitCode *code = f->code;
    JSContext *ctx = code->fn.realm;
    JSRuntime *rt = ctx->rt;
    JSValue *stack = sf->var_buf + code->fn.var_count;
    JSValue *sp = stack + f->exit->val_count, val;

    jit_restore_stack(ctx, sf, f->exit, stack);
    sf->cur_sp = sp;
    if (is_backtrace_needed(ctx, rt->current_exception)) {
        sf->cur_pc = f->exit->pc;
        build_backtrace(ctx, rt->current_exception, NULL, 0, 0, 0);
    }
    if (rt->current_exception_is_uncatchable)
        return NULL;
    while (sp > stack) {
        val = *--sp;
        JS_FreeValue(ctx, val);
        if (JS_VALUE_GET_TAG(val) != JS_TAG_CATCH_OFFSET)
            continue;
        if (JS_VALUE_GET_INT(val) != 0) {
            *sp = rt->current_exception;
            rt->current_exception = JS_UNINITIALIZED;
            return jit_find_entry(code, JS_VALUE_GET_INT(val));
        }
        /* enumerator: drop the next method and close it with a throw */
        JS_FreeValue(ctx, sp[-1]);
        sp--;
        JS_IteratorClose(ctx, sp[-1], TRUE);
    }
    sf->cur_sp = sp;
    return NULL;
}

/* Release the frame after an exception. Return the frame of the calling
   function or NULL if it is not compiled code. */
static JITFrame *jit_drop_frame(JSRuntime *rt, JITFrame *f)
{
    JSStackFrame *sf = f->sf;
    JSValue *pv = sf->var_buf;

    if (f->code->fn.var_ref_count != 0)
        jit_close_var_refs(rt, f);
    if (sf->arg_buf != (JSValue *)f->argv)
        pv = sf->arg_buf; /* the copy is before the variables */
    for(; pv < sf->cur_sp; pv++)
        JS_FreeValueRT(rt, *pv);
    rt->current_stack_frame = sf->prev_frame;
    if (f->caller) {
        rt->jit_stack_ptr = (uint8_t *)f;
        if (!JS_IsUndefined(f->new_target))
            JS_FreeValueRT(rt, (JSValue)f->this_obj);
    }
    return f->caller;
}

static void jit_reset_caches(JSRuntime *rt, struct JSJitCode *code)
{
    int i;

    for(i = 0; i < code->cache_count; i++)
        jit_cache_reset(rt, &code->caches[i]);
}

static no_inline void jit_release_codes(JSRuntime *rt)
{
    struct JSJitCode *code;

    while ((code = rt->jit_freed) != NULL) {
        rt->jit_freed = code->next_freed;
        rt->jit_code_size -= code->size;
        jit_reset_caches(rt, code); /* a running frame can fill them again */
        js_free_rt(rt, code);
    }
}

static JSValue jit_run_frames(JITFrame *f, const JITEntry *e)
{
    JSRuntime *rt = f->caller_ctx->rt;
    JSStackFrame *sf;

    f->caller = NULL;
    f->ret = JS_EXCEPTION;
    for(;;) {
        sf = f->sf;
        f = jit_enter(f->code->fn.realm, sf->var_buf, sf->arg_buf, f, sf,
                      e->ip, e->fn);
        if (!f->caller && !JS_IsException(f->ret)) {
            rt->current_stack_frame = f->sf->prev_frame;
            return f->ret;
        }
        while (!(e = jit_find_handler(f))) {
            f = jit_drop_frame(rt, f);
            if (!f)
                return JS_EXCEPTION;
        }
    }
}

/* run the compiled code from 'e' to the end of the function of 'f' */
static JSValue jit_run(JITFrame *f, const JITEntry *e)
{
    JSRuntime *rt = f->caller_ctx->rt;
    JSValue ret;

    rt->jit_depth++;
    ret = jit_run_frames(f, e);
    if (--rt->jit_depth == 0 && unlikely(rt->jit_freed != NULL))
        jit_release_codes(rt);
    return ret;
}

/* the interpreter runs the function 'b' and continues at 'pc' in compiled
   code */
static JSValue js_jit_run_loop(JSContext *caller_ctx, JSFunctionBytecode *b,
                               JSStackFrame *sf, JSValueConst this_obj,
                               JSValueConst new_target, int argc,
                               JSValueConst *argv, const uint8_t *pc)
{
    JSObject *p = JS_VALUE_GET_OBJ(sf->cur_func);
    JITFrame f;

    f.slow = &jit_slow_paths;
    f.sf = sf;
    f.var_refs = js_cload(JSVarRef **, p->u.func.var_refs);
    f.code = jit_get_code(caller_ctx->rt, b);
    f.caller_ctx = caller_ctx;
    f.this_obj = this_obj;
    f.new_target = new_target;
    f.argc = argc;
    f.argv = argv;
    return jit_run(&f, jit_find_entry(f.code, pc - f.code->fn.byte_code));
}

/* same as JS_CallInternal() if the function is compiled */
static JSValue js_jit_call(JSContext *caller_ctx, JSValueConst func_obj,
                           JSValueConst this_obj, JSValueConst new_target,
                           int argc, JSValue *argv, int flags)
{
    JSRuntime *rt = caller_ctx->rt;
    JSObject *p = JS_VALUE_GET_OBJ(func_obj);
    const struct JSJitCode *code =
        jit_get_code(rt, js_cload(struct JSFunctionBytecode *,
                                  p->u.func.function_bytecode));
    uint8_t *stack_ptr = rt->jit_stack_ptr;
    BOOL copy_args = argc < code->fn.arg_count ||
        (flags & JS_CALL_FLAG_COPY_ARGV);
    int size = copy_args ? code->max_frame_size : code->frame_size;
    BOOL has_room = rt->jit_stack_end - stack_ptr >= size;
    JITFrame *f;
    JSValue ret;

    if (js_check_stack_overflow(rt, has_room ? 0 : size))
        return JS_ThrowStackOverflow(caller_ctx);
    if (has_room) {
        f = (JITFrame *)stack_ptr;
        rt->jit_stack_ptr += size;
    } else {
        f = alloca(size);
    }
    jit_push_frame(caller_ctx, f, &jit_slow_paths, code, func_obj, this_obj,
                   new_target, argc, argv);
    if (copy_args && code->fn.arg_count != 0)
        jit_copy_args(caller_ctx, f);
    ret = jit_run(f, &code->start);
    /* without room the stack may have been allocated during the call */
    if (has_room)
        rt->jit_stack_ptr = stack_ptr;
    return ret;
}

/* The reference count of the function is in the cage, so it does not prove that
   no frame uses the code: it stays until no compiled code runs. */
static void js_jit_free_code(JSRuntime *rt, JSFunctionBytecode *b)
{
    struct JSJitCode *code = jit_get_code(rt, b), *last;

    if (!code)
        return;
    /* the last code takes its place */
    last = rt->jit_codes[--rt->jit_code_count];
    rt->jit_codes[code->index] = last;
    last->index = code->index;
    last->fn.b->jit = code->index + 1;
    b->jit = 0;
    jit_reset_caches(rt, code);
    code->next_freed = rt->jit_freed;
    rt->jit_freed = code;
    if (rt->jit_depth == 0)
        jit_release_codes(rt);
}

static void jit_mark_shape(JSRuntime *rt, JSShape *sh, JS_MarkFunc *mark_func)
{
    if (sh)
        mark_func(rt, &sh->header);
}

static void jit_mark_cache(JSRuntime *rt, JITCache *c, JS_MarkFunc *mark_func)
{
    int i;

    jit_mark_shape(rt, c->shape, mark_func);
    jit_mark_shape(rt, c->holder_shape, mark_func);
    for(i = 0; i < JIT_CACHE_PATH; i++)
        jit_mark_shape(rt, c->u.path[i], mark_func);
}

/* A shape keeps its prototype alive, but a cache must not do it. So the search
   for the live objects ignores the caches and js_jit_scan() handles them. */
static void js_jit_mark(JSRuntime *rt, JSFunctionBytecode *b,
                        JS_MarkFunc *mark_func)
{
    const struct JSJitCode *code = jit_get_code(rt, b);
    int i;

    if (!code || mark_func == gc_scan_incref_child)
        return;
    for(i = 0; i < code->cache_count; i++)
        jit_mark_cache(rt, &code->caches[i], mark_func);
}

static BOOL jit_is_dead_shape(const JSShape *sh)
{
    return sh && sh->proto && js_rc(js_cload(JSObject *, sh->proto))->mark;
}

static BOOL jit_is_dead_cache(const JITCache *c)
{
    int i;

    for(i = 0; i < JIT_CACHE_PATH; i++) {
        if (jit_is_dead_shape(c->u.path[i]))
            return TRUE;
    }
    return jit_is_dead_shape(c->shape) || jit_is_dead_shape(c->holder_shape);
}

/* keep a shape that is only used by caches */
static void jit_scan_shape(JSRuntime *rt, JSGCObjectHeader *h)
{
    gc_scan_incref_child(rt, h);
    if (js_rc(h)->ref_count == 1)
        mark_children(rt, h, gc_scan_incref_child);
}

/* Called when the live objects are known: their mark is 0. Restore the
   reference counts of the shapes in the caches of the live functions. The
   caches with a dead prototype come last because their shapes only stay if
   something else uses them. */
static void js_jit_scan(JSRuntime *rt)
{
    struct JSJitCode *code;
    JITCache *c;
    uint32_t n;
    int i, unused;

    for(unused = 0; unused <= 1; unused++) {
        for(n = 0; n < rt->jit_code_count; n++) {
            code = rt->jit_codes[n];
            if (js_rc(code->fn.b)->mark)
                continue;
            for(i = 0; i < code->cache_count; i++) {
                c = &code->caches[i];
                c->is_unused = jit_is_dead_cache(c);
                if (c->is_unused == unused)
                    jit_mark_cache(rt, c, unused ? gc_scan_incref_child2 :
                                   jit_scan_shape);
            }
        }
    }
}

static void js_jit_free_unused(JSRuntime *rt)
{
    struct JSJitCode *code;
    JITCache *c;
    uint32_t n;
    int i;

    for(n = 0; n < rt->jit_code_count; n++) {
        code = rt->jit_codes[n];
        for(i = 0; i < code->cache_count; i++) {
            c = &code->caches[i];
            if (c->is_unused) {
                jit_cache_reset(rt, c);
                c->fill_count = 0;
            }
        }
    }
}

/* QJS_JIT=off keeps every function in the interpreter; QJS_JIT=eager compiles
   every function when it is created */
static void js_jit_init(JSRuntime *rt)
{
    const char *env = getenv("QJS_JIT");

    if (env) {
        rt->jit_off = !strcmp(env, "off");
        rt->jit_eager = !strcmp(env, "eager");
    }
}

static void js_jit_end(JSRuntime *rt)
{
    js_free_rt(rt, rt->jit_codes);
    js_free_rt(rt, rt->jit_stack);
}
