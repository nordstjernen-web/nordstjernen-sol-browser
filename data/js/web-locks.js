/* web-locks.js: navigator.locks (LockManager, Lock) over the engine's shared lock table. */
(function (global) {
    'use strict';

    var native = global.__ndLocks;
    try { delete global.__ndLocks; } catch (e) {}
    var navigator = global.navigator;
    if (!native || !navigator) return;

    var GRANTED = 0, UNAVAILABLE = 1;
    var INACTIVE = 1, OPAQUE = 2;
    var DOMException = global.DOMException;
    var encodeName = JSON.stringify, decodeName = JSON.parse;
    var requests = new Map();
    var lastId = 0;
    var lockStates = new WeakMap(), managerStates = new WeakMap();

    function stateOf(states, object) {
        var state = states.get(object);
        if (!state) throw new TypeError('Illegal invocation');
        return state;
    }

    function expose(name, ctor) {
        var proto = ctor.prototype;
        Object.getOwnPropertyNames(proto).forEach(function (key) {
            if (key !== 'constructor') Object.defineProperty(proto, key, { enumerable: true });
        });
        Object.defineProperty(proto, Symbol.toStringTag, { value: name, configurable: true });
        Object.defineProperty(global, name, {
            value: ctor, writable: true, configurable: true, enumerable: false
        });
    }

    class Lock {
        constructor() { throw new TypeError('Illegal constructor'); }
        get name() { return stateOf(lockStates, this).name; }
        get mode() { return stateOf(lockStates, this).mode; }
    }

    function unsupported(message) {
        return new DOMException(message, 'NotSupportedError');
    }

    function lockOptions(value) {
        if (value === undefined || value === null) value = {};
        if (typeof value !== 'object' && typeof value !== 'function')
            throw new TypeError('LockOptions must be an object');
        var ifAvailable = !!value.ifAvailable;
        var mode = value.mode;
        mode = mode === undefined ? 'exclusive' : `${mode}`;
        if (mode !== 'exclusive' && mode !== 'shared')
            throw new TypeError("'" + mode + "' is not a valid LockMode");
        var signal = value.signal;
        if (signal !== undefined && !(signal instanceof global.AbortSignal))
            throw new TypeError("LockOptions member 'signal' is not an AbortSignal");
        return { ifAvailable: ifAvailable, mode: mode, signal: signal, steal: !!value.steal };
    }

    function requireScope() {
        var scope = native.scope();
        if (scope === INACTIVE)
            throw new DOMException('The document is not active', 'InvalidStateError');
        if (scope === OPAQUE)
            throw new DOMException('Locks are denied for an opaque origin', 'SecurityError');
    }

    function validate(name, options) {
        requireScope();
        if (name[0] === '-') throw unsupported("Lock names cannot start with '-'");
        if (options.steal && options.ifAvailable)
            throw unsupported("'steal' and 'ifAvailable' cannot be used together");
        if (options.steal && options.mode !== 'exclusive')
            throw unsupported("'steal' requires an exclusive lock");
        if (options.signal && (options.steal || options.ifAvailable))
            throw unsupported("'signal' cannot be used with 'steal' or 'ifAvailable'");
        if (options.signal) options.signal.throwIfAborted();
    }

    function stopWatching(request) {
        if (request.signal) request.signal.removeEventListener('abort', request.onabort);
    }

    function callbackResult(callback, lock) {
        return new Promise(function (resolve) { resolve(callback(lock)); });
    }

    function runWithLock(id, request) {
        var lock = Object.create(Lock.prototype);
        lockStates.set(lock, { name: request.name, mode: request.mode });
        function release() {
            if (requests.delete(id)) native.release(id, request.key);
        }
        callbackResult(request.callback, lock).then(function (value) {
            release();
            request.resolve(value);
        }, function (error) {
            release();
            request.reject(error);
        });
    }

    function deliver(id, outcome) {
        var request = requests.get(id);
        if (!request) return;
        stopWatching(request);
        if (outcome === GRANTED) {
            runWithLock(id, request);
            return;
        }
        requests.delete(id);
        if (outcome === UNAVAILABLE)
            request.resolve(callbackResult(request.callback, null));
        else
            request.reject(new DOMException(
                'The lock was stolen by another request', 'AbortError'));
    }

    function requestLock(name, options, callback) {
        return new Promise(function (resolve, reject) {
            validate(name, options);
            var id = ++lastId;
            var request = {
                name: name, key: encodeName(name), mode: options.mode, callback: callback,
                signal: options.signal, resolve: resolve, reject: reject,
                onabort: function () {
                    if (!requests.delete(id)) return;
                    stopWatching(request);
                    native.release(id, request.key);
                    reject(request.signal.reason);
                }
            };
            native.request(deliver, id, request.key, options.mode === 'shared',
                           options.ifAvailable, options.steal);
            requests.set(id, request);
            if (request.signal) request.signal.addEventListener('abort', request.onabort);
        });
    }

    class LockManager {
        constructor() { throw new TypeError('Illegal constructor'); }
        async request(name, callback) {
            stateOf(managerStates, this);
            if (arguments.length < 2)
                throw new TypeError("Failed to execute 'request' on 'LockManager': " +
                                    '2 arguments required, but only ' + arguments.length + ' present.');
            var lockName = `${name}`;
            var options = lockOptions(arguments.length > 2 ? arguments[1] : undefined);
            var granted = arguments.length > 2 ? arguments[2] : callback;
            if (typeof granted !== 'function')
                throw new TypeError("Failed to execute 'request' on 'LockManager': " +
                                    'the callback is not a function');
            return requestLock(lockName, options, granted);
        }
        async query() {
            stateOf(managerStates, this);
            requireScope();
            var snapshot = { held: [], pending: [] };
            native.query().forEach(function (row) {
                snapshot[row[0] ? 'held' : 'pending'].push({
                    clientId: row[3], mode: row[2] ? 'shared' : 'exclusive', name: decodeName(row[1])
                });
            });
            return snapshot;
        }
    }

    expose('Lock', Lock);
    expose('LockManager', LockManager);
    var manager = Object.create(LockManager.prototype);
    managerStates.set(manager, {});
    if (typeof global.Navigator === 'function') {
        var accessor = {
            get locks() {
                if (this !== navigator) throw new TypeError('Illegal invocation');
                return manager;
            }
        };
        Object.defineProperty(global.Navigator.prototype, 'locks', {
            get: Object.getOwnPropertyDescriptor(accessor, 'locks').get,
            enumerable: true, configurable: true
        });
    } else {
        Object.defineProperty(navigator, 'locks', {
            value: manager, enumerable: true, configurable: true
        });
    }
})(typeof globalThis !== 'undefined' ? globalThis : this);
