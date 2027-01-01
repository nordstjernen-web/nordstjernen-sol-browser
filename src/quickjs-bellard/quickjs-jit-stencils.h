/*
 * QuickJS JIT: stencils
 *
 * One C function per (operation, operand kinds). It reads its operands from a
 * JITOp table and tail-calls the function of the next operation.
 */

/* register state shared by all the stencils:
   t0: boxed value, d0: unboxed double. At most one of them is live. */
#define JIT_PARAMS                                                      \
    JSContext *ctx, JSValue *vars, JSValue *args, JITFrame *f,          \
    JSStackFrame *sf, const JITOp *ip, JSValue t0, double d0

#define JIT_CC __attribute__((preserve_none))
#define JIT_TAIL __attribute__((musttail)) return

typedef struct JITFrame JITFrame;
typedef struct JITExit JITExit;
typedef struct JITCache JITCache;
typedef struct JITOp JITOp;
/* returns the frame of the function in which the compiled code was left */
typedef JITFrame *JIT_CC JITFn(JIT_PARAMS);

/* operation on the memory stack; 'sp' is used as in the interpreter. On
   failure all the operands are still on the stack. */
typedef int JITHelper(JSContext *ctx, JITFrame *f, JSValue *sp,
                      const JITExit *x);

/* where the value of an operand stack entry is */
typedef enum {
    JIT_MEM,   /* in its stack slot */
    JIT_REG,   /* in t0 */
    JIT_FREG,  /* in d0 */
    JIT_VAR,   /* same value as a local variable, no reference taken */
    JIT_ARG,   /* same value as an argument, no reference taken */
    JIT_CONST, /* no reference taken */
} JITWhereEnum;

typedef struct JITVal {
    uint8_t where;
    uint8_t type;
    uint16_t idx;
    JSValue k;
} JITVal;

/* what a slow path or the interpreter needs to know about an operation */
struct JITExit {
    const uint8_t *pc; /* as in the interpreter: after the instruction */
    uint32_t arg;
    uint16_t sp;       /* slot index of the stack top before the operation */
    uint8_t op;
    uint8_t own;       /* operands to free */
    int val_count;     /* stack when leaving the compiled code */
    JITVal vals[];
};

#define JIT_OWN_LEFT  1
#define JIT_OWN_RIGHT 2

/* place where the compiled code can be entered */
typedef struct JITEntry {
    int pc;
    JITFn *fn;
    const JITOp *ip;
} JITEntry;

/* Copy of the fields of a JSFunctionBytecode that size or index memory outside
   the heap cage. The function itself is in the cage, so it is not read again. */
typedef struct JITFunction {
    JSFunctionBytecode *b;
    JSContext *realm;
    const uint8_t *byte_code;
    int byte_code_len;
    int arg_count;
    int var_count;
    int stack_size;
    int var_ref_count;
    int closure_var_count;
    int cpool_count;
    int js_mode;
} JITFunction;

/* Allocated outside the heap cage with everything it points to */
struct JSJitCode {
    JITFunction fn;
    size_t size;
    uint32_t index;               /* in JSRuntime.jit_codes */
    struct JSJitCode *next_freed; /* in JSRuntime.jit_freed */
    int frame_size; /* in bytes, starting with JITFrame */
    int max_frame_size; /* with copies of the arguments */
    JITEntry start; /* start of the function */
    int entry_count;
    int cache_count;
    /* loops, exception handlers, after 'finally'; sorted by pc */
    JITEntry *entries;
    JITCache *caches;
    uint8_t *exits;
    JITOp *ops;
};

/* slow paths; the operands are freed if x->own says so */
typedef struct JITSlowPaths {
    void (*free_value)(JSContext *ctx, JSValue v);
    JSValue (*binary)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                      JSValue a, JSValue b);
    int (*compare)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                   JSValue a, JSValue b);
    int (*to_bool)(JSContext *ctx, JSValue v);
    int (*inc_loc)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                   JSValue *pv);
    JSValue (*get_var)(JSContext *ctx, JITFrame *f, const JITExit *x);
    int (*put_var)(JSContext *ctx, JITFrame *f, const JITExit *x, JSValue val);
    JSValue (*get_field)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                         JITCache *c, JSValue obj);
    int (*put_field)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                     JITCache *c, JSValue obj, JSValue val);
    int (*define_field)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                        JITCache *c, JSValue obj, JSValue val);
    JSValue (*get_array_el)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                            JSValue obj, JSValue prop);
    int (*put_array_el)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                        JSValue obj, JSValue prop, JSValue val);
    JSValue (*inc)(JSContext *ctx, JSStackFrame *sf, const JITExit *x,
                   JSValue v);
    const JITEntry *(*find_entry)(const struct JSJitCode *code, int pc);
    int (*poll_interrupts)(JSContext *ctx);
    void (*throw_uninitialized)(JSContext *ctx, JITFrame *f, const JITExit *x);
    JSValue (*sloppy_this)(JSContext *ctx, JITFrame *f, const JITExit *x);
    JSValue (*call)(JSContext *ctx, const JITExit *x, JSValue *argv);
    JSValue (*construct)(JSContext *ctx, const JITExit *x, JSValue *argv);
    JSValue (*create_this)(JSContext *ctx, JSValueConst func,
                           JSValueConst new_target);
    void (*close_vars)(JSContext *ctx, JITFrame *f);
    void (*copy_args)(JSContext *ctx, JITFrame *f);
    void (*free_args)(JSContext *ctx, JITFrame *f);
} JITSlowPaths;

/* Frame of a compiled function. After it come the arguments if they are
   copied, the local variables, the operand stack and the references to the
   variables. */
