/* indexeddb.js: IndexedDB (IDBFactory and the IDB* interfaces) of one realm over the native store. */
(function (global) {
    'use strict';

    var backend = global.__nd_idb;
    try { delete global.__nd_idb; } catch (e) {}
    if (!backend) return;

    var idl = global.__ndIdl;
    var idlBrand = idl.idlBrand;
    var idlIllegalConstructor = idl.idlIllegalConstructor;
    var idlNeed = idl.idlNeed;
    var idlNeedCtor = idl.idlNeedCtor;
    var idlExpose = idl.idlExpose;
    var idlEventHandlers = idl.idlEventHandlers;
    var idlSingletonBrand = idl.idlSingletonBrand;
    var idlHandlerState = idl.idlHandlerState;
    var idlTrustedEvent = idl.idlTrustedEvent;
    var idlDispatchTrusted = idl.idlDispatchTrusted;
    var idlEventTarget = idl.idlEventTarget;
    var idlPinTarget = idl.idlPinTarget;
    var idlDispatchPath = idl.idlDispatchPath;
    var isArrayBuffer = idl.isArrayBuffer;
    var isDate = idl.isDate;
    var newDOMStringList = global.__ndNewDOMStringList;
    var shared = global.__ndIdbShared;
    var realm = { closed: false };
    var scheduleTask = global.setTimeout;
    var EventClass = global.Event;

    function ex(name, message) {
        try { return new DOMException(message || name, name); }
        catch (e) {
            var err = new Error(message || name);
            err.name = name;
            return err;
        }
    }

    function task(fn) { scheduleTask.call(global, fn, 0); }

    function parseStoredKeyPath(s) {
        try { return JSON.parse(s); }
        catch (e) { return null; }
    }

    function storedKeyPath(v) {
        return JSON.stringify(v === undefined ? null : v);
    }

    function isView(v) {
        return typeof ArrayBuffer !== 'undefined' &&
            ArrayBuffer.isView && ArrayBuffer.isView(v);
    }

    function bytesOf(v) {
        var u;
        if (!isArrayBuffer(v) && !isView(v)) return null;
        try {
            if (isArrayBuffer(v)) u = new Uint8Array(v);
            else u = new Uint8Array(v.buffer, v.byteOffset, v.byteLength);
        } catch (detached) {
            throw ex('DataError', 'Invalid IndexedDB key');
        }
        var out = [];
        for (var i = 0; i < u.length; i++) out.push(u[i]);
        return out;
    }

    function canonKey(v, seen) {
        if (typeof v === 'number') {
            if (isNaN(v)) throw ex('DataError', 'Invalid IndexedDB key');
            if (!isFinite(v)) return { t: 'n', v: 0, inf: v > 0 ? 1 : -1 };
            return { t: 'n', v: v };
        }
        if (typeof v === 'string') return { t: 's', v: v };
        if (Array.isArray(v)) {
            if (seen.indexOf(v) >= 0) throw ex('DataError', 'Invalid IndexedDB key');
            seen.push(v);
            var a = [];
            for (var i = 0; i < v.length; i++) a.push(canonKey(v[i], seen));
            seen.pop();
            return { t: 'a', v: a };
        }
        if (isDate(v)) {
            var t = Date.prototype.getTime.call(v);
            if (!isFinite(t)) throw ex('DataError', 'Invalid IndexedDB key');
            return { t: 'd', v: t };
        }
        var b = bytesOf(v);
        if (b) return { t: 'b', v: b };
        throw ex('DataError', 'Invalid IndexedDB key');
    }

    function encodeKey(v) { return JSON.stringify(canonKey(v, [])); }

    function decodeCanon(c) {
        if (!c) return undefined;
        if (c.t === 'n') return c.inf ? c.inf * Infinity : c.v;
        if (c.t === 's') return c.v;
        if (c.t === 'd') return new Date(c.v);
        if (c.t === 'b') {
            var u = new Uint8Array(c.v.length);
            for (var i = 0; i < c.v.length; i++) u[i] = c.v[i];
            return u.buffer;
        }
        if (c.t === 'a') {
            var a = [];
            for (var j = 0; j < c.v.length; j++) a.push(decodeCanon(c.v[j]));
            return a;
        }
        return undefined;
    }

    function decodeKey(s) {
        return decodeCanon(JSON.parse(s));
    }

    function typeRank(t) {
        if (t === 'n') return 1;
        if (t === 'd') return 2;
        if (t === 's') return 3;
        if (t === 'b') return 4;
        if (t === 'a') return 5;
        return 0;
    }

    function cmpCanon(a, b) {
        var ra = typeRank(a.t), rb = typeRank(b.t);
        if (ra !== rb) return ra < rb ? -1 : 1;
        if (a.t === 'n') {
            var ai = a.inf || 0, bi = b.inf || 0;
            if (ai !== bi) return ai < bi ? -1 : 1;
        }
        if (a.t === 'n' || a.t === 'd') return a.v === b.v ? 0 : (a.v < b.v ? -1 : 1);
        if (a.t === 's') return a.v === b.v ? 0 : (a.v < b.v ? -1 : 1);
        if (a.t === 'b') {
            var n = Math.min(a.v.length, b.v.length);
            for (var i = 0; i < n; i++)
                if (a.v[i] !== b.v[i]) return a.v[i] < b.v[i] ? -1 : 1;
            return a.v.length === b.v.length ? 0 : (a.v.length < b.v.length ? -1 : 1);
        }
        if (a.t === 'a') {
            var m = Math.min(a.v.length, b.v.length);
            for (var j = 0; j < m; j++) {
                var c = cmpCanon(a.v[j], b.v[j]);
                if (c) return c;
            }
            return a.v.length === b.v.length ? 0 : (a.v.length < b.v.length ? -1 : 1);
        }
        return 0;
    }

    function compareEncoded(a, b) {
        return cmpCanon(JSON.parse(a), JSON.parse(b));
    }

    function validKey(v) {
        try { encodeKey(v); return true; }
        catch (e) { return false; }
    }

    function unsafeKeyPathPart(p) {
        return p === '__proto__' || p === 'prototype' || p === 'constructor';
    }

    function keyPathGet(v, path) {
        if (path === null || path === undefined) return undefined;
        if (Array.isArray(path)) {
            var out = [];
            for (var i = 0; i < path.length; i++) out.push(keyPathGet(v, path[i]));
            return out;
        }
        if (path === '') return v;
        var cur = v;
        var parts = String(path).split('.');
        for (var j = 0; j < parts.length; j++) {
            if (unsafeKeyPathPart(parts[j])) return undefined;
            if (cur == null || !(parts[j] in Object(cur))) return undefined;
            cur = cur[parts[j]];
        }
        return cur;
    }

    function keyPathSet(v, path, key) {
        if (!path || Array.isArray(path)) return;
        var parts = String(path).split('.');
        for (var p = 0; p < parts.length; p++)
            if (unsafeKeyPathPart(parts[p])) return;
        var cur = v;
        for (var i = 0; i < parts.length - 1; i++) {
            if (cur[parts[i]] == null || typeof cur[parts[i]] !== 'object')
                cur[parts[i]] = {};
            cur = cur[parts[i]];
        }
        cur[parts[parts.length - 1]] = key;
    }

    var requests = new WeakMap();
    var databases = new WeakMap();
    var transactions = new WeakMap();
    var objectStores = new WeakMap();
    var indexes = new WeakMap();
    var cursors = new WeakMap();
    var keyRanges = new WeakMap();
    var idbRecords = new WeakMap();
    var requestOf = idlBrand(requests);
    var databaseOf = idlBrand(databases);
    var transactionOf = idlBrand(transactions);
    var objectStoreOf = idlBrand(objectStores);
    var indexOf = idlBrand(indexes);
    var cursorOf = idlBrand(cursors);
    var keyRangeOf = idlBrand(keyRanges);
    var recordOf = idlBrand(idbRecords);
    var factoryOf;

    function inRangeEncoded(encoded, range) {
        if (!range) return true;
        var bounds = keyRanges.get(range);
        if (bounds.lowerEncoded !== null) {
            var cl = compareEncoded(encoded, bounds.lowerEncoded);
            if (cl < 0 || (cl === 0 && bounds.lowerOpen)) return false;
        }
        if (bounds.upperEncoded !== null) {
            var cu = compareEncoded(encoded, bounds.upperEncoded);
            if (cu > 0 || (cu === 0 && bounds.upperOpen)) return false;
        }
        return true;
    }

    function boundsOf(range) {
        return range ? keyRanges.get(range) : null;
    }

    function asRange(query) {
        if (query === undefined || query === null) return null;
        if (keyRanges.has(query)) return query;
        return newKeyRange(query, query, false, false);
    }

    function oneOf(value, allowed, iface, member, attribute) {
        value = String(value);
        if (allowed.indexOf(value) >= 0) return value;
        throw new TypeError("Failed to execute '" + member + "' on '" + iface + "': The " +
                            attribute + " provided ('" + value + "') is not one of " +
                            allowed.map(function (v) { return "'" + v + "'"; }).join(', ') + '.');
    }

    function newRequest(proto, source, tx) {
        var req = Object.create(proto);
        requests.set(req, idlHandlerState({
            result: undefined, error: null, source: source || null,
            transaction: tx || null, readyState: 'pending'
        }));
        return req;
    }

    function bubbleEvent(event, target, parents) {
        idlPinTarget(event, target);
        return idlDispatchPath(event, [target].concat(parents));
    }

    function transactionParents(tx) {
        return tx ? [tx, transactions.get(tx).db] : [];
    }

    function succeed(req, result, event) {
        var s = requests.get(req);
        s.result = result;
        s.error = null;
        s.readyState = 'done';
        bubbleEvent(event || idlTrustedEvent(new EventClass('success')), req, transactionParents(s.transaction));
    }

    function fail(req, err) {
        var s = requests.get(req);
        s.result = undefined;
        s.error = err && err.name ? err : ex('UnknownError', String(err || 'IndexedDB error'));
        s.readyState = 'done';
        var event = idlTrustedEvent(new EventClass('error', { bubbles: true, cancelable: true }));
        return !bubbleEvent(event, req, transactionParents(s.transaction));
    }

    function newKeyRange(lower, upper, lowerOpen, upperOpen) {
        var range = Object.create(IDBKeyRange.prototype);
        keyRanges.set(range, {
            lower: lower, upper: upper,
            lowerOpen: !!lowerOpen, upperOpen: !!upperOpen,
            lowerEncoded: lower === undefined ? null : encodeKey(lower),
            upperEncoded: upper === undefined ? null : encodeKey(upper)
        });
        return range;
    }

    class IDBKeyRange {
        constructor() { throw idlIllegalConstructor('IDBKeyRange'); }
        static only(value) {
            idlNeed(arguments, 1, 'IDBKeyRange', 'only');
            return newKeyRange(value, value, false, false);
        }
        static lowerBound(lower, open = false) {
            idlNeed(arguments, 1, 'IDBKeyRange', 'lowerBound');
            return newKeyRange(lower, undefined, !!open, true);
        }
        static upperBound(upper, open = false) {
            idlNeed(arguments, 1, 'IDBKeyRange', 'upperBound');
            return newKeyRange(undefined, upper, true, !!open);
        }
        static bound(lower, upper, lowerOpen = false, upperOpen = false) {
            idlNeed(arguments, 2, 'IDBKeyRange', 'bound');
            var cmp = cmpCanon(canonKey(lower, []), canonKey(upper, []));
            if (cmp > 0 || (cmp === 0 && (lowerOpen || upperOpen)))
                throw ex('DataError', 'The lower key is greater than the upper key');
            return newKeyRange(lower, upper, !!lowerOpen, !!upperOpen);
        }
        get lower() { return keyRangeOf(this).lower; }
        get upper() { return keyRangeOf(this).upper; }
        get lowerOpen() { return keyRangeOf(this).lowerOpen; }
        get upperOpen() { return keyRangeOf(this).upperOpen; }
        includes(key) {
            keyRangeOf(this);
            idlNeed(arguments, 1, 'IDBKeyRange', 'includes');
            return inRangeEncoded(encodeKey(key), this);
        }
    }

    class IDBRecord {
        constructor() { throw idlIllegalConstructor('IDBRecord'); }
        get key() { return recordOf(this).key; }
        get primaryKey() { return recordOf(this).primaryKey; }
        get value() { return recordOf(this).value; }
    }

    function newRecord(key, primaryKey, value) {
        var record = Object.create(IDBRecord.prototype);
        idbRecords.set(record, { key: key, primaryKey: primaryKey, value: value });
        return record;
    }

    class IDBRequest {
        constructor() { throw idlIllegalConstructor('IDBRequest'); }
        get result() {
            var s = requestOf(this);
            if (s.readyState !== 'done')
                throw ex('InvalidStateError', "Failed to read the 'result' property from 'IDBRequest': The request has not finished.");
            return s.result;
        }
        get error() {
            var s = requestOf(this);
            if (s.readyState !== 'done')
                throw ex('InvalidStateError', "Failed to read the 'error' property from 'IDBRequest': The request has not finished.");
            return s.error;
        }
        get source() { return requestOf(this).source; }
        get transaction() { return requestOf(this).transaction; }
        get readyState() { return requestOf(this).readyState; }
    }
    idlEventHandlers(IDBRequest.prototype, ['success', 'error'], requestOf);

    class IDBOpenDBRequest extends IDBRequest {
        constructor() { throw idlIllegalConstructor('IDBOpenDBRequest'); }
    }
    idlEventHandlers(IDBOpenDBRequest.prototype, ['blocked', 'upgradeneeded'], requestOf);

    class IDBVersionChangeEvent extends Event {
        constructor(type, eventInitDict = undefined) {
            idlNeedCtor(arguments, 1, 'IDBVersionChangeEvent');
            super(type, eventInitDict);
            var init = eventInitDict === undefined || eventInitDict === null ? {} : Object(eventInitDict);
            if (init.oldVersion !== undefined) this.oldVersion = Math.floor(Number(init.oldVersion)) || 0;
            if (init.newVersion !== undefined && init.newVersion !== null)
                this.newVersion = Math.floor(Number(init.newVersion)) || 0;
        }
    }

    function newVersionChangeEvent(type, oldVersion, newVersion) {
        return idlTrustedEvent(new IDBVersionChangeEvent(type, { oldVersion: oldVersion, newVersion: newVersion }));
    }

    function loadStores(db, info) {
        var s = databases.get(db);
        var kept = Object.create(null);
        var list = [];
        var stores = info && info.stores || [];
        for (var i = 0; i < stores.length; i++) {
            var src = stores[i];
            var meta = s.stores[src.name] || { indexes: Object.create(null) };
            meta.name = src.name;
            meta.keyPath = parseStoredKeyPath(src.keyPath);
            meta.autoIncrement = !!src.autoIncrement;
            var indexMetas = Object.create(null);
            var idxNames = [];
            var idxList = src.indexes || [];
            for (var j = 0; j < idxList.length; j++) {
                var ix = idxList[j];
                var indexMeta = meta.indexes[ix.name] || Object.create(null);
                indexMeta.name = ix.name;
                indexMeta.keyPath = parseStoredKeyPath(ix.keyPath);
                indexMeta.unique = !!ix.unique;
                indexMeta.multiEntry = !!ix.multiEntry;
                indexMetas[ix.name] = indexMeta;
                idxNames.push(ix.name);
            }
            for (var gone in meta.indexes)
                if (indexMetas[gone] !== meta.indexes[gone]) meta.indexes[gone].deleted = true;
            meta.indexes = indexMetas;
            meta.indexNames = idxNames.sort();
            kept[src.name] = meta;
            list.push(src.name);
        }
        for (var dropped in s.stores)
            if (kept[dropped] !== s.stores[dropped]) s.stores[dropped].deleted = true;
        s.stores = kept;
        s.storeNames = list.sort();
    }

    function refreshDatabase(db) {
        var s = databases.get(db);
        var info = backend.info(s.name);
        s.version = info.version;
        loadStores(db, info);
    }

    function newDatabase(name, version, info, queue) {
        var db = Object.create(IDBDatabase.prototype);
        databases.set(db, idlHandlerState({
            name: name, version: version, stores: Object.create(null), storeNames: [],
            closed: false, upgradeTx: null, liveTransactions: 0, released: false, queue: queue, owner: realm
        }));
        loadStores(db, info);
        databases.get(db).versionChanged = function (newVersion) {
            idlDispatchTrusted(db, newVersionChangeEvent('versionchange', databases.get(db).version, newVersion));
        };
        queue.connections.push(databases.get(db));
        return db;
    }

    function connectionQueue(name) {
        var queues = shared.queues;
        if (!queues[name])
            queues[name] = { items: [], running: null, connections: [], waiting: null };
        return queues[name];
    }

    function pumpConnectionQueue(queue) {
        if (queue.running || !queue.items.length) return;
        var item = queue.items.shift();
        queue.running = item.owner;
        item.start();
    }

    function enqueueConnectionRequest(name, run) {
        var queue = connectionQueue(name);
        backend.connecting();
        var owner = realm;
        var finished = false;
        var done = function () {
            if (finished || owner.closed) return;
            finished = true;
            queue.running = null;
            pumpConnectionQueue(queue);
        };
        queue.items.push({ owner: owner, start: function () {
            task(function () {
                try { run(done); } catch (e) { done(); throw e; }
            });
        } });
        pumpConnectionQueue(queue);
    }

    function closeRealm() {
        var gone = realm;
        gone.closed = true;
        realm = { closed: false };
        var foreign = function (entry) { return entry.owner !== gone; };
        Object.keys(shared.queues).forEach(function (name) {
            var queue = shared.queues[name];
            queue.items = queue.items.filter(foreign);
            queue.connections = queue.connections.filter(foreign);
            if (queue.running === gone) {
                queue.running = null;
                queue.waiting = null;
            }
            if (queue.waiting) queue.waiting();
            pumpConnectionQueue(queue);
        });
    }

    function releaseConnection(db) {
        var s = databases.get(db);
        if (s.released || !s.closed || s.liveTransactions > 0) return;
        s.released = true;
        var connections = s.queue.connections;
        var index = connections.indexOf(s);
        if (index >= 0) connections.splice(index, 1);
        if (s.queue.waiting) s.queue.waiting();
    }

    function fireVersionChange(queue, request, newVersion, proceed) {
        if (!queue.connections.length) {
            proceed();
            return;
        }
        task(function () {
            if (!queue.connections.length) {
                proceed();
                return;
            }
            idlDispatchTrusted(request, newVersionChangeEvent('blocked', queue.connections[0].version, newVersion));
            queue.waiting = function () {
                if (queue.connections.length) return;
                queue.waiting = null;
                task(proceed);
            };
            queue.waiting();
        });
        queue.connections.filter(function (s) { return !s.closed; }).forEach(function (s) {
            s.versionChanged(newVersion);
        });
    }

    class IDBDatabase {
        constructor() { throw idlIllegalConstructor('IDBDatabase'); }
        get name() { return databaseOf(this).name; }
        get version() { return databaseOf(this).version; }
        get objectStoreNames() { return newDOMStringList(databaseOf(this).storeNames); }
        close() {
            databaseOf(this).closed = true;
            releaseConnection(this);
        }
        createObjectStore(name, options = {}) {
            var s = databaseOf(this);
            idlNeed(arguments, 1, 'IDBDatabase', 'createObjectStore');
            if (!s.upgradeTx)
                throw ex('InvalidStateError', "Failed to execute 'createObjectStore' on 'IDBDatabase': The database is not running a version change transaction.");
            name = String(name);
            options = options === undefined || options === null ? {} : Object(options);
            var kp = options.keyPath === undefined || options.keyPath === null ? null : options.keyPath;
            if (kp !== null && typeof kp !== 'string' && !Array.isArray(kp)) kp = String(kp);
            var autoIncrement = !!options.autoIncrement;
            if (s.stores[name])
                throw ex('ConstraintError', "Failed to execute 'createObjectStore' on 'IDBDatabase': An object store with the specified name already exists.");
            if (autoIncrement && (kp === '' || Array.isArray(kp)))
                throw ex('InvalidAccessError', "Failed to execute 'createObjectStore' on 'IDBDatabase': The autoIncrement option was set but the keyPath option was empty or an array.");
            backend.createStore(s.name, name, storedKeyPath(kp), autoIncrement);
            refreshDatabase(this);
            var tx = transactions.get(s.upgradeTx);
            if (tx.scope.indexOf(name) < 0) tx.scope.push(name);
            return s.upgradeTx.objectStore(name);
        }
        deleteObjectStore(name) {
            var s = databaseOf(this);
            idlNeed(arguments, 1, 'IDBDatabase', 'deleteObjectStore');
            if (!s.upgradeTx)
                throw ex('InvalidStateError', "Failed to execute 'deleteObjectStore' on 'IDBDatabase': The database is not running a version change transaction.");
            name = String(name);
            if (!s.stores[name])
                throw ex('NotFoundError', "Failed to execute 'deleteObjectStore' on 'IDBDatabase': The specified object store was not found.");
            backend.deleteStore(s.name, name);
            refreshDatabase(this);
        }
        transaction(storeNames, mode = 'readonly', options = {}) {
            var s = databaseOf(this);
            idlNeed(arguments, 1, 'IDBDatabase', 'transaction');
            if (typeof storeNames === 'string') storeNames = [storeNames];
            else storeNames = Array.prototype.map.call(Array.from(storeNames), String);
            mode = oneOf(mode, ['readonly', 'readwrite', 'versionchange'], 'IDBDatabase', 'transaction', 'mode');
            options = options === undefined || options === null ? {} : Object(options);
            var durability = options.durability === undefined ? 'default' :
                oneOf(options.durability, ['default', 'strict', 'relaxed'], 'IDBDatabase', 'transaction', 'durability');
            if (s.upgradeTx)
                throw ex('InvalidStateError', "Failed to execute 'transaction' on 'IDBDatabase': A version change transaction is running.");
            if (s.closed)
                throw ex('InvalidStateError', "Failed to execute 'transaction' on 'IDBDatabase': The database connection is closing.");
            if (!storeNames.length)
                throw ex('InvalidAccessError', "Failed to execute 'transaction' on 'IDBDatabase': The storeNames parameter is empty.");
            for (var i = 0; i < storeNames.length; i++)
                if (!s.stores[storeNames[i]])
                    throw ex('NotFoundError', "Failed to execute 'transaction' on 'IDBDatabase': One of the specified object stores was not found.");
            if (mode === 'versionchange')
                throw new TypeError("Failed to execute 'transaction' on 'IDBDatabase': The mode provided ('versionchange') is not one of 'readonly' or 'readwrite'.");
            var tx = newTransaction(this, storeNames, mode, durability);
            task(function () { maybeComplete(tx); });
            return tx;
        }
    }
    idlEventHandlers(IDBDatabase.prototype, ['abort', 'close', 'error', 'versionchange'], databaseOf);

    function newTransaction(db, scope, mode, durability) {
        var tx = Object.create(IDBTransaction.prototype);
        var s = idlHandlerState({
            db: db, mode: mode, durability: durability || 'default', error: null,
            scope: scope.slice(), pending: 0, done: false, aborted: false,
            completeQueued: false, handles: Object.create(null), active: true, activeFor: 0, serial: 0, finished: false
        });
        transactions.set(tx, s);
        databases.get(db).liveTransactions++;
        task(function () { if (s.activeFor === 0) s.active = false; });
        return tx;
    }

    function transactionFinished(tx) {
        var s = transactions.get(tx);
        if (s.finished) return;
        s.finished = true;
        s.active = false;
        databases.get(s.db).liveTransactions--;
        releaseConnection(s.db);
    }

    function activateForDispatch(s, serial) {
        s.active = true;
        s.activeFor = serial;
    }

    function deactivateAfterDispatch(s, serial) {
        task(function () { if (s.activeFor === serial) s.active = false; });
    }

    function requestFrom(source, tx, op) {
        var req = newRequest(IDBRequest.prototype, source, tx);
        if (tx) queueRequest(tx, req, op);
        else task(function () { try { succeed(req, op()); } catch (e) { fail(req, e); } });
        return req;
    }

    function queueRequest(tx, req, op) {
        var s = transactions.get(tx);
        if (s.done || s.aborted) throw ex('TransactionInactiveError', 'The transaction has finished.');
        if (!s.active) throw ex('TransactionInactiveError', 'The transaction is not active.');
        s.pending++;
        var serial = ++s.serial;
        task(function () {
            if (s.aborted) {
                fail(req, s.error || ex('AbortError', 'Transaction aborted'));
                s.pending--;
                maybeComplete(tx);
                return;
            }
            activateForDispatch(s, serial);
            var result;
            var failure = null;
            try { result = op(); } catch (e) { failure = e || ex('UnknownError', 'IndexedDB error'); }
            if (failure) {
                var handled = fail(req, failure);
                if (!handled) abortTransaction(tx, failure);
            } else {
                succeed(req, result);
            }
            s.pending--;
            maybeComplete(tx);
        });
        deactivateAfterDispatch(s, serial);
    }

    function maybeComplete(tx) {
        var s = transactions.get(tx);
        if (s.pending !== 0 || s.done || s.aborted || s.completeQueued) return;
        s.completeQueued = true;
        task(function () {
            s.completeQueued = false;
            if (s.pending || s.done || s.aborted) return;
            s.done = true;
            s.active = false;
            if (s.beforeComplete) s.beforeComplete();
            idlDispatchTrusted(tx, new EventClass('complete'));
            transactionFinished(tx);
            if (s.afterComplete) s.afterComplete();
        });
    }

    function abortTransaction(tx, err) {
        var s = transactions.get(tx);
        if (s.done || s.aborted) return;
        s.aborted = true;
        s.active = false;
        s.error = err && err.name ? err : ex('AbortError', 'Transaction aborted');
        task(function () {
            bubbleEvent(idlTrustedEvent(new EventClass('abort', { bubbles: true })), tx, [s.db]);
            transactionFinished(tx);
            if (s.afterAbort) s.afterAbort();
        });
    }

    class IDBTransaction {
        constructor() { throw idlIllegalConstructor('IDBTransaction'); }
        get objectStoreNames() {
            var s = transactionOf(this);
            var names = s.mode === 'versionchange' ? databases.get(s.db).storeNames : s.scope;
            return newDOMStringList(names.slice().sort());
        }
        get mode() { return transactionOf(this).mode; }
        get durability() { return transactionOf(this).durability; }
        get db() { return transactionOf(this).db; }
        get error() { return transactionOf(this).error; }
        objectStore(name) {
            var s = transactionOf(this);
            idlNeed(arguments, 1, 'IDBTransaction', 'objectStore');
            name = String(name);
            var meta = databases.get(s.db).stores[name];
            if (s.done || s.aborted)
                throw ex('InvalidStateError', "Failed to execute 'objectStore' on 'IDBTransaction': The transaction has finished.");
            if (s.scope.indexOf(name) < 0 || !meta)
                throw ex('NotFoundError', "Failed to execute 'objectStore' on 'IDBTransaction': The specified object store was not found.");
            var handle = s.handles[name];
            if (!handle || objectStores.get(handle).meta !== meta) {
                handle = newObjectStore(this, meta);
                s.handles[name] = handle;
            }
            return handle;
        }
        abort() {
            var s = transactionOf(this);
            if (s.done || s.aborted)
                throw ex('InvalidStateError', "Failed to execute 'abort' on 'IDBTransaction': The transaction has already completed or aborted.");
            abortTransaction(this, ex('AbortError', 'Transaction aborted'));
        }
        commit() {
            var s = transactionOf(this);
            if (s.done || s.aborted)
                throw ex('InvalidStateError', "Failed to execute 'commit' on 'IDBTransaction': The transaction has already completed or aborted.");
            maybeComplete(this);
        }
    }
    idlEventHandlers(IDBTransaction.prototype, ['abort', 'complete', 'error'], transactionOf);

    function newObjectStore(tx, meta) {
        var store = Object.create(IDBObjectStore.prototype);
        objectStores.set(store, { tx: tx, meta: meta, handles: Object.create(null) });
        return store;
    }

    function storeParts(store) {
        var s = objectStores.get(store);
        var tx = transactions.get(s.tx);
        return { s: s, tx: tx, db: databases.get(tx.db).name, name: s.meta.name, meta: s.meta };
    }

    function assertReadable(store, member) {
        var p = storeParts(store);
        if (p.meta.deleted)
            throw ex('InvalidStateError', "Failed to execute '" + member + "' on 'IDBObjectStore': The object store has been deleted.");
        if (p.tx.done || p.tx.aborted || !p.tx.active)
            throw ex('TransactionInactiveError', "Failed to execute '" + member + "' on 'IDBObjectStore': The transaction is not active.");
        return p;
    }

    function storeGeneration(db, name) {
        return shared.generations[db + '\u0000' + name] || 0;
    }

    function storeChanged(db, name, writer) {
        var before = storeGeneration(db, name);
        shared.generations[db + '\u0000' + name] = before + 1;
        if (writer && writer.generation === before) writer.generation = before + 1;
    }

    function assertWritable(store, member) {
        var p = storeParts(store);
        if (p.meta.deleted)
            throw ex('InvalidStateError', "Failed to execute '" + member + "' on 'IDBObjectStore': The object store has been deleted.");
        if (p.tx.done || p.tx.aborted || !p.tx.active)
            throw ex('TransactionInactiveError', "Failed to execute '" + member + "' on 'IDBObjectStore': The transaction is not active.");
        if (p.tx.mode === 'readonly')
            throw ex('ReadOnlyError', "Failed to execute '" + member + "' on 'IDBObjectStore': The transaction is read-only.");
        return p;
    }

    function storeKeyFor(p, value, key) {
        var inline = p.meta.keyPath !== null && p.meta.keyPath !== undefined;
        if (inline && key !== undefined)
            throw ex('DataError', 'Inline key stores do not accept explicit keys');
        if (inline) key = keyPathGet(value, p.meta.keyPath);
        if (key === undefined) {
            if (!p.meta.autoIncrement) throw ex('DataError', 'A key is required');
            key = backend.nextKey(p.db, p.name);
            if (inline) keyPathSet(value, p.meta.keyPath, key);
        }
        var encoded = encodeKey(key);
        var numeric = typeof key === 'number' && isFinite(key) && key >= 1 ? Math.floor(key) : undefined;
        return { key: key, encoded: encoded, numeric: numeric };
    }

    function storeIndexEntries(p, value) {
        var out = [];
        for (var n in p.meta.indexes) {
            var ix = p.meta.indexes[n];
            var raw = keyPathGet(value, ix.keyPath);
            if (raw === undefined) continue;
            if (ix.multiEntry && Array.isArray(raw)) {
                var seen = Object.create(null);
                for (var i = 0; i < raw.length; i++) {
                    if (!validKey(raw[i])) continue;
                    var ek = encodeKey(raw[i]);
                    if (!seen[ek]) {
                        out.push({ name: n, key: ek });
                        seen[ek] = true;
                    }
                }
            } else if (validKey(raw)) {
                out.push({ name: n, key: encodeKey(raw) });
            }
        }
        return out;
    }

    function storeCheckUnique(p, entries, primary) {
        for (var i = 0; i < entries.length; i++) {
            var ix = p.meta.indexes[entries[i].name];
            if (!ix || !ix.unique) continue;
            if (backend.indexKeyTaken(p.db, p.name, ix.name, entries[i].key, primary))
                throw ex('ConstraintError', 'Unique index constraint failed');
        }
    }

    function storeRecords(p, query, direction, keysOnly, limit) {
        return backend.records(p.db, p.name, null, boundsOf(asRange(query)),
                               direction || 'next', !!keysOnly, limit || 0);
    }

    function storePut(store, value, key, addOnly, member, writer) {
        var p = assertWritable(store, member);
        return requestFrom(store, p.s.tx, function () {
            var k = storeKeyFor(p, value, key);
            var entries = storeIndexEntries(p, value);
            storeCheckUnique(p, entries, k.encoded);
            backend.put(p.db, p.name, k.encoded, value, !!addOnly, entries, k.numeric);
            storeChanged(p.db, p.name, writer);
            return k.key;
        });
    }

    function storeDelete(store, range, writer) {
        var p = assertWritable(store, 'delete');
        return requestFrom(store, p.s.tx, function () {
            backend.deleteRecords(p.db, p.name, null, boundsOf(range));
            storeChanged(p.db, p.name, writer);
            return undefined;
        });
    }

    function checkedQuery(query) {
        if (query === undefined || query === null) return null;
        if (keyRanges.has(query)) return query;
        return asRange(query);
    }

    function limitedCount(count, iface, member) {
        if (count === undefined) return undefined;
        var n = Number(count);
        if (!isFinite(n) || Math.trunc(n) < 0 || Math.trunc(n) > 4294967295)
            throw new TypeError("Failed to execute '" + member + "' on '" + iface + "': Value is outside the 'unsigned long' value range.");
        return Math.trunc(n) || undefined;
    }

    function looksLikeKey(v) {
        return isDate(v) || Array.isArray(v) || isArrayBuffer(v) || isView(v);
    }

    function getAllArguments(queryOrOptions, count, iface, member) {
        var isOptions = queryOrOptions !== null && typeof queryOrOptions === 'object' &&
            !keyRanges.has(queryOrOptions) && !looksLikeKey(queryOrOptions);
        var options = isOptions ? queryOrOptions : { query: queryOrOptions, count: count };
        return {
            range: checkedQuery(options.query),
            limit: limitedCount(options.count, iface, member),
            direction: options.direction === undefined || !isOptions ? 'next' :
                validDirection(options.direction, iface, member)
        };
    }

    function validDirection(direction, iface, member) {
        return oneOf(direction, ['next', 'nextunique', 'prev', 'prevunique'], iface, member, 'direction');
    }

    function requireQuery(args, iface, member, query) {
        idlNeed(args, 1, iface, member);
        if (query === undefined || query === null)
            throw ex('DataError', "Failed to execute '" + member + "' on '" + iface + "': The parameter is not a valid key.");
        return asRange(query);
    }

    function handleKeyPath(handle) {
        if (!('keyPath' in handle))
            handle.keyPath = Array.isArray(handle.meta.keyPath) ? handle.meta.keyPath.slice() : handle.meta.keyPath;
        return handle.keyPath;
    }

    class IDBObjectStore {
        constructor() { throw idlIllegalConstructor('IDBObjectStore'); }
        get name() { return objectStoreOf(this).meta.name; }
        set name(value) {
            var s = objectStoreOf(this);
            if (transactions.get(s.tx).mode !== 'versionchange')
                throw ex('InvalidStateError', "Failed to set the 'name' property on 'IDBObjectStore': The database is not running a version change transaction.");
            value = String(value);
            if (value === s.meta.name) return;
            throw ex('NotSupportedError', "Failed to set the 'name' property on 'IDBObjectStore': Renaming is not supported.");
        }
        get keyPath() { return handleKeyPath(objectStoreOf(this)); }
        get indexNames() { return newDOMStringList(objectStoreOf(this).meta.indexNames); }
        get transaction() { return objectStoreOf(this).tx; }
        get autoIncrement() { return objectStoreOf(this).meta.autoIncrement; }
        put(value, key = undefined) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'put');
            return storePut(this, value, key, false, 'put');
        }
        add(value, key = undefined) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'add');
            return storePut(this, value, key, true, 'add');
        }
        delete(query) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'delete');
            assertWritable(this, 'delete');
            return storeDelete(this, requireQuery(arguments, 'IDBObjectStore', 'delete', query));
        }
        clear() {
            objectStoreOf(this);
            var p = assertWritable(this, 'clear');
            return requestFrom(this, p.s.tx, function () {
                backend.clear(p.db, p.name);
                storeChanged(p.db, p.name);
                return undefined;
            });
        }
        get(query) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'get');
            var p = assertReadable(this, 'get');
            var range = requireQuery(arguments, 'IDBObjectStore', 'get', query);
            return requestFrom(this, p.s.tx, function () {
                var bounds = keyRanges.get(range);
                if (bounds.lowerEncoded !== null && bounds.lowerEncoded === bounds.upperEncoded &&
                    !bounds.lowerOpen && !bounds.upperOpen)
                    return backend.get(p.db, p.name, bounds.lowerEncoded);
                var r = storeRecords(p, range, 'next', true, 1);
                return r.length ? backend.get(p.db, p.name, r[0].key) : undefined;
            });
        }
        getKey(query) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'getKey');
            var p = assertReadable(this, 'getKey');
            var range = requireQuery(arguments, 'IDBObjectStore', 'getKey', query);
            return requestFrom(this, p.s.tx, function () {
                var r = storeRecords(p, range, 'next', true, 1);
                return r.length ? decodeKey(r[0].key) : undefined;
            });
        }
        getAll(queryOrOptions = undefined, count = undefined) {
            objectStoreOf(this);
            var p = assertReadable(this, 'getAll');
            var a = getAllArguments(queryOrOptions, count, 'IDBObjectStore', 'getAll');
            return requestFrom(this, p.s.tx, function () {
                var r = storeRecords(p, a.range, a.direction, false, a.limit);
                return r.map(function (x) { return x.value; });
            });
        }
        getAllKeys(queryOrOptions = undefined, count = undefined) {
            objectStoreOf(this);
            var p = assertReadable(this, 'getAllKeys');
            var a = getAllArguments(queryOrOptions, count, 'IDBObjectStore', 'getAllKeys');
            return requestFrom(this, p.s.tx, function () {
                var r = storeRecords(p, a.range, a.direction, true, a.limit);
                return r.map(function (x) { return decodeKey(x.key); });
            });
        }
        getAllRecords(options = {}) {
            objectStoreOf(this);
            var a = getAllArguments(options === undefined || options === null ? {} : Object(options),
                                    undefined, 'IDBObjectStore', 'getAllRecords');
            var p = assertReadable(this, 'getAllRecords');
            return requestFrom(this, p.s.tx, function () {
                var r = storeRecords(p, a.range, a.direction, false, a.limit);
                return r.map(function (x) {
                    var k = decodeKey(x.key);
                    return newRecord(k, k, x.value);
                });
            });
        }
        count(query = undefined) {
            objectStoreOf(this);
            var p = assertReadable(this, 'count');
            var range = checkedQuery(query);
            return requestFrom(this, p.s.tx, function () {
                return backend.count(p.db, p.name, null, boundsOf(range));
            });
        }
        openCursor(query = undefined, direction = 'next') {
            objectStoreOf(this);
            direction = validDirection(direction, 'IDBObjectStore', 'openCursor');
            assertReadable(this, 'openCursor');
            var range = checkedQuery(query);
            return cursorRequest(this, range, false, direction);
        }
        openKeyCursor(query = undefined, direction = 'next') {
            objectStoreOf(this);
            direction = validDirection(direction, 'IDBObjectStore', 'openKeyCursor');
            assertReadable(this, 'openKeyCursor');
            var range = checkedQuery(query);
            return cursorRequest(this, range, true, direction);
        }
        index(name) {
            var s = objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'index');
            name = String(name);
            var tx = transactions.get(s.tx);
            if (s.meta.deleted)
                throw ex('InvalidStateError', "Failed to execute 'index' on 'IDBObjectStore': The object store has been deleted.");
            if (tx.done || tx.aborted)
                throw ex('InvalidStateError', "Failed to execute 'index' on 'IDBObjectStore': The transaction has finished.");
            var meta = s.meta.indexes[name];
            if (!meta)
                throw ex('NotFoundError', "Failed to execute 'index' on 'IDBObjectStore': The specified index was not found.");
            var handle = s.handles[name];
            if (!handle || indexes.get(handle).meta !== meta) {
                handle = newIndex(this, meta);
                s.handles[name] = handle;
            }
            return handle;
        }
        createIndex(name, keyPath, options = {}) {
            objectStoreOf(this);
            idlNeed(arguments, 2, 'IDBObjectStore', 'createIndex');
            var p = storeParts(this);
            if (p.tx.mode !== 'versionchange')
                throw ex('InvalidStateError', "Failed to execute 'createIndex' on 'IDBObjectStore': The database is not running a version change transaction.");
            name = String(name);
            options = options === undefined || options === null ? {} : Object(options);
            if (p.meta.indexes[name])
                throw ex('ConstraintError', "Failed to execute 'createIndex' on 'IDBObjectStore': An index with the specified name already exists.");
            if (typeof keyPath !== 'string' && !Array.isArray(keyPath)) keyPath = String(keyPath);
            if (!!options.multiEntry && Array.isArray(keyPath))
                throw ex('InvalidAccessError', "Failed to execute 'createIndex' on 'IDBObjectStore': The keyPath argument was an array and the multiEntry option is true.");
            backend.createIndex(p.db, p.name, name, storedKeyPath(keyPath),
                                !!options.unique, !!options.multiEntry);
            refreshDatabase(p.tx.db);
            var fresh = storeParts(this);
            var rows = storeRecords(p, null, 'next', false);
            for (var i = 0; i < rows.length; i++) {
                var entries = storeIndexEntries(fresh, rows[i].value);
                backend.put(p.db, p.name, rows[i].key, rows[i].value, false, entries, undefined);
            }
            return this.index(name);
        }
        deleteIndex(name) {
            objectStoreOf(this);
            idlNeed(arguments, 1, 'IDBObjectStore', 'deleteIndex');
            var p = storeParts(this);
            if (p.tx.mode !== 'versionchange')
                throw ex('InvalidStateError', "Failed to execute 'deleteIndex' on 'IDBObjectStore': The database is not running a version change transaction.");
            name = String(name);
            if (!p.meta.indexes[name])
                throw ex('NotFoundError', "Failed to execute 'deleteIndex' on 'IDBObjectStore': The specified index was not found.");
            backend.deleteIndex(p.db, p.name, name);
            refreshDatabase(p.tx.db);
        }
    }

    function newIndex(store, meta) {
        var index = Object.create(IDBIndex.prototype);
        indexes.set(index, { store: store, meta: meta });
        return index;
    }

    function indexParts(index) {
        var s = indexes.get(index);
        var sp = storeParts(s.store);
        return { s: s, tx: sp.s.tx, db: sp.db, store: sp.name, meta: s.meta };
    }

    function assertIndexReadable(index, member) {
        var p = indexParts(index);
        var tx = transactions.get(p.tx);
        if (p.meta.deleted || objectStores.get(p.s.store).meta.deleted)
            throw ex('InvalidStateError', "Failed to execute '" + member + "' on 'IDBIndex': The index or its object store has been deleted.");
        if (tx.done || tx.aborted || !tx.active)
            throw ex('TransactionInactiveError', "Failed to execute '" + member + "' on 'IDBIndex': The transaction is not active.");
        return p;
    }

    function indexRecords(p, query, direction, keysOnly, limit) {
        return backend.records(p.db, p.store, p.meta.name, boundsOf(asRange(query)),
                               direction || 'next', !!keysOnly, limit || 0);
    }

    class IDBIndex {
        constructor() { throw idlIllegalConstructor('IDBIndex'); }
        get name() { return indexOf(this).meta.name; }
        set name(value) {
            var s = indexOf(this);
            var tx = transactions.get(objectStores.get(s.store).tx);
            if (tx.mode !== 'versionchange')
                throw ex('InvalidStateError', "Failed to set the 'name' property on 'IDBIndex': The database is not running a version change transaction.");
            value = String(value);
            if (value === s.meta.name) return;
            throw ex('NotSupportedError', "Failed to set the 'name' property on 'IDBIndex': Renaming is not supported.");
        }
        get objectStore() { return indexOf(this).store; }
        get keyPath() { return handleKeyPath(indexOf(this)); }
        get multiEntry() { return indexOf(this).meta.multiEntry; }
        get unique() { return indexOf(this).meta.unique; }
        get(query) {
            indexOf(this);
            idlNeed(arguments, 1, 'IDBIndex', 'get');
            var p = assertIndexReadable(this, 'get');
            var range = requireQuery(arguments, 'IDBIndex', 'get', query);
            return requestFrom(this, p.tx, function () {
                var r = indexRecords(p, range, 'next', true, 1);
                return r.length ? backend.get(p.db, p.store, r[0].primaryKey) : undefined;
            });
        }
        getKey(query) {
            indexOf(this);
            idlNeed(arguments, 1, 'IDBIndex', 'getKey');
            var p = assertIndexReadable(this, 'getKey');
            var range = requireQuery(arguments, 'IDBIndex', 'getKey', query);
            return requestFrom(this, p.tx, function () {
                var r = indexRecords(p, range, 'next', true, 1);
                return r.length ? decodeKey(r[0].primaryKey) : undefined;
            });
        }
        getAll(queryOrOptions = undefined, count = undefined) {
            indexOf(this);
            var p = assertIndexReadable(this, 'getAll');
            var a = getAllArguments(queryOrOptions, count, 'IDBIndex', 'getAll');
            return requestFrom(this, p.tx, function () {
                var r = indexRecords(p, a.range, a.direction, false, a.limit);
                return r.map(function (x) { return x.value; });
            });
        }
        getAllKeys(queryOrOptions = undefined, count = undefined) {
            indexOf(this);
            var p = assertIndexReadable(this, 'getAllKeys');
            var a = getAllArguments(queryOrOptions, count, 'IDBIndex', 'getAllKeys');
            return requestFrom(this, p.tx, function () {
                var r = indexRecords(p, a.range, a.direction, true, a.limit);
                return r.map(function (x) { return decodeKey(x.primaryKey); });
            });
        }
        getAllRecords(options = {}) {
            indexOf(this);
            var a = getAllArguments(options === undefined || options === null ? {} : Object(options),
                                    undefined, 'IDBIndex', 'getAllRecords');
            var p = assertIndexReadable(this, 'getAllRecords');
            return requestFrom(this, p.tx, function () {
                var r = indexRecords(p, a.range, a.direction, false, a.limit);
                return r.map(function (x) {
                    return newRecord(decodeKey(x.key), decodeKey(x.primaryKey), x.value);
                });
            });
        }
        count(query = undefined) {
            indexOf(this);
            var p = assertIndexReadable(this, 'count');
            var range = checkedQuery(query);
            return requestFrom(this, p.tx, function () {
                return backend.count(p.db, p.store, p.meta.name, boundsOf(range));
            });
        }
        openCursor(query = undefined, direction = 'next') {
            indexOf(this);
            direction = validDirection(direction, 'IDBIndex', 'openCursor');
            assertIndexReadable(this, 'openCursor');
            var range = checkedQuery(query);
            return cursorRequest(this, range, false, direction);
        }
        openKeyCursor(query = undefined, direction = 'next') {
            indexOf(this);
            direction = validDirection(direction, 'IDBIndex', 'openKeyCursor');
            assertIndexReadable(this, 'openKeyCursor');
            var range = checkedQuery(query);
            return cursorRequest(this, range, true, direction);
        }
    }

    function cursorSourceParts(source) {
        if (indexes.has(source)) {
            var ip = indexParts(source);
            return { tx: ip.tx, db: ip.db, storeName: ip.store, store: indexes.get(source).store,
                     records: function (range, direction) { return indexRecords(ip, range, direction, true); } };
        }
        var sp = storeParts(source);
        return { tx: sp.s.tx, db: sp.db, storeName: sp.name, store: source,
                 records: function (range, direction) { return storeRecords(sp, range, direction, true); } };
    }

    function cursorRequest(source, range, keyOnly, direction) {
        var parts = cursorSourceParts(source);
        var req = newRequest(IDBRequest.prototype, source, parts.tx);
        queueRequest(parts.tx, req, function () {
            var records = parts.records(range, direction);
            if (!records.length) return null;
            return newCursor(source, parts, range, records, keyOnly, direction, req);
        });
        return req;
    }

    function newCursor(source, parts, range, records, keyOnly, direction, request) {
        var cursor = Object.create(keyOnly ? IDBCursor.prototype : IDBCursorWithValue.prototype);
        var s = {
            source: source, direction: direction || 'next', request: request,
            parts: parts, range: range, generation: storeGeneration(parts.db, parts.storeName),
            records: records, keyOnly: !!keyOnly, pos: 0, current: null, step: null,
            key: undefined, primaryKey: undefined, value: undefined
        };
        cursors.set(cursor, s);
        applyCursorPosition(s);
        return cursor;
    }

    function applyCursorPosition(s) {
        var r = s.records[s.pos];
        s.current = r ? { key: r.key, primaryKey: r.primaryKey || r.key } : null;
        if (!r) return false;
        s.key = decodeKey(r.key);
        s.primaryKey = decodeKey(r.primaryKey || r.key);
        if (!s.keyOnly) s.value = backend.get(s.parts.db, s.parts.storeName, r.primaryKey || r.key);
        return true;
    }

    function cursorRecordIsPast(s, r, position) {
        var byKey = compareEncoded(r.key, position.key);
        if (!cursorIsAscending(s)) byKey = -byKey;
        if (byKey !== 0 || s.direction === 'nextunique' || s.direction === 'prevunique') return byKey > 0;
        var byPrimary = compareEncoded(r.primaryKey || r.key, position.primaryKey);
        return (cursorIsAscending(s) ? byPrimary : -byPrimary) > 0;
    }

    function refreshCursorRecords(s) {
        var generation = storeGeneration(s.parts.db, s.parts.storeName);
        if (generation === s.generation) return;
        s.generation = generation;
        var records = s.parts.records(s.range, s.direction);
        var next = 0;
        while (next < records.length && !cursorRecordIsPast(s, records[next], s.current)) next++;
        s.records = records;
        s.pos = next - 1;
    }

    function scheduleCursor(cursor, step) {
        var s = cursors.get(cursor);
        var req = s.request;
        var tx = requests.get(req).transaction;
        var ts = tx && transactions.get(tx);
        requests.get(req).readyState = 'pending';
        if (ts) ts.pending++;
        var serial = ts ? ++ts.serial : 0;
        task(function () {
            if (ts && !ts.aborted) activateForDispatch(ts, serial);
            try {
                if (ts && ts.aborted) {
                    fail(req, ts.error || ex('AbortError', 'Transaction aborted'));
                } else {
                    refreshCursorRecords(s);
                    s.pos = step(s.records, s.pos);
                    succeed(req, applyCursorPosition(s) ? cursor : null);
                }
            } finally {
                if (ts) {
                    ts.pending--;
                    maybeComplete(tx);
                }
            }
        });
        if (ts) deactivateAfterDispatch(ts, serial);
    }

    function cursorMustBeActive(s, member) {
        var req = requests.get(s.request);
        var ts = req.transaction && transactions.get(req.transaction);
        if (ts && (ts.done || ts.aborted || !ts.active))
            throw ex('TransactionInactiveError', "Failed to execute '" + member + "' on 'IDBCursor': The transaction is not active.");
        if (objectStores.get(s.parts.store).meta.deleted ||
            (indexes.has(s.source) && indexes.get(s.source).meta.deleted))
            throw ex('InvalidStateError', "Failed to execute '" + member + "' on 'IDBCursor': The cursor's source or effective object store has been deleted.");
        if (req.readyState !== 'done' || !s.current)
            throw ex('InvalidStateError', "Failed to execute '" + member + "' on 'IDBCursor': The cursor is being iterated or has iterated past its end.");
    }

    function cursorAsWriter(s) {
        return indexes.has(s.source) ? null : s;
    }

    function cursorIsAscending(s) {
        return s.direction.indexOf('prev') !== 0;
    }

    class IDBCursor {
        constructor() { throw idlIllegalConstructor('IDBCursor'); }
        get source() { return cursorOf(this).source; }
        get direction() { return cursorOf(this).direction; }
        get key() { return cursorOf(this).key; }
        get primaryKey() { return cursorOf(this).primaryKey; }
        get request() { return cursorOf(this).request; }
        advance(count) {
            var s = cursorOf(this);
            idlNeed(arguments, 1, 'IDBCursor', 'advance');
            count = Number(count);
            if (!isFinite(count) || count < 0 || count > 4294967295)
                throw new TypeError("Failed to execute 'advance' on 'IDBCursor': Value is outside the 'unsigned long' value range.");
            count = Math.floor(count);
            if (!count) throw new TypeError("Failed to execute 'advance' on 'IDBCursor': A count argument with value 0 (zero) was supplied, must be greater than 0.");
            cursorMustBeActive(s, 'advance');
            scheduleCursor(this, function (records, pos) { return pos + count; });
        }
        continue(key = undefined) {
            var s = cursorOf(this);
            cursorMustBeActive(s, 'continue');
            var target = key === undefined ? null : encodeKey(key);
            var ascending = cursorIsAscending(s);
            if (target !== null) {
                var cmp = compareEncoded(target, s.current.key);
                if (ascending ? cmp <= 0 : cmp >= 0)
                    throw ex('DataError', "Failed to execute 'continue' on 'IDBCursor': The parameter is less than or equal to this cursor's position.");
            }
            scheduleCursor(this, function (records, pos) {
                pos++;
                while (target !== null && pos < records.length &&
                       (ascending ? compareEncoded(records[pos].key, target) < 0
                                  : compareEncoded(records[pos].key, target) > 0))
                    pos++;
                return pos;
            });
        }
        continuePrimaryKey(key, primaryKey) {
            var s = cursorOf(this);
            idlNeed(arguments, 2, 'IDBCursor', 'continuePrimaryKey');
            var req = requests.get(s.request);
            var ts = req.transaction && transactions.get(req.transaction);
            if (ts && (ts.done || ts.aborted || !ts.active))
                throw ex('TransactionInactiveError', "Failed to execute 'continuePrimaryKey' on 'IDBCursor': The transaction is not active.");
            if (!indexes.has(s.source))
                throw ex('InvalidAccessError', "Failed to execute 'continuePrimaryKey' on 'IDBCursor': The cursor's source is not an index.");
            if (s.direction !== 'next' && s.direction !== 'prev')
                throw ex('InvalidAccessError', "Failed to execute 'continuePrimaryKey' on 'IDBCursor': The cursor's direction is not 'next' or 'prev'.");
            cursorMustBeActive(s, 'continuePrimaryKey');
            var wanted = { key: encodeKey(key), primaryKey: encodeKey(primaryKey) };
            if (!cursorRecordIsPast(s, wanted, s.current))
                throw ex('DataError', "Failed to execute 'continuePrimaryKey' on 'IDBCursor': The parameter is not past this cursor's position.");
            scheduleCursor(this, function (records, pos) {
                pos++;
                while (pos < records.length && cursorRecordIsPast(s, wanted, records[pos])) pos++;
                return pos;
            });
        }
        update(value) {
            var s = cursorOf(this);
            idlNeed(arguments, 1, 'IDBCursor', 'update');
            cursorMustBeActive(s, 'update');
            if (s.keyOnly)
                throw ex('InvalidStateError', "Failed to execute 'update' on 'IDBCursor': The cursor is a key cursor.");
            var store = s.parts.store;
            var p = assertWritable(store, 'update');
            var inline = p.meta.keyPath !== null && p.meta.keyPath !== undefined;
            var primary = s.primaryKey;
            if (inline && cmpCanon(canonKey(keyPathGet(value, p.meta.keyPath), []), canonKey(primary, [])) !== 0)
                throw ex('DataError', "Failed to execute 'update' on 'IDBCursor': The effective key of the provided value differs from the cursor's primary key.");
            return storePut(store, value, inline ? undefined : primary, false, 'update', cursorAsWriter(s));
        }
        delete() {
            var s = cursorOf(this);
            cursorMustBeActive(s, 'delete');
            if (s.keyOnly)
                throw ex('InvalidStateError', "Failed to execute 'delete' on 'IDBCursor': The cursor is a key cursor.");
            return storeDelete(s.parts.store, asRange(s.primaryKey), cursorAsWriter(s));
        }
    }

    class IDBCursorWithValue extends IDBCursor {
        constructor() { throw idlIllegalConstructor('IDBCursorWithValue'); }
        get value() { return cursorOf(this).value; }
    }

    class IDBFactory {
        constructor() { throw idlIllegalConstructor('IDBFactory'); }
        cmp(first, second) {
            factoryOf(this);
            idlNeed(arguments, 2, 'IDBFactory', 'cmp');
            return cmpCanon(canonKey(first, []), canonKey(second, []));
        }
        open(name, version = undefined) {
            factoryOf(this);
            idlNeed(arguments, 1, 'IDBFactory', 'open');
            name = String(name);
            if (version !== undefined) {
                var wanted = Number(version);
                if (!isFinite(wanted) || wanted < 0 || wanted > 9007199254740991)
                    throw new TypeError("Failed to execute 'open' on 'IDBFactory': Value is outside the 'unsigned long long' value range.");
                version = Math.floor(wanted);
                if (version === 0)
                    throw new TypeError("Failed to execute 'open' on 'IDBFactory': The version provided must not be 0.");
            }
            var req = newRequest(IDBOpenDBRequest.prototype, null, null);
            enqueueConnectionRequest(name, function (done) { openDatabase(req, name, version, done); });
            return req;
        }
        deleteDatabase(name) {
            factoryOf(this);
            idlNeed(arguments, 1, 'IDBFactory', 'deleteDatabase');
            name = String(name);
            var req = newRequest(IDBOpenDBRequest.prototype, null, null);
            enqueueConnectionRequest(name, function (done) { deleteDatabase(req, name, done); });
            return req;
        }
        databases() {
            try { factoryOf(this); } catch (e) { return Promise.reject(e); }
            return new Promise(function (resolve, reject) {
                task(function () {
                    try { resolve(backend.databases()); }
                    catch (e) { reject(e); }
                });
            });
        }
    }

    function openDatabase(req, name, version, done) {
        var queue = connectionQueue(name);
        var info, oldVersion, wanted;
        try {
            info = backend.open(name);
            oldVersion = Number(info.version || 0);
            wanted = version === undefined ? (oldVersion || 1) : version;
            if (wanted < oldVersion)
                throw ex('VersionError', 'The requested version (' + wanted + ') is less than the existing version (' + oldVersion + ').');
        } catch (e) {
            fail(req, e);
            done();
            return;
        }
        var proceed = function () {
            var db = null;
            try {
                db = newDatabase(name, oldVersion || wanted, info, queue);
                if (wanted > oldVersion) {
                    upgradeDatabase(req, db, oldVersion, wanted, done);
                } else {
                    succeed(req, db);
                    done();
                }
            } catch (e) {
                if (db) {
                    var ds = databases.get(db);
                    ds.closed = true;
                    ds.liveTransactions = 0;
                    releaseConnection(db);
                }
                fail(req, e);
                done();
            }
        };
        if (wanted > oldVersion) fireVersionChange(queue, req, wanted, proceed);
        else proceed();
    }

    function deleteDatabase(req, name, done) {
        var queue = connectionQueue(name);
        var proceed = function () {
            try {
                var oldVersion = Number((backend.info(name) || {}).version || 0);
                backend.deleteDatabase(name);
                succeed(req, undefined, newVersionChangeEvent('success', oldVersion, null));
            } catch (e) {
                fail(req, e);
            }
            done();
        };
        fireVersionChange(queue, req, null, proceed);
    }

    function upgradeDatabase(req, db, oldVersion, wanted, done) {
        var rs = requests.get(req);
        var ds = databases.get(db);
        var tx = newTransaction(db, ds.storeNames, 'versionchange', 'default');
        var ts = transactions.get(tx);
        ds.upgradeTx = tx;
        ts.beforeComplete = function () { ds.upgradeTx = null; };
        ts.afterComplete = function () {
            rs.transaction = null;
            if (ds.closed) {
                rs.result = undefined;
                fail(req, ex('AbortError', 'The connection was closed during the upgrade.'));
            } else {
                succeed(req, db);
            }
            done();
        };
        ts.afterAbort = function () {
            task(function () {
                ds.upgradeTx = null;
                ds.closed = true;
                releaseConnection(db);
                rs.transaction = null;
                fail(req, ex('AbortError', 'The upgrade transaction was aborted.'));
                done();
            });
        };
        rs.result = db;
        rs.transaction = tx;
        rs.readyState = 'done';
        idlDispatchTrusted(req, newVersionChangeEvent('upgradeneeded', oldVersion, wanted));
        if (ts.aborted) return;
        backend.setVersion(ds.name, wanted);
        refreshDatabase(db);
        ds.version = wanted;
        maybeComplete(tx);
    }

    idlExpose(IDBKeyRange, 'IDBKeyRange', null);
    idlExpose(IDBRecord, 'IDBRecord', null);
    idlExpose(IDBRequest, 'IDBRequest', idlEventTarget());
    idlExpose(IDBOpenDBRequest, 'IDBOpenDBRequest', IDBRequest);
    idlExpose(IDBVersionChangeEvent, 'IDBVersionChangeEvent', global.Event);
    idlExpose(IDBDatabase, 'IDBDatabase', idlEventTarget());
    idlExpose(IDBTransaction, 'IDBTransaction', idlEventTarget());
    idlExpose(IDBObjectStore, 'IDBObjectStore', null);
    idlExpose(IDBIndex, 'IDBIndex', null);
    idlExpose(IDBCursor, 'IDBCursor', null);
    idlExpose(IDBCursorWithValue, 'IDBCursorWithValue', IDBCursor);
    idlExpose(IDBFactory, 'IDBFactory', null);

    factoryOf = idlSingletonBrand(IDBFactory.prototype, {});
    global.__ndIdbClose = closeRealm;
    if (Object.getOwnPropertyDescriptor(global, 'indexedDB')) return;
    Object.defineProperty(global, 'indexedDB', {
        value: Object.create(IDBFactory.prototype), writable: true, configurable: true, enumerable: false
    });
})(globalThis);
