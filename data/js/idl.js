/* idl.js: Web IDL helpers shared by the engine scripts of one realm. */
(function (global) {
    'use strict';

    var arrayBufferByteLength =
        Object.getOwnPropertyDescriptor(ArrayBuffer.prototype, 'byteLength').get;
    var dateGetTime = Date.prototype.getTime;
    var dispatchEngineEvent = global.__ndDispatchEngineEvent;
    var idlDefineState = global.__ndDefineState;

    function idlBrand(map) {
        return function (obj) {
            var state = map.get(obj);
            if (state === undefined) throw new TypeError('Illegal invocation');
            return state;
        };
    }

    function idlAsync(self, brand, args, count, iface, member, body) {
        try {
            var state = brand(self);
            idlNeed(args, count, iface, member);
            return Promise.resolve(body(state));
        } catch (e) {
            return Promise.reject(e);
        }
    }

    function idlIllegalConstructor(iface) {
        return new TypeError("Failed to construct '" + iface + "': Illegal constructor");
    }

    function idlNeed(args, count, iface, member) {
        if (args.length >= count) return;
        throw new TypeError("Failed to execute '" + member + "' on '" + iface + "': " +
                            count + (count === 1 ? ' argument' : ' arguments') +
                            ' required, but only ' + args.length + ' present.');
    }

    function idlNeedCtor(args, count, iface) {
        if (args.length >= count) return;
        throw new TypeError("Failed to construct '" + iface + "': " +
                            count + (count === 1 ? ' argument' : ' arguments') +
                            ' required, but only ' + args.length + ' present.');
    }

    function idlExpose(ctor, name, parent) {
        var proto = ctor.prototype;
        Object.getOwnPropertyNames(proto).forEach(function (key) {
            if (key === 'constructor') return;
            var desc = Object.getOwnPropertyDescriptor(proto, key);
            if (desc.enumerable) return;
            desc.enumerable = true;
            Object.defineProperty(proto, key, desc);
        });
        Object.getOwnPropertyNames(ctor).forEach(function (key) {
            if (key === 'length' || key === 'name' || key === 'prototype') return;
            var desc = Object.getOwnPropertyDescriptor(ctor, key);
            if (desc.enumerable) return;
            desc.enumerable = true;
            Object.defineProperty(ctor, key, desc);
        });
        Object.defineProperty(proto, Symbol.toStringTag, { value: name, configurable: true });
        if (parent) {
            Object.setPrototypeOf(proto, parent.prototype);
            Object.setPrototypeOf(ctor, parent);
        }
        Object.defineProperty(global, name, {
            value: ctor, writable: true, configurable: true, enumerable: false
        });
    }

    function idlEventHandlers(proto, types, stateOf) {
        types.forEach(function (type) {
            var name = 'on' + type;
            var getName = 'get ' + name;
            var setName = 'set ' + name;
            var accessors = {
                [getName]() { return stateOf(this).handlers[type] || null; },
                [setName](value) {
                    stateOf(this).handlers[type] = typeof value === 'function' ? value : null;
                }
            };
            Object.defineProperty(proto, name, {
                get: accessors[getName], set: accessors[setName],
                enumerable: true, configurable: true
            });
        });
    }

    function idlSingletonBrand(proto, state) {
        var isPrototypeOf = Object.prototype.isPrototypeOf;
        return function (obj) {
            if (!isPrototypeOf.call(proto, obj)) throw new TypeError('Illegal invocation');
            return state;
        };
    }

    function idlHandlerState(state) {
        state.handlers = Object.create(null);
        return state;
    }

    function idlTrustedEvent(event) {
        event._is_trusted = true;
        return event;
    }

    function idlDispatchTrusted(target, event) {
        return dispatchEngineEvent(target, idlTrustedEvent(event));
    }

    function idlFireEvent(target, type) {
        return idlDispatchTrusted(target, new Event(type));
    }

    function idlEventTarget() {
        return typeof global.EventTarget === 'function' ? global.EventTarget : null;
    }

    function idlPinTarget(event, target) {
        idlDefineState(event, 'target', undefined,
                       function () { return target; }, function () {});
    }

    function idlDispatchPath(event, path) {
        if (typeof __ndDispatchPath === 'function')
            return __ndDispatchPath(event, path);
        for (var i = 0; i < path.length; i++) {
            dispatchEngineEvent(path[i], event);
            if (event.cancelBubble) break;
        }
        return !event.defaultPrevented;
    }

    function isArrayBuffer(v) {
        if (v === null || typeof v !== 'object') return false;
        try { arrayBufferByteLength.call(v); return true; }
        catch (e) { return false; }
    }

    function isDate(v) {
        try { dateGetTime.call(v); return true; }
        catch (e) { return false; }
    }

    global.__ndIdl = {
        idlBrand: idlBrand,
        idlAsync: idlAsync,
        idlIllegalConstructor: idlIllegalConstructor,
        idlNeed: idlNeed,
        idlNeedCtor: idlNeedCtor,
        idlExpose: idlExpose,
        idlEventHandlers: idlEventHandlers,
        idlSingletonBrand: idlSingletonBrand,
        idlHandlerState: idlHandlerState,
        idlTrustedEvent: idlTrustedEvent,
        idlDispatchTrusted: idlDispatchTrusted,
        idlFireEvent: idlFireEvent,
        idlDefineState: idlDefineState,
        idlEventTarget: idlEventTarget,
        idlPinTarget: idlPinTarget,
        idlDispatchPath: idlDispatchPath,
        isArrayBuffer: isArrayBuffer,
        isDate: isDate
    };
})(globalThis);