struct JITFrame {
    const JITSlowPaths *slow;
    JSStackFrame *sf;
    JSVarRef **var_refs;
    const struct JSJitCode *code;
    JSContext *caller_ctx;
    JSValueConst this_obj; /* owned if compiled code calls a constructor */
    JSValueConst new_target;
    JSValueConst *argv; /* not always the same as sf->arg_buf */
    JITFrame *caller;   /* NULL if called from C code */
    const JITOp *ret_ip; /* where to continue in the calling function */
    JITFn *ret_fn;
    JSStackFrame own_sf; /* unused if the interpreter called the function */
    int argc;
    const JITExit *exit; /* where the compiled code was left */
    JSValue ret;
};

/* values for which the 'test' stencil returns true */
#define JIT_TEST_NULL      (1 << JS_TAG_NULL)
#define JIT_TEST_UNDEFINED (1 << JS_TAG_UNDEFINED)
#define JIT_TEST_HTMLDDA   (1 << (JS_TAG_UNDEFINED + 1))
#define JIT_TEST_NOT       (1 << (JS_TAG_UNDEFINED + 2))

/* mask and value of the flags of a property that can be read or written
   without calling a function */
#define JIT_GET_FLAGS JS_PROP_TMASK, JS_PROP_NORMAL
#define JIT_PUT_FLAGS                                                   \
    JS_PROP_TMASK | JS_PROP_WRITABLE | JS_PROP_LENGTH, JS_PROP_WRITABLE

/* maximum number of objects between the receiver and the holder */
#define JIT_CACHE_PATH 2

/* The held shapes cannot change: a hashed shape with more than one reference
   is cloned before any modification. The other shapes change in place. They
   are not held, but a property that has the right name at 'index' is always
   the right one. */
struct JITCache {
    JSShape *shape;        /* shape of the receiver, NULL if not hashed */
    JSObject *holder;      /* NULL if the receiver has the property itself,
                              otherwise kept alive by the shape before it */
    JSShape *holder_shape; /* NULL if not hashed */
    union {
        JSShape *path[JIT_CACHE_PATH]; /* load: shapes between the receiver
                                          and the holder */
        struct {
            JSShape *before, *after;
        } add; /* store: shapes of a receiver that gets the property */
    } u;
    uint32_t index;
    JSAtom atom;
    uint16_t class_id; /* of the receiver if holder != NULL */
    uint8_t path_len;
    uint8_t is_name;   /* 'atom' is not an index of an array or typed array */
    uint8_t is_unused; /* for the garbage collector */
    int fill_count;
};

struct JITOp {
    JITFn *fn;
    uint32_t a, b;        /* slot indexes */
    uint64_t k;           /* constant or pointer */
    const JITExit *exit;
    const JITOp *target;
};

/* left and right operand kinds: R: t0 (owned), V: local variable or stack
   slot, A: argument, K: int32 constant */
#define JIT_OPERANDS(X, ...)                                            \
    X(__VA_ARGS__, R, V) X(__VA_ARGS__, R, A) X(__VA_ARGS__, R, K)      \
    X(__VA_ARGS__, V, R) X(__VA_ARGS__, V, V) X(__VA_ARGS__, V, A)      \
    X(__VA_ARGS__, V, K) X(__VA_ARGS__, A, R) X(__VA_ARGS__, A, V)      \
    X(__VA_ARGS__, A, A) X(__VA_ARGS__, A, K)

/* object and property of a store; the value is in t0 */
#define JIT_STORE_OPERANDS(X, ...)                                      \
    X(__VA_ARGS__, V, V) X(__VA_ARGS__, V, A) X(__VA_ARGS__, V, K)      \
    X(__VA_ARGS__, A, V) X(__VA_ARGS__, A, A) X(__VA_ARGS__, A, K)

/* same with doubles: D: d0, V: slot known to hold a double, K: constant */
#define JIT_DOUBLE_OPERANDS(X, ...)                                     \
    X(__VA_ARGS__, D, V) X(__VA_ARGS__, D, K) X(__VA_ARGS__, V, D)      \
    X(__VA_ARGS__, V, V) X(__VA_ARGS__, V, K)

#define JIT_INT_OPS(X) X(add) X(sub) X(mul) X(or) X(and) X(xor)         \
    X(shl) X(sar) X(shr)
#define JIT_BRANCH_OPS(X) X(br_lt) X(br_lte) X(br_gt) X(br_gte)         \
    X(br_eq) X(br_neq)
#define JIT_DOUBLE_OPS(X) X(dadd) X(dsub) X(dmul) X(ddiv)
#define JIT_SINGLE_STENCILS(X)                                          \
    X(ld_R_V) X(ld_R_A) X(ld_R_K) X(dup_R_V) X(dup_R_A) X(dup_R_K)      \
    X(dup_this) X(sloppy_this) X(test)                                  \
    X(ld_D_V) X(unbox) X(box)                                           \
    X(st_V_R) X(st_V_D) X(st_V_K) X(st_A_R) X(set_V_R) X(set_A_R)       \
    X(cp_V_V) X(cp_V_A) X(dup_V_V) X(dup_V_A) X(dup_V_K) X(swap_V_V)    \
    X(free_R) X(free_V) X(check_V) X(inc_V) X(inc_R)                    \
    X(get_var) X(put_var) X(get_field_V) X(get_field_A) X(get_field_R)  \
    X(put_field_V) X(put_field_A) X(define_field)                       \
    X(br_true) X(br_false) X(jump) X(jump_poll) X(jump_entry) X(poll)   \
    X(helper) X(call) X(call_method) X(call_constructor)                \
    X(end_construct) X(init_vars) X(close_vars) X(free_args) X(ret)

#define JIT_ENUM(name) JIT_ST_ ## name,
#define JIT_ENUM2(op, l, r) JIT_ST_ ## op ## _ ## l ## r,
#define JIT_ENUM_OP(op) JIT_OPERANDS(JIT_ENUM2, op)
#define JIT_ENUM_DOUBLE_OP(op) JIT_DOUBLE_OPERANDS(JIT_ENUM2, op)
#define JIT_ENUM_STORE_OP(op) JIT_STORE_OPERANDS(JIT_ENUM2, op)

