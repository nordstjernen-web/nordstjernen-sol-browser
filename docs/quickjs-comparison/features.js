// features.js: probes language and library features; run with each engine's qjs.
var R = [];
function ok(name, fn) { var r; try { r = fn() ? 'yes' : 'no'; } catch (e) { r = 'no'; } R.push(name + '\t' + r); }
function syn(name, src) { ok(name, function () { (0, eval)(src); return true; }); }
function has(name, o, k) { ok(name, function () { return typeof o()[k] !== 'undefined'; }); }
var G = globalThis;
has('Array.prototype.findLast (ES2023)', () => Array.prototype, 'findLast');
has('Array.prototype.toSorted (ES2023)', () => Array.prototype, 'toSorted');
has('Object.groupBy (ES2024)', () => Object, 'groupBy');
has('Promise.withResolvers (ES2024)', () => Promise, 'withResolvers');
has('ArrayBuffer.prototype.resize (ES2024)', () => ArrayBuffer.prototype, 'resize');
has('ArrayBuffer.prototype.transfer (ES2024)', () => ArrayBuffer.prototype, 'transfer');
has('String.prototype.isWellFormed (ES2024)', () => String.prototype, 'isWellFormed');
has('Atomics.waitAsync (ES2024)', () => Atomics, 'waitAsync');
syn('RegExp v flag (ES2024)', '/[\p{L}--[a-z]]/v');
has('Set.prototype.union (ES2025)', () => Set.prototype, 'union');
has('Iterator helpers (ES2025)', () => Iterator.prototype, 'map');
has('Promise.try (ES2025)', () => Promise, 'try');
has('RegExp.escape (ES2025)', () => RegExp, 'escape');
has('Float16Array (ES2025)', () => G, 'Float16Array');
syn('RegExp modifiers (ES2025)', '/(?i:a)b/');
syn('RegExp duplicate named groups (ES2025)', '/(?<a>x)|(?<a>y)/');
syn('import attributes / JSON modules syntax (ES2025)', 'async function f(){ await import("x", {with:{type:"json"}}) }');
has('Array.fromAsync (ES2026)', () => Array, 'fromAsync');
has('Error.isError (ES2026)', () => Error, 'isError');
has('Math.sumPrecise (ES2026)', () => Math, 'sumPrecise');
has('Uint8Array.fromBase64 (ES2026)', () => Uint8Array, 'fromBase64');
has('Iterator.concat (ES2026)', () => Iterator, 'concat');
has('Map.prototype.getOrInsert (ES2026)', () => Map.prototype, 'getOrInsert');
has('JSON.rawJSON / parse source (ES2026)', () => JSON, 'rawJSON');
syn('using declarations (ES2026)', '{ using x = null; }');
syn('await using', '(async function(){ await using x = null; })');
has('DisposableStack', () => G, 'DisposableStack');
has('Atomics.pause', () => Atomics, 'pause');
has('Iterator.zip (stage 3)', () => Iterator, 'zip');
has('Iterator.prototype.chunks (stage 2.7)', () => Iterator.prototype, 'chunks');
has('Iterator.prototype.join', () => Iterator.prototype, 'join');
has('ArrayBuffer.prototype.transferToImmutable (stage 3)', () => ArrayBuffer.prototype, 'transferToImmutable');
has('Temporal (stage 3/4)', () => G, 'Temporal');
has('Intl (ECMA-402)', () => G, 'Intl');
has('ShadowRealm (stage 2.7)', () => G, 'ShadowRealm');
syn('decorators (stage 3)', 'class A { @(x=>x) m(){} }');
syn('import defer syntax (stage 3)', 'async function f(){ await import.defer("x") }');
has('WeakRef', () => G, 'WeakRef');
has('FinalizationRegistry', () => G, 'FinalizationRegistry');
ok('Symbols as WeakMap keys', () => { new WeakMap().set(Symbol('x'), 1); return true; });
has('Error.captureStackTrace (V8)', () => Error, 'captureStackTrace');
ok('Error.prepareStackTrace honoured (V8)', () => { var c = false; Error.prepareStackTrace = function () { c = true; return ''; }; void new Error('x').stack; delete Error.prepareStackTrace; return c; });
ok('Error.stackTraceLimit (V8)', () => typeof Error.stackTraceLimit === 'number');
ok('RegExp.$1 legacy statics', () => { /(a)/.exec('a'); return RegExp.$1 === 'a'; });
ok('Function.prototype.caller (sloppy)', () => { function a() { return a.caller; } function b() { return a(); } return b() === b; });
ok('error.stack starts with "Name: message"', () => /^Error: m/.test(new Error('m').stack));
ok('error.stack present', () => typeof new Error('m').stack === 'string');
has('performance.now (host)', () => G, 'performance');
has('queueMicrotask (host)', () => G, 'queueMicrotask');
has('navigator (host)', () => G, 'navigator');
has('DOMException (host)', () => G, 'DOMException');
ok('tail calls', () => { 'use strict'; function f(n) { return n ? f(n - 1) : 1; } try { return f(1e6) === 1; } catch (e) { return false; } });
ok('BigInt', () => typeof BigInt(1) === 'bigint');
syn('class static blocks / private in', 'class A { static #x; static { } static h(o){ return #x in o } }');
syn('top-level await in script (should be no)', 'await 1');
var msgs = [];
try { null.x; } catch (e) { msgs.push('null.x -> ' + e.message); }
try { undefinedFn(); } catch (e) { msgs.push('undefinedFn() -> ' + e.message); }
try { ({}).f(); } catch (e) { msgs.push('({}).f() -> ' + e.message); }
try { (0, eval)('let a; let a;'); } catch (e) { msgs.push('redeclare -> ' + e.message); }
print(R.join('\n')); print('MSG'); print(msgs.join('\n')); print('STACK'); print(new Error('m').stack);
