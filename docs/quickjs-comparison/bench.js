// bench.js: portable micro-benchmarks, best of five per kernel; run with each engine's qjs.
var now = function () { return performance.now(); };
var results = [];
function bench(name, fn) {
    var best = Infinity, r;
    for (var i = 0; i < 5; i++) { var t = now(); r = fn(); t = now() - t; if (t < best) best = t; }
    results.push(name + '\t' + best.toFixed(1) + '\t' + String(r).slice(0, 24));
}
bench('calls: fib(30)', function () { function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); } return fib(30); });
bench('integer loop', function () { var s = 0; for (var i = 0; i < 2e7; i++) s = (s + i * 7) | 0; return s; });
bench('float math', function () { var s = 0; for (var i = 1; i < 3e6; i++) s += Math.sqrt(i) * Math.sin(i) / i; return s.toFixed(6); });
bench('objects: alloc + property access', function () {
    class P { constructor(x, y) { this.x = x; this.y = y; } add(o) { return new P(this.x + o.x, this.y + o.y); } }
    var a = new P(0, 0), b = new P(1, 2); for (var i = 0; i < 2e6; i++) a = a.add(b); return a.x + a.y; });
bench('arrays: push, index, sort', function () {
    var a = []; var x = 12345; for (var i = 0; i < 3e5; i++) { x = (x * 1103515245 + 12345) & 0x7fffffff; a.push(x); }
    a.sort(function (p, q) { return p - q; }); var s = 0; for (var j = 0; j < a.length; j++) s ^= a[j]; return s; });
bench('array methods: map/filter/reduce', function () {
    var a = Array.from({ length: 2e5 }, function (_, i) { return i; }); var s = 0;
    for (var k = 0; k < 10; k++) s += a.map(function (v) { return v * 2; }).filter(function (v) { return v % 3 === 0; }).reduce(function (p, v) { return p + v; }, 0);
    return s; });
bench('strings: concat, slice, indexOf', function () {
    var s = ''; for (var i = 0; i < 2e5; i++) s += 'item' + i + ';'; var n = 0, p = 0;
    while ((p = s.indexOf(';', p) + 1) > 0) n++; for (var j = 0; j < 2e5; j++) n += s.slice(j, j + 8).length; return n; });
bench('string methods: split/join/replace', function () {
    var w = []; for (var i = 0; i < 5e4; i++) w.push('word' + (i % 977)); var t = w.join(' '); var n = 0;
    for (var k = 0; k < 10; k++) n += t.split(' ').length + t.replace(/word1/g, 'W').length + t.toUpperCase().length; return n; });
bench('regexp: exec over 1 MB', function () {
    var t = ''; for (var i = 0; i < 4e4; i++) t += 'lorem ipsum 2026-12-05 dolor '; var re = /(\d{4})-(\d{2})-(\d{2})/g, m, n = 0;
    while ((m = re.exec(t))) n += m[1].length; return n; });
bench('regexp: literal scan 2 MB x20', function () { var big = 'x'.repeat(2e6) + 'needle', n = 0; for (var i = 0; i < 20; i++) n += /needle/.exec(big).index; return n; });
bench('JSON: stringify + parse', function () {
    var o = []; for (var i = 0; i < 2e4; i++) o.push({ id: i, name: 'n' + i, tags: ['a', 'b', i], v: i / 7, ok: i % 2 === 0 });
    var n = 0; for (var k = 0; k < 5; k++) { var s = JSON.stringify(o); n += JSON.parse(s).length + s.length; } return n; });
bench('Map/Set: integer keys', function () { var m = new Map(), s = new Set(), n = 0; for (var i = 0; i < 3e5; i++) { m.set(i, i); s.add(i * 3); } for (var j = 0; j < 3e5; j++) n += m.get(j) + (s.has(j) ? 1 : 0); return n; });
bench('Map/Set: string keys', function () { var m = new Map(), n = 0; for (var i = 0; i < 2e5; i++) m.set('k' + i, i); for (var j = 0; j < 2e5; j++) n += m.get('k' + j); return n; });
bench('object as dictionary', function () { var o = {}, n = 0; for (var i = 0; i < 2e5; i++) o['k' + i] = i; for (var k in o) n += o[k]; return n; });
bench('typed arrays: sieve', function () { var N = 4e6, a = new Uint8Array(N), c = 0; for (var i = 2; i < N; i++) { if (!a[i]) { c++; for (var j = i * 2; j < N; j += i) a[j] = 1; } } return c; });
bench('BigInt: 2000!', function () { var f = 1n; for (var i = 2n; i <= 2000n; i++) f *= i; return f.toString().length; });
bench('exceptions: throw/catch', function () { var n = 0; for (var i = 0; i < 2e5; i++) { try { throw new Error('e' + i); } catch (e) { n += e.message.length; } } return n; });
bench('closures', function () { function mk(k) { return function (x) { return x + k; }; } var fs = []; for (var i = 0; i < 100; i++) fs.push(mk(i)); var s = 0; for (var j = 0; j < 1e6; j++) s = fs[j % 100](s) & 0xffff; return s; });
bench('generators + for-of', function () { function* g(n) { for (var i = 0; i < n; i++) yield i; } var s = 0; for (var v of g(1e6)) s += v; return s; });
bench('destructuring + spread', function () { var s = 0; for (var i = 0; i < 5e5; i++) { var [a, b, ...r] = [i, i + 1, i + 2, i + 3]; var o = { ...{ a: a, b: b }, c: r.length }; s += o.a + o.b + o.c; } return s; });
bench('Date + toISOString', function () { var n = 0; for (var i = 0; i < 2e5; i++) n += new Date(1e12 + i * 86400000).toISOString().length; return n; });
bench('parse: eval of 500 KB source', function () { var src = ''; for (var i = 0; i < 6000; i++) src += 'function f' + i + '(a,b){ if (a>b) { return a*' + i + '+b; } else { return [a,b,"s' + i + '"].length; } }\n'; return (0, eval)(src + 'f5999(2,1)'); });
(async function () {
    var best = Infinity, r;
    for (var k = 0; k < 5; k++) { var t = now(); r = 0; for (var i = 0; i < 3e5; i++) r += await i; t = now() - t; if (t < best) best = t; }
    results.push('async: await loop\t' + best.toFixed(1) + '\t' + r);
    best = Infinity;
    for (var k2 = 0; k2 < 5; k2++) { var t2 = now(); var ps = []; for (var j = 0; j < 1e5; j++) ps.push(Promise.resolve(j).then(function (v) { return v + 1; })); r = (await Promise.all(ps)).length; t2 = now() - t2; if (t2 < best) best = t2; }
    results.push('promises: then + Promise.all\t' + best.toFixed(1) + '\t' + r);
    print(results.join('\n'));
})();