enum {
    JIT_INT_OPS(JIT_ENUM_OP)
    JIT_BRANCH_OPS(JIT_ENUM_OP)
    JIT_ENUM_OP(get_el)
    JIT_ENUM_STORE_OP(put_el)
    JIT_DOUBLE_OPS(JIT_ENUM_DOUBLE_OP)
    JIT_SINGLE_STENCILS(JIT_ENUM)
    JIT_ST_COUNT,
};

static force_inline BOOL jit_has_flags(const JSShapeProperty *prs, int mask,
                                       int flags)
{
    return (prs->flags & mask) == flags;
}

static force_inline BOOL jit_get_number(JSValue v, double *pd)
{
    int tag = JS_VALUE_GET_TAG(v);
    if (JS_TAG_IS_FLOAT64(tag))
        *pd = JS_VALUE_GET_FLOAT64(v);
    else if (tag == JS_TAG_INT)
        *pd = JS_VALUE_GET_INT(v);
    else
        return FALSE;
    return TRUE;
}

static no_inline __attribute__((noreturn)) void jit_bad_code(uint32_t idx)
{
    fprintf(stderr, "quickjs heap cage: compiled code %u does not fit its function\n", idx);
    abort();
}

/* The index is in the cage, so the code must name the function it was made
   for. Return NULL if the function is not compiled. */
static force_inline struct JSJitCode *jit_get_code(const JSRuntime *rt,
                                                   const JSFunctionBytecode *b)
{
    uint32_t idx = b->jit;

    if (idx == 0)
        return NULL;
    if (unlikely(idx > rt->jit_code_count || rt->jit_codes[idx - 1]->fn.b != b))
        jit_bad_code(idx);
    return rt->jit_codes[idx - 1];
}

/* Return the compiled code of 'func' if compiled code can enter it without
   the help of JS_CallInternal(). */
static force_inline const struct JSJitCode *jit_get_callee(JSContext *ctx,
                                                           JSValueConst func)
{
    JSRuntime *rt = ctx->rt;
    const struct JSJitCode *code;
    JSObject *p;

    if (unlikely(JS_VALUE_GET_TAG(func) != JS_TAG_OBJECT))
        return NULL;
    p = JS_VALUE_GET_OBJ(func);
    if (unlikely(p->class_id != JS_CLASS_BYTECODE_FUNCTION))
        return NULL;
    code = jit_get_code(rt, js_cload(struct JSFunctionBytecode *,
                                     p->u.func.function_bytecode));
    if (unlikely(!code ||
                 rt->jit_stack_end - rt->jit_stack_ptr < code->max_frame_size))
        return NULL;
    return code;
}

/* The compiled code initializes the variables and sf->var_refs. */
static force_inline void jit_push_frame(JSContext *ctx, JITFrame *f,
                                        const JITSlowPaths *slow,
                                        const struct JSJitCode *code,
                                        JSValueConst func,
                                        JSValueConst this_obj,
                                        JSValueConst new_target,
                                        int argc, JSValue *argv)
{
    JSRuntime *rt = ctx->rt;
    JSObject *p = JS_VALUE_GET_OBJ(func);
    JSStackFrame *sf = &f->own_sf;

    sf->prev_frame = rt->current_stack_frame;
    sf->cur_func = (JSValue)func;
    sf->arg_buf = argv;
    sf->arg_count = argc;
    sf->var_buf = (JSValue *)(f + 1);
    sf->js_mode = code->fn.js_mode;
    rt->current_stack_frame = sf;
    f->slow = slow;
    f->sf = sf;
    f->var_refs = js_cload(JSVarRef **, p->u.func.var_refs);
    f->code = code;
    f->caller_ctx = ctx;
    f->this_obj = this_obj;
    f->new_target = new_target;
    f->argc = argc;
    f->argv = (JSValueConst *)argv;
}

#define JIT_STENCIL(name) static JIT_CC JITFrame *jit_st_ ## name(JIT_PARAMS)
#define OP_A ip->a
#define OP_B ip->b
#define OP_K ip->k
#define OP_EXIT ip->exit
#define OP_RET_IP (ip + 1)
#define OP_RET_FN ip[1].fn
/* the values may depend on 'ip' */
#define JIT_GOTO_IP(new_ip, v, d) do {                                  \
        JSValue next_t0 = v;                                            \
        double next_d0 = d;                                             \
        ip = new_ip;                                                    \
        JIT_TAIL ip->fn(ctx, vars, args, f, sf, ip, next_t0, next_d0);  \
    } while (0)
#define JIT_GOTO_NEXT(v, d) JIT_GOTO_IP(ip + 1, v, d)
#define JIT_GOTO_TARGET(v, d) JIT_GOTO_IP(ip->target, v, d)

/* values of dead registers; no instruction is generated */
static force_inline JSValue jit_dead_value(void)
{
    JSValue v;
    __asm__("" : "=r"(v));
    return v;
}

static force_inline double jit_dead_double(void)
{
    double d;
#if defined(__aarch64__)
    __asm__("" : "=w"(d));
#else
    __asm__("" : "=x"(d));
#endif
    return d;
}

/* Saves the registers for the caller. A function that calls a JITFn must not
   have local variables: clang addresses a frame with a large alignment, which
   the address sanitizer needs, with x19 and does not see that x19 changes. */
static no_inline JITFrame *jit_enter(JSContext *ctx, JSValue *vars,
                                     JSValue *args, JITFrame *f,
                                     JSStackFrame *sf, const JITOp *ip,
                                     JITFn *fn)
{
    return fn(ctx, vars, args, f, sf, ip, jit_dead_value(), jit_dead_double());
}

