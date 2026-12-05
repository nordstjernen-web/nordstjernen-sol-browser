/* startup.c: times runtime + context creation and a small eval against either engine's library. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "quickjs.h"
static double now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; }
int main(void) {
    const char *src = "var a = [1,2,3].map(function (x) { return x * 2; }); JSON.stringify({a: a});";
    int n = 2000, i; double t, best = 1e9; int rep;
    for (rep = 0; rep < 5; rep++) {
        t = now_ms();
        for (i = 0; i < n; i++) {
            JSRuntime *rt = JS_NewRuntime();
            JSContext *ctx = JS_NewContext(rt);
            JSValue v = JS_Eval(ctx, src, strlen(src), "<s>", JS_EVAL_TYPE_GLOBAL);
            JS_FreeValue(ctx, v);
            JS_FreeContext(ctx);
            JS_FreeRuntime(rt);
        }
        t = (now_ms() - t) / n;
        if (t < best) best = t;
    }
    printf("%.1f us per runtime+context+small eval\n", best * 1000);
    return 0;
}