#define JIT_NEXT() JIT_GOTO_NEXT(jit_dead_value(), jit_dead_double())
#define JIT_NEXT_R(v) JIT_GOTO_NEXT(v, jit_dead_double())
#define JIT_NEXT_D(d) JIT_GOTO_NEXT(jit_dead_value(), d)
#define JIT_NEXT_KEEP() JIT_GOTO_NEXT(t0, d0)
#define JIT_JUMP() JIT_GOTO_TARGET(jit_dead_value(), jit_dead_double())
#define JIT_LEAVE() do { f->exit = OP_EXIT; return f; } while (0)

#define JIT_L_R t0
#define JIT_L_V vars[OP_A]
#define JIT_L_A args[OP_A]
#define JIT_R_R t0
#define JIT_R_V vars[OP_B]
#define JIT_R_A args[OP_B]
#define JIT_R_K JS_MKVAL(JS_TAG_INT, (int32_t)OP_K)

static force_inline void jit_free(JSContext *ctx, JITFrame *f, JSValue v)
{
    if (JS_VALUE_HAS_REF_COUNT(v)) {
        if (unlikely(--__js_rc(JS_VALUE_GET_PTR(v))->ref_count <= 0))
            f->slow->free_value(ctx, v);
    }
}

/* int and double arithmetic */

static force_inline JSValue jit_int(int32_t v)
{
    return JS_MKVAL(JS_TAG_INT, v);
}

static force_inline JSValue jit_int_add(int32_t a, int32_t b)
{
    int32_t r;
    if (unlikely(__builtin_add_overflow(a, b, &r)))
        return __JS_NewFloat64(NULL, (double)a + b);
    return jit_int(r);
}

static force_inline JSValue jit_int_sub(int32_t a, int32_t b)
{
    int32_t r;
    if (unlikely(__builtin_sub_overflow(a, b, &r)))
        return __JS_NewFloat64(NULL, (double)a - b);
    return jit_int(r);
}

static force_inline JSValue jit_int_mul(int32_t a, int32_t b)
{
    int32_t r;
    if (unlikely(__builtin_mul_overflow(a, b, &r)))
        return __JS_NewFloat64(NULL, (double)a * b);
    if (unlikely(r == 0 && (a | b) < 0))
        return __JS_NewFloat64(NULL, -0.0);
    return jit_int(r);
}

#define JIT_DEF_ARITH(op, dop, l, r)                                    \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JSValue a = JIT_L_ ## l, b = JIT_R_ ## r;                           \
    double da, db;                                                      \
    if (likely(JS_VALUE_IS_BOTH_INT(a, b)))                             \
        JIT_NEXT_R(jit_int_ ## op(JS_VALUE_GET_INT(a),                  \
                                  JS_VALUE_GET_INT(b)));                \
    if (jit_get_number(a, &da) && jit_get_number(b, &db))               \
        JIT_NEXT_R(__JS_NewFloat64(ctx, da dop db));                    \
    a = f->slow->binary(ctx, sf, OP_EXIT, a, b);                        \
    if (unlikely(JS_IsException(a)))                                    \
        JIT_LEAVE();                                                    \
    JIT_NEXT_R(a);                                                      \
}

JIT_OPERANDS(JIT_DEF_ARITH, add, +)
JIT_OPERANDS(JIT_DEF_ARITH, sub, -)
JIT_OPERANDS(JIT_DEF_ARITH, mul, *)

#define JIT_DEF_LOGIC(op, expr, l, r)                                   \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JSValue a = JIT_L_ ## l, b = JIT_R_ ## r;                           \
    if (likely(JS_VALUE_IS_BOTH_INT(a, b))) {                           \
        uint32_t x = JS_VALUE_GET_INT(a), y = JS_VALUE_GET_INT(b);      \
        JIT_NEXT_R(expr);                                               \
    }                                                                   \
    a = f->slow->binary(ctx, sf, OP_EXIT, a, b);                        \
    if (unlikely(JS_IsException(a)))                                    \
        JIT_LEAVE();                                                    \
    JIT_NEXT_R(a);                                                      \
}

JIT_OPERANDS(JIT_DEF_LOGIC, or, jit_int(x | y))
JIT_OPERANDS(JIT_DEF_LOGIC, and, jit_int(x & y))
JIT_OPERANDS(JIT_DEF_LOGIC, xor, jit_int(x ^ y))
JIT_OPERANDS(JIT_DEF_LOGIC, shl, jit_int(x << (y & 31)))
JIT_OPERANDS(JIT_DEF_LOGIC, sar, jit_int((int32_t)x >> (y & 31)))
JIT_OPERANDS(JIT_DEF_LOGIC, shr, JS_NewUint32(ctx, x >> (y & 31)))

#define JIT_DL_D d0
#define JIT_DL_V JS_VALUE_GET_FLOAT64(vars[OP_A])
#define JIT_DR_D d0
#define JIT_DR_V JS_VALUE_GET_FLOAT64(vars[OP_B])
#define JIT_DR_K ((JSFloat64Union){ .u64 = OP_K }).d

#define JIT_DEF_DOUBLE(op, dop, l, r)                                   \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JIT_NEXT_D(JIT_DL_ ## l dop JIT_DR_ ## r);                          \
}

JIT_DOUBLE_OPERANDS(JIT_DEF_DOUBLE, dadd, +)
JIT_DOUBLE_OPERANDS(JIT_DEF_DOUBLE, dsub, -)
JIT_DOUBLE_OPERANDS(JIT_DEF_DOUBLE, dmul, *)
JIT_DOUBLE_OPERANDS(JIT_DEF_DOUBLE, ddiv, /)

/* 'is_eq': the operation is ==, !=, === or !==, which only compare the
   addresses of two objects. Continue if true, go to the target if false. */
#define JIT_DEF_BRANCH(op, cmp, is_eq, l, r)                            \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JSValue a = JIT_L_ ## l, b = JIT_R_ ## r;                           \
    double da, db;                                                      \
    int res;                                                            \
    if (likely(JS_VALUE_IS_BOTH_INT(a, b))) {                           \
        if (likely(JS_VALUE_GET_INT(a) cmp JS_VALUE_GET_INT(b)))        \
            JIT_NEXT();                                                 \
        JIT_JUMP();                                                     \
    }                                                                   \
    if (jit_get_number(a, &da) && jit_get_number(b, &db)) {             \
        res = da cmp db;                                                \
    } else if (is_eq && JS_VALUE_GET_TAG(a) == JS_TAG_OBJECT &&         \
               JS_VALUE_GET_TAG(b) == JS_TAG_OBJECT) {                  \
        int own = OP_EXIT->own;                                         \
        res = JS_VALUE_GET_PTR(a) cmp JS_VALUE_GET_PTR(b);              \
        if (own & JIT_OWN_LEFT)                                         \
            jit_free(ctx, f, a);                                        \
        if (own & JIT_OWN_RIGHT)                                        \
            jit_free(ctx, f, b);                                        \
    } else {                                                            \
        res = f->slow->compare(ctx, sf, OP_EXIT, a, b);                 \
        if (unlikely(res < 0))                                          \
            JIT_LEAVE();                                                \
    }                                                                   \
    if (res)                                                            \
        JIT_NEXT();                                                     \
    JIT_JUMP();                                                         \
}

JIT_OPERANDS(JIT_DEF_BRANCH, br_lt, <, 0)
JIT_OPERANDS(JIT_DEF_BRANCH, br_lte, <=, 0)
JIT_OPERANDS(JIT_DEF_BRANCH, br_gt, >, 0)
JIT_OPERANDS(JIT_DEF_BRANCH, br_gte, >=, 0)
JIT_OPERANDS(JIT_DEF_BRANCH, br_eq, ==, 1)
JIT_OPERANDS(JIT_DEF_BRANCH, br_neq, !=, 1)

/* compare with null or undefined; K: JIT_TEST_xxx */
JIT_STENCIL(test)
{
    uint32_t k = OP_K, tag = JS_VALUE_GET_TAG(t0);
    BOOL res = FALSE;
    if (tag <= JS_TAG_UNDEFINED)
        res = (k >> tag) & 1;
    else if (tag == JS_TAG_OBJECT && (k & JIT_TEST_HTMLDDA))
        res = JS_VALUE_GET_OBJ(t0)->is_HTMLDDA;
    jit_free(ctx, f, t0);
    JIT_NEXT_R(JS_NewBool(ctx, res != ((k & JIT_TEST_NOT) != 0)));
}

/* the object is only owned in the R case */
#define JIT_OWNED_R 1
#define JIT_OWNED_V 0
#define JIT_OWNED_A 0

#define JIT_DEF_GET_EL(op, l, r)                                        \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JSValue obj = JIT_L_ ## l, prop = JIT_R_ ## r, v;                   \
    if (likely(JS_VALUE_GET_TAG(obj) == JS_TAG_OBJECT &&                \
               JS_VALUE_GET_TAG(prop) == JS_TAG_INT)) {                 \
        JSObject *p = JS_VALUE_GET_OBJ(obj);                            \
        uint32_t idx = JS_VALUE_GET_INT(prop);                          \
        if (likely(p->class_id == JS_CLASS_ARRAY &&                     \
                   idx < p->u.array.count)) {                           \
            v = JS_DupValue(ctx, js_cload(JSValue *,                    \
                                          p->u.array.u.values)[idx]);   \
            if (JIT_OWNED_ ## l)                                        \
                jit_free(ctx, f, obj);                                  \
            JIT_NEXT_R(v);                                              \
        }                                                               \
    }                                                                   \
    v = f->slow->get_array_el(ctx, sf, OP_EXIT, obj, prop);             \
    if (unlikely(JS_IsException(v)))                                    \
        JIT_LEAVE();                                                    \
    JIT_NEXT_R(v);                                                      \
}

JIT_OPERANDS(JIT_DEF_GET_EL, get_el)

#define JIT_DEF_PUT_EL(op, l, r)                                        \
JIT_STENCIL(op ## _ ## l ## r)                                          \
{                                                                       \
    JSValue obj = JIT_L_ ## l, prop = JIT_R_ ## r, old, *pv;            \
    if (likely(JS_VALUE_GET_TAG(obj) == JS_TAG_OBJECT &&                \
               JS_VALUE_GET_TAG(prop) == JS_TAG_INT)) {                 \
        JSObject *p = JS_VALUE_GET_OBJ(obj);                            \
        uint32_t idx = JS_VALUE_GET_INT(prop);                          \
        if (likely(p->class_id == JS_CLASS_ARRAY &&                     \
                   idx < p->u.array.count)) {                           \
            pv = &js_cload(JSValue *, p->u.array.u.values)[idx];        \
            old = *pv;                                                  \
            *pv = t0;                                                   \
            jit_free(ctx, f, old);                                      \
            JIT_NEXT();                                                 \
        }                                                               \
    }                                                                   \
    if (unlikely(f->slow->put_array_el(ctx, sf, OP_EXIT, obj, prop,     \
                                       t0) < 0))                        \
        JIT_LEAVE();                                                    \
    JIT_NEXT();                                                         \
}

JIT_STORE_OPERANDS(JIT_DEF_PUT_EL, put_el)

/* moves; 'ld' and 'cp' do not touch the reference count, 'dup' takes a new
   reference, 'st' ignores the old value, 'set' frees it */

JIT_STENCIL(ld_R_V) { JIT_NEXT_R(vars[OP_A]); }
JIT_STENCIL(ld_R_A) { JIT_NEXT_R(args[OP_A]); }
JIT_STENCIL(ld_R_K) { JIT_NEXT_R(OP_K); }
JIT_STENCIL(dup_R_V) { JIT_NEXT_R(JS_DupValue(ctx, vars[OP_A])); }
JIT_STENCIL(dup_R_A) { JIT_NEXT_R(JS_DupValue(ctx, args[OP_A])); }
JIT_STENCIL(dup_R_K) { JIT_NEXT_R(JS_DupValue(ctx, OP_K)); }
JIT_STENCIL(dup_this) { JIT_NEXT_R(JS_DupValue(ctx, f->this_obj)); }
JIT_STENCIL(sloppy_this)
{
    JSValue v = f->this_obj;
    if (likely(JS_VALUE_GET_TAG(v) == JS_TAG_OBJECT))
        JIT_NEXT_R(JS_DupValue(ctx, v));
    v = f->slow->sloppy_this(ctx, f, OP_EXIT);
    if (unlikely(JS_IsException(v)))
        JIT_LEAVE();
    JIT_NEXT_R(v);
}
JIT_STENCIL(ld_D_V) { JIT_NEXT_D(JS_VALUE_GET_FLOAT64(vars[OP_A])); }
JIT_STENCIL(unbox) { JIT_NEXT_D(JS_VALUE_GET_FLOAT64(t0)); }
JIT_STENCIL(box) { JIT_NEXT_R(__JS_NewFloat64(ctx, d0)); }

JIT_STENCIL(st_V_R) { vars[OP_A] = t0; JIT_NEXT(); }
JIT_STENCIL(st_V_D) { vars[OP_A] = __JS_NewFloat64(ctx, d0); JIT_NEXT(); }
JIT_STENCIL(st_V_K) { vars[OP_A] = OP_K; JIT_NEXT_KEEP(); }
JIT_STENCIL(st_A_R) { args[OP_A] = t0; JIT_NEXT(); }

JIT_STENCIL(set_V_R)
{
    JSValue old = vars[OP_A];
    vars[OP_A] = t0;
    jit_free(ctx, f, old);
    JIT_NEXT();
}

JIT_STENCIL(set_A_R)
{
    JSValue old = args[OP_A];
    args[OP_A] = t0;
    jit_free(ctx, f, old);
    JIT_NEXT();
}

JIT_STENCIL(cp_V_V) { vars[OP_A] = vars[OP_B]; JIT_NEXT_KEEP(); }
JIT_STENCIL(cp_V_A) { vars[OP_A] = args[OP_B]; JIT_NEXT_KEEP(); }
JIT_STENCIL(dup_V_V)
{
    vars[OP_A] = JS_DupValue(ctx, vars[OP_B]);
    JIT_NEXT_KEEP();
}
JIT_STENCIL(dup_V_A)
{
    vars[OP_A] = JS_DupValue(ctx, args[OP_B]);
    JIT_NEXT_KEEP();
}
JIT_STENCIL(dup_V_K)
{
    vars[OP_A] = JS_DupValue(ctx, OP_K);
    JIT_NEXT_KEEP();
}

JIT_STENCIL(swap_V_V)
{
    JSValue v = vars[OP_A];
    vars[OP_A] = vars[OP_B];
    vars[OP_B] = v;
    JIT_NEXT_KEEP();
}

JIT_STENCIL(free_R) { jit_free(ctx, f, t0); JIT_NEXT(); }
JIT_STENCIL(free_V) { jit_free(ctx, f, vars[OP_A]); JIT_NEXT_KEEP(); }

JIT_STENCIL(check_V)
{
    if (unlikely(JS_IsUninitialized(vars[OP_A]))) {
        f->slow->throw_uninitialized(ctx, f, OP_EXIT);
        JIT_LEAVE();
    }
    JIT_NEXT();
}

/* K = 1 or -1 */
JIT_STENCIL(inc_V)
{
    JSValue v = vars[OP_A];
    int32_t r;
    if (likely(JS_VALUE_GET_TAG(v) == JS_TAG_INT &&
               !__builtin_add_overflow(JS_VALUE_GET_INT(v), (int32_t)OP_K,
                                       &r))) {
        vars[OP_A] = jit_int(r);
        JIT_NEXT();
    }
    if (unlikely(f->slow->inc_loc(ctx, sf, OP_EXIT, vars)))
        JIT_LEAVE();
    JIT_NEXT();
}

JIT_STENCIL(inc_R)
{
    int32_t r;
    JSValue v;
    if (likely(JS_VALUE_GET_TAG(t0) == JS_TAG_INT &&
               !__builtin_add_overflow(JS_VALUE_GET_INT(t0), (int32_t)OP_K,
                                       &r)))
        JIT_NEXT_R(jit_int(r));
    v = f->slow->inc(ctx, sf, OP_EXIT, t0);
    if (unlikely(JS_IsException(v)))
        JIT_LEAVE();
    JIT_NEXT_R(v);
}

JIT_STENCIL(get_var)
{
    JSValue v = *f->var_refs[OP_A]->pvalue;
    if (likely(!JS_IsUninitialized(v)))
        JIT_NEXT_R(JS_DupValue(ctx, v));
    v = f->slow->get_var(ctx, f, OP_EXIT);
    if (unlikely(JS_IsException(v)))
        JIT_LEAVE();
    JIT_NEXT_R(v);
}

JIT_STENCIL(put_var)
{
    JSVarRef *var_ref = f->var_refs[OP_A];
    JSValue *pv = var_ref->pvalue, old = *pv;
    if (likely(!JS_IsUninitialized(old) && !var_ref->is_const)) {
        *pv = t0;
        jit_free(ctx, f, old);
        JIT_NEXT();
    }
    if (unlikely(f->slow->put_var(ctx, f, OP_EXIT, t0)))
        JIT_LEAVE();
    JIT_NEXT();
}

/* 'flags' is the value of the property flags selected by 'mask' */
static force_inline JSProperty *jit_property_at(const JITCache *c, JSObject *p,
                                                int mask, int flags)
{
    JSShape *sh = js_cload(JSShape *, p->shape);
    const JSShapeProperty *prs;

    if (unlikely(c->index >= sh->prop_count))
        return NULL;
    prs = &get_shape_prop(sh)[c->index];
    if (unlikely(prs->atom != c->atom || !jit_has_flags(prs, mask, flags)))
        return NULL;
    return &js_cload(JSProperty *, p->prop)[c->index];
}

static force_inline BOOL jit_check_path(const JITCache *c)
{
    const JSShape *sh = c->shape;
    int i;

    for(i = 0; i < c->path_len; i++) {
        if (unlikely(js_cload(JSShape *, js_cload(JSObject *, sh->proto)->shape) !=
                     c->u.path[i]))
            return FALSE;
        sh = c->u.path[i];
    }
    return TRUE;
}

/* return the cached property or NULL */
static force_inline JSProperty *jit_cache_find(const JITCache *c, JSValue obj,
                                               int mask, int flags)
{
    JSObject *p;

    if (unlikely(JS_VALUE_GET_TAG(obj) != JS_TAG_OBJECT))
        return NULL;
    p = JS_VALUE_GET_OBJ(obj);
    if (likely(js_cload(JSShape *, p->shape) == c->shape)) {
        if (likely(!c->holder))
            return &js_cload(JSProperty *, p->prop)[c->index];
        /* objects of an exotic class can have the same shape */
        if (unlikely(p->class_id != c->class_id || !jit_check_path(c)))
            return NULL;
        p = c->holder;
        if (likely(js_cload(JSShape *, p->shape) == c->holder_shape))
            return &js_cload(JSProperty *, p->prop)[c->index];
    }
    return jit_property_at(c, p, mask, flags);
}

#define JIT_DEF_GET_FIELD(l)                                            \
JIT_STENCIL(get_field_ ## l)                                            \
{                                                                       \
    JITCache *c = (JITCache *)OP_K;                                     \
    JSValue obj = JIT_L_ ## l, v;                                       \
    JSProperty *pr = jit_cache_find(c, obj, JIT_GET_FLAGS);             \
    if (likely(pr != NULL)) {                                           \
        v = JS_DupValue(ctx, pr->u.value);                              \
        if (JIT_OWNED_ ## l)                                            \
            jit_free(ctx, f, obj);                                      \
        JIT_NEXT_R(v);                                                  \
    }                                                                   \
    v = f->slow->get_field(ctx, sf, OP_EXIT, c, obj);                   \
    if (unlikely(JS_IsException(v)))                                    \
        JIT_LEAVE();                                                    \
    JIT_NEXT_R(v);                                                      \
}

JIT_DEF_GET_FIELD(V)
JIT_DEF_GET_FIELD(A)
JIT_DEF_GET_FIELD(R)

#define JIT_DEF_PUT_FIELD(l)                                            \
JIT_STENCIL(put_field_ ## l)                                            \
{                                                                       \
    JITCache *c = (JITCache *)OP_K;                                     \
    JSValue obj = JIT_L_ ## l, old;                                     \
    JSProperty *pr = jit_cache_find(c, obj, JIT_PUT_FLAGS);             \
    if (likely(pr != NULL)) {                                           \
        old = pr->u.value;                                              \
        pr->u.value = t0;                                               \
        jit_free(ctx, f, old);                                          \
        JIT_NEXT();                                                     \
    }                                                                   \
    if (unlikely(f->slow->put_field(ctx, sf, OP_EXIT, c, obj, t0) < 0)) \
        JIT_LEAVE();                                                    \
    JIT_NEXT();                                                         \
}

JIT_DEF_PUT_FIELD(V)
JIT_DEF_PUT_FIELD(A)

JIT_STENCIL(define_field)
{
    if (unlikely(f->slow->define_field(ctx, sf, OP_EXIT, (JITCache *)OP_K,
                                       vars[OP_A], t0) < 0))
        JIT_LEAVE();
    JIT_NEXT();
}

/* control flow */

static force_inline int jit_to_bool(JSContext *ctx, JITFrame *f, JSValue v)
{
    if (likely((uint32_t)JS_VALUE_GET_TAG(v) <= JS_TAG_UNDEFINED))
        return JS_VALUE_GET_INT(v);
    return f->slow->to_bool(ctx, v);
}

JIT_STENCIL(br_true)
{
    if (jit_to_bool(ctx, f, t0))
        JIT_JUMP();
    JIT_NEXT();
}

JIT_STENCIL(br_false)
{
    if (jit_to_bool(ctx, f, t0))
        JIT_NEXT();
    JIT_JUMP();
}

JIT_STENCIL(jump) { JIT_JUMP(); }

JIT_STENCIL(jump_poll)
{
    if (unlikely(--ctx->interrupt_counter <= 0)) {
        if (f->slow->poll_interrupts(ctx))
            JIT_LEAVE();
    }
    JIT_JUMP();
}

JIT_STENCIL(poll)
{
    if (unlikely(--ctx->interrupt_counter <= 0)) {
        if (f->slow->poll_interrupts(ctx))
            JIT_LEAVE();
    }
    JIT_NEXT();
}

/* t0 is a bytecode position */
JIT_STENCIL(jump_entry)
{
    const JITEntry *e = f->slow->find_entry(f->code, JS_VALUE_GET_INT(t0));
    ip = e->ip;
    JIT_TAIL e->fn(ctx, vars, args, f, sf, ip, jit_dead_value(),
                   jit_dead_double());
}

JIT_STENCIL(helper)
{
    const JITExit *x = OP_EXIT;
    sf->cur_pc = x->pc;
    if (unlikely(((JITHelper *)OP_K)(ctx, f, vars + x->sp, x)))
        JIT_LEAVE();
    JIT_NEXT();
}

/* Compiled code calls compiled code without using the C stack: the frame is
   allocated on a stack of its own and has the place where to continue in the
   calling function. */
static force_inline JITFrame *jit_call_frame(JSContext *ctx, JITFrame *f,
                                             const struct JSJitCode *code,
                                             JSValueConst func,
                                             JSValueConst this_obj,
                                             JSValueConst new_target,
                                             int argc, JSValue *argv)
{
    JSRuntime *rt = ctx->rt;
    JITFrame *f1 = (JITFrame *)rt->jit_stack_ptr;

    rt->jit_stack_ptr += code->frame_size;
    jit_push_frame(ctx, f1, f->slow, code, func, this_obj, new_target, argc,
                   argv);
    f1->caller = f;
    if (unlikely(argc < code->fn.arg_count)) {
        rt->jit_stack_ptr = (uint8_t *)f1 + code->max_frame_size;
        f->slow->copy_args(ctx, f1);
    }
    return f1;
}

#define JIT_ENTER(f1, code) do {                                        \
        JSStackFrame *sf1 = &(f1)->own_sf;                              \
        (f1)->ret_ip = OP_RET_IP;                                       \
        (f1)->ret_fn = OP_RET_FN;                                       \
        ip = (code)->start.ip;                                          \
        JIT_TAIL (code)->start.fn((code)->fn.realm, sf1->var_buf,       \
                                  sf1->arg_buf, f1, sf1, ip,            \
                                  jit_dead_value(), jit_dead_double()); \
    } while (0)

/* The function and its operands stay on the stack during the call. */
#define JIT_DEF_CALL(name, this_val)                                    \
JIT_STENCIL(name)                                                       \
{                                                                       \
    const JITExit *x = OP_EXIT;                                         \
    JSValue *argv = vars + x->sp - x->arg, v;                           \
    const struct JSJitCode *code = jit_get_callee(ctx, argv[-1]);       \
    JITFrame *f1;                                                       \
    f->exit = x;                                                        \
    sf->cur_pc = x->pc;                                                 \
    if (likely(code && --ctx->interrupt_counter > 0)) {                 \
        f1 = jit_call_frame(ctx, f, code, argv[-1], this_val,           \
                            JS_UNDEFINED, x->arg, argv);                \
        JIT_ENTER(f1, code);                                            \
    }                                                                   \
    v = f->slow->call(ctx, x, argv);                                    \
    if (unlikely(JS_IsException(v)))                                    \
        return f;                                                       \
    JIT_NEXT_R(v);                                                      \
}

JIT_DEF_CALL(call, JS_UNDEFINED)
JIT_DEF_CALL(call_method, argv[-2])

/* The next instance is 'end_construct', which is skipped if the usual way is
   taken. */
JIT_STENCIL(call_constructor)
{
    const JITExit *x = OP_EXIT;
    JSValue *argv = vars + x->sp - x->arg, v;
    const struct JSJitCode *code;
    JITFrame *f1;

    f->exit = x;
    sf->cur_pc = x->pc;
    v = f->slow->create_this(ctx, argv[-2], argv[-1]);
    if (likely(!JS_IsException(v) && !JS_IsUninitialized(v))) {
        /* the property access of create_this() can run any code */
        code = jit_get_callee(ctx, argv[-2]);
        if (unlikely(!code))
            jit_bad_code(0);
        f1 = jit_call_frame(ctx, f, code, argv[-2], v, argv[-1], x->arg, argv);
        JIT_ENTER(f1, code);
    }
    if (JS_IsUninitialized(v))
        v = f->slow->construct(ctx, x, argv);
    if (unlikely(JS_IsException(v)))
        return f;
    JIT_GOTO_TARGET(v, jit_dead_double());
}

/* t0 is the result of a constructor whose frame was just released. 'this' is
   undefined if it is a derived one. */
JIT_STENCIL(end_construct)
{
    JSValue this_obj = ((JITFrame *)ctx->rt->jit_stack_ptr)->this_obj;
    if (unlikely(JS_VALUE_GET_TAG(t0) == JS_TAG_OBJECT)) {
        jit_free(ctx, f, this_obj);
        JIT_NEXT_R(t0);
    }
    jit_free(ctx, f, t0);
    JIT_NEXT_R(this_obj);
}

/* K = number of variables */
JIT_STENCIL(init_vars)
{
    int i, n = OP_K;
    for(i = 0; i < n; i++) {
        vars[i] = JS_UNDEFINED;
        __asm__ volatile(""); /* short loop: no vector instructions */
    }
    JIT_NEXT();
}

JIT_STENCIL(close_vars)
{
    f->slow->close_vars(ctx, f);
    JIT_NEXT_R(t0);
}

JIT_STENCIL(free_args)
{
    if (unlikely(args != (JSValue *)f->argv))
        f->slow->free_args(ctx, f);
    JIT_NEXT_R(t0);
}

/* the variables and the operand stack are already released */
JIT_STENCIL(ret)
{
    JSRuntime *rt = ctx->rt;
    JITFrame *caller = f->caller;
    JITFn *fn;

    if (unlikely(!caller)) {
        f->ret = t0;
        return f;
    }
    rt->jit_stack_ptr = (uint8_t *)f;
    ctx = f->caller_ctx;
    ip = f->ret_ip;
    fn = f->ret_fn;
    sf = sf->prev_frame;
    rt->current_stack_frame = sf;
    JIT_TAIL fn(ctx, sf->var_buf, sf->arg_buf, caller, sf, ip, t0,
                jit_dead_double());
}

