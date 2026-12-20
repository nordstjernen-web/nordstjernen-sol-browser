/* svg-dom.js: SVGAnimated* reflections, SVGLength, SVGAngle, SVGNumber and SVGUnitTypes over SVG content attributes. */
(function (global) {
    'use strict';

    var nativeAnimVal = typeof global.__ndSvgAnimVal === 'function' ? global.__ndSvgAnimVal : null;
    try { delete global.__ndSvgAnimVal; } catch (e) {}

    if (typeof global.SVGLength === 'function') return;

    var MAX_FLOAT = Math.fround(3.4028234663852886e+38);
    var slots = new WeakMap();

    function slot(o) {
        var s = slots.get(o);
        if (!s) throw new TypeError('Illegal invocation');
        return s;
    }

    function make(Ctor, s) {
        var o = Object.create(Ctor.prototype);
        slots.set(o, s);
        return o;
    }

    function defineInterface(name, ctor, consts) {
        Object.defineProperty(ctor, 'name', { value: name, configurable: true });
        Object.defineProperty(ctor.prototype, Symbol.toStringTag, { value: name, configurable: true });
        Object.defineProperty(global, name, { value: ctor, writable: true, configurable: true });
        if (consts) defineConstants(ctor, consts);
    }

    function defineConstants(ctor, consts) {
        Object.keys(consts).forEach(function (k) {
            var d = { value: consts[k], enumerable: true };
            Object.defineProperty(ctor, k, d);
            Object.defineProperty(ctor.prototype, k, d);
        });
    }

    function accessor(proto, name, get, set) {
        Object.defineProperty(proto, name, { get: get, set: set, enumerable: true, configurable: true });
    }

    function method(proto, name, fn) {
        Object.defineProperty(proto, name, { value: fn, writable: true, configurable: true, enumerable: true });
    }

    function illegalConstructor() {
        throw new TypeError('Illegal constructor');
    }

    function toFloat(v) {
        var y = Math.fround(Number(v));
        if (!isFinite(y)) throw new TypeError('The provided float value is non-finite');
        return y;
    }

    function toUint16(v) {
        var n = Number(v);
        if (!isFinite(n)) return 0;
        return ((Math.trunc(n) % 65536) + 65536) % 65536;
    }

    function toLong(v) {
        var n = Number(v);
        return isFinite(n) ? n | 0 : 0;
    }

    function clampFloat(n) {
        return Math.max(-MAX_FLOAT, Math.min(MAX_FLOAT, n));
    }

    function domError(msg, name) {
        return new DOMException(msg, name);
    }

    var NUM = '[+-]?(?:\\d+(?:\\.\\d+)?|\\.\\d+)(?:[eE][+-]?\\d+)?';
    var WS = '[\\t\\n\\f\\r ]*';
    var LENGTH_RE = new RegExp('^' + WS + '(' + NUM + ')(%|[a-zA-Z]+)?' + WS + '$');
    var NUMBER_RE = new RegExp('^' + WS + '(' + NUM + ')' + WS + '$');
    var NUMBER_PAIR_RE = new RegExp('^' + WS + '(' + NUM + ')(?:(?:' + WS + ',' + WS + '|[\\t\\n\\f\\r ]+)(' + NUM + '))?' + WS + '$');
    var OFFSET_RE = new RegExp('^' + WS + '(' + NUM + ')(%)?' + WS + '$');
    var INTEGER_RE = /^[\t\n\f\r ]*([+-]?\d+)[\t\n\f\r ]*$/;
    var INTEGER_PAIR_RE = /^[\t\n\f\r ]*([+-]?\d+)(?:(?:[\t\n\f\r ]*,[\t\n\f\r ]*|[\t\n\f\r ]+)([+-]?\d+))?[\t\n\f\r ]*$/;

    function animString(el, attr) {
        if (!nativeAnimVal) return null;
        var s = nativeAnimVal(el, attr);
        return typeof s === 'string' ? s : null;
    }

    function format(n) {
        for (var p = 1; p < 10; p++) {
            var shortest = Number(n.toPrecision(p));
            if (Math.fround(shortest) === n) return String(shortest);
        }
        return String(n);
    }

    var LENGTH_UNITS = [null, '', '%', 'em', 'ex', 'px', 'cm', 'mm', 'in', 'pt', 'pc'];
    var ABSOLUTE_PX = { 1: 1, 5: 1, 6: 96 / 2.54, 7: 96 / 25.4, 8: 96, 9: 4 / 3, 10: 16 };

    function parseLength(str) {
        var m = LENGTH_RE.exec(str);
        if (!m) return null;
        var unit = (m[2] || '').toLowerCase();
        var u = LENGTH_UNITS.indexOf(unit);
        if (u < 1) return null;
        var n = Math.fround(parseFloat(m[1]));
        return isFinite(n) ? { n: n, u: u } : null;
    }

    function formatLength(v) {
        return format(v.n) + LENGTH_UNITS[v.u];
    }

    var ANGLE_UNITS = [null, '', 'deg', 'rad', 'grad', 'turn'];
    var DEG_PER = [0, 1, 1, 180 / Math.PI, 0.9, 360];

    function parseAngle(str) {
        var m = LENGTH_RE.exec(str);
        if (!m) return null;
        var u = ANGLE_UNITS.indexOf((m[2] || '').toLowerCase());
        if (u < 1) return null;
        var n = Math.fround(parseFloat(m[1]));
        return isFinite(n) ? { n: n, u: u } : null;
    }

    function formatAngle(v) {
        return format(v.n) + ANGLE_UNITS[v.u];
    }

    function fontSizeOf(el) {
        try {
            var px = parseFloat(global.getComputedStyle(el).fontSize);
            if (px > 0) return px;
        } catch (e) {}
        return 16;
    }

    function isSvgRoot(el) {
        return el.namespaceURI === 'http://www.w3.org/2000/svg' && el.localName === 'svg';
    }

    function viewportSize(el) {
        var svg = el.parentElement;
        while (svg && !isSvgRoot(svg)) svg = svg.parentElement;
        if (!svg) {
            if (!isSvgRoot(el) || !el.isConnected) return [0, 0];
            var own = el.getBoundingClientRect();
            return [own.width, own.height];
        }
        var vb = (svg.getAttribute('viewBox') || '').trim().split(/[\s,]+/).map(Number);
        if (vb.length === 4 && vb.every(isFinite) && vb[2] > 0 && vb[3] > 0) return [vb[2], vb[3]];
        var r = svg.getBoundingClientRect();
        var w = svg.width.baseVal, h = svg.height.baseVal;
        return [w.unitType === 2 ? r.width : w.value, h.unitType === 2 ? r.height : h.value];
    }

    function lengthFactor(owner, u) {
        if (ABSOLUTE_PX[u]) return ABSOLUTE_PX[u];
        if (!owner) return u === 3 ? 16 : u === 4 ? 8 : 1;
        if (u === 3) return fontSizeOf(owner.el);
        if (u === 4) return fontSizeOf(owner.el) / 2;
        var vp = viewportSize(owner.el);
        var base = owner.dir === 'x' ? vp[0] : owner.dir === 'y' ? vp[1] : Math.sqrt((vp[0] * vp[0] + vp[1] * vp[1]) / 2);
        return base / 100;
    }

    function guardWritable(s) {
        if (s.readOnly) throw domError('The object is read-only.', 'NoModificationAllowedError');
    }

    function SVGLength() { illegalConstructor(); }
    function SVGAngle() { illegalConstructor(); }
    function SVGNumber() { illegalConstructor(); }

    function detachedValue(init) {
        var v = init;
        return { read: function () { return v; }, write: function (n, u) { v = { n: n, u: u }; } };
    }

    function lengthUserValue(s) {
        var v = s.read();
        return clampFloat(v.n * lengthFactor(s.owner, v.u));
    }

    function setLength(s, n, u) {
        guardWritable(s);
        s.write(Math.fround(n), u);
    }

    var lengthProto = SVGLength.prototype;
    accessor(lengthProto, 'unitType', function () { return slot(this).read().u; });
    accessor(lengthProto, 'value', function () { return lengthUserValue(slot(this)); }, function (x) {
        var s = slot(this);
        var n = toFloat(x);
        guardWritable(s);
        var u = s.read().u;
        var f = lengthFactor(s.owner, u);
        setLength(s, f ? n / f : 0, u);
    });
    accessor(lengthProto, 'valueInSpecifiedUnits', function () { return slot(this).read().n; }, function (x) {
        var s = slot(this);
        var n = toFloat(x);
        setLength(s, n, s.read().u);
    });
    accessor(lengthProto, 'valueAsString', function () { return formatLength(slot(this).read()); }, function (x) {
        var s = slot(this);
        var v = parseLength(String(x));
        if (!v) throw domError('The value provided is not a valid length.', 'SyntaxError');
        setLength(s, v.n, v.u);
    });
    method(lengthProto, 'newValueSpecifiedUnits', function (unit, value) {
        var s = slot(this);
        if (arguments.length < 2) throw new TypeError('2 arguments required');
        var u = toUint16(unit);
        var n = toFloat(value);
        if (u < 1 || u > 10) throw domError('Invalid unit type.', 'NotSupportedError');
        setLength(s, n, u);
    });
    method(lengthProto, 'convertToSpecifiedUnits', function (unit) {
        var s = slot(this);
        if (arguments.length < 1) throw new TypeError('1 argument required');
        var u = toUint16(unit);
        if (u < 1 || u > 10) throw domError('Invalid unit type.', 'NotSupportedError');
        var px = lengthUserValue(s);
        var f = lengthFactor(s.owner, u);
        setLength(s, f ? clampFloat(px / f) : 0, u);
    });
    defineInterface('SVGLength', SVGLength, {
        SVG_LENGTHTYPE_UNKNOWN: 0, SVG_LENGTHTYPE_NUMBER: 1, SVG_LENGTHTYPE_PERCENTAGE: 2,
        SVG_LENGTHTYPE_EMS: 3, SVG_LENGTHTYPE_EXS: 4, SVG_LENGTHTYPE_PX: 5, SVG_LENGTHTYPE_CM: 6,
        SVG_LENGTHTYPE_MM: 7, SVG_LENGTHTYPE_IN: 8, SVG_LENGTHTYPE_PT: 9, SVG_LENGTHTYPE_PC: 10
    });

    var angleProto = SVGAngle.prototype;
    function angleDegrees(v) {
        return clampFloat(v.n * DEG_PER[v.u]);
    }
    function setAngle(s, n, u) {
        guardWritable(s);
        s.write(Math.fround(clampFloat(n)), u);
    }
    accessor(angleProto, 'unitType', function () {
        var u = slot(this).read().u;
        return u === 5 ? 0 : u;
    });
    accessor(angleProto, 'value', function () { return angleDegrees(slot(this).read()); }, function (x) {
        var s = slot(this);
        var n = toFloat(x);
        var u = s.read().u;
        setAngle(s, n / DEG_PER[u], u);
    });
    accessor(angleProto, 'valueInSpecifiedUnits', function () { return slot(this).read().n; }, function (x) {
        var s = slot(this);
        setAngle(s, toFloat(x), s.read().u);
    });
    accessor(angleProto, 'valueAsString', function () { return formatAngle(slot(this).read()); }, function (x) {
        var s = slot(this);
        var v = parseAngle(String(x));
        if (!v) throw domError('The value provided is not a valid angle.', 'SyntaxError');
        setAngle(s, v.n, v.u);
    });
    method(angleProto, 'newValueSpecifiedUnits', function (unit, value) {
        var s = slot(this);
        if (arguments.length < 2) throw new TypeError('2 arguments required');
        var u = toUint16(unit);
        var n = toFloat(value);
        if (u < 1 || u > 4) throw domError('Invalid unit type.', 'NotSupportedError');
        setAngle(s, n, u);
    });
    method(angleProto, 'convertToSpecifiedUnits', function (unit) {
        var s = slot(this);
        if (arguments.length < 1) throw new TypeError('1 argument required');
        var u = toUint16(unit);
        if (u < 1 || u > 4) throw domError('Invalid unit type.', 'NotSupportedError');
        var v = s.read();
        setAngle(s, v.n * DEG_PER[v.u] / DEG_PER[u], u);
    });
    defineInterface('SVGAngle', SVGAngle, {
        SVG_ANGLETYPE_UNKNOWN: 0, SVG_ANGLETYPE_UNSPECIFIED: 1, SVG_ANGLETYPE_DEG: 2,
        SVG_ANGLETYPE_RAD: 3, SVG_ANGLETYPE_GRAD: 4
    });

    accessor(SVGNumber.prototype, 'value', function () { return slot(this).value; }, function (x) {
        slot(this).value = toFloat(x);
    });
    defineInterface('SVGNumber', SVGNumber);

    function SVGUnitTypes() { illegalConstructor(); }
    defineInterface('SVGUnitTypes', SVGUnitTypes, {
        SVG_UNIT_TYPE_UNKNOWN: 0, SVG_UNIT_TYPE_USERSPACEONUSE: 1, SVG_UNIT_TYPE_OBJECTBOUNDINGBOX: 2
    });

    function animatedInterface(name) {
        var ctor = function () { illegalConstructor(); };
        defineInterface(name, ctor);
        return ctor;
    }

    var AnimatedLength = animatedInterface('SVGAnimatedLength');
    var AnimatedAngle = animatedInterface('SVGAnimatedAngle');
    var AnimatedNumber = animatedInterface('SVGAnimatedNumber');
    var AnimatedInteger = animatedInterface('SVGAnimatedInteger');
    var AnimatedEnumeration = animatedInterface('SVGAnimatedEnumeration');
    var AnimatedBoolean = animatedInterface('SVGAnimatedBoolean');
    var AnimatedString = animatedInterface('SVGAnimatedString');

    function valueAccessors(Ctor) {
        accessor(Ctor.prototype, 'baseVal', function () { return slot(this).base; });
        accessor(Ctor.prototype, 'animVal', function () { return slot(this).anim; });
    }
    valueAccessors(AnimatedLength);
    valueAccessors(AnimatedAngle);

    function primitiveAccessors(Ctor) {
        accessor(Ctor.prototype, 'baseVal', function () { return slot(this).get(false); }, function (v) { slot(this).set(v); });
        accessor(Ctor.prototype, 'animVal', function () { return slot(this).get(true); });
    }
    [AnimatedNumber, AnimatedInteger, AnimatedEnumeration, AnimatedBoolean, AnimatedString].forEach(primitiveAccessors);

    function attrText(el, attr, anim) {
        var s = anim ? animString(el, attr) : null;
        return s === null ? el.getAttribute(attr) : s;
    }

    function lengthSlot(el, attr, def, dir, anim) {
        var fallback = parseLength(def);
        var s = {
            readOnly: anim,
            owner: { el: el, dir: dir },
            read: function () {
                var t = attrText(el, attr, anim);
                return (t === null ? null : parseLength(t)) || fallback;
            },
            write: function (n, u) { el.setAttribute(attr, formatLength({ n: n, u: u })); }
        };
        return s;
    }

    function angleSlot(el, attr, anim) {
        return {
            readOnly: anim,
            read: function () {
                var t = attrText(el, attr, anim);
                return (t === null ? null : parseAngle(t)) || { n: 0, u: 1 };
            },
            write: function (n, u) { el.setAttribute(attr, formatAngle({ n: n, u: u })); }
        };
    }

    var X_ATTRS = { x: 1, cx: 1, x1: 1, x2: 1, width: 1, rx: 1, refX: 1, markerWidth: 1, fx: 1, textLength: 1 };
    var Y_ATTRS = { y: 1, cy: 1, y1: 1, y2: 1, height: 1, ry: 1, refY: 1, markerHeight: 1, fy: 1 };

    function lengthAnimated(el, def) {
        var attr = def.attr;
        var dir = X_ATTRS[attr] ? 'x' : Y_ATTRS[attr] ? 'y' : 'xy';
        var d = def.def || '0';
        return make(AnimatedLength, {
            base: make(SVGLength, lengthSlot(el, attr, d, dir, false)),
            anim: make(SVGLength, lengthSlot(el, attr, d, dir, true))
        });
    }

    function angleAnimated(el, def) {
        return make(AnimatedAngle, {
            base: make(SVGAngle, angleSlot(el, def.attr, false)),
            anim: make(SVGAngle, angleSlot(el, def.attr, true))
        });
    }

    function numberParts(text, re, count) {
        var m = text === null ? null : re.exec(text);
        if (!m) return null;
        var a = Number(m[1]);
        var b = m[2] === undefined ? a : Number(m[2]);
        return count === 1 && m[2] !== undefined ? null : [a, b];
    }

    function pairAnimated(el, def, re, convert) {
        var attr = def.attr, idx = def.index || 0, fallback = def.def;
        var pair = def.pair;
        function parts(anim) {
            var r = numberParts(attrText(el, attr, anim), pair ? re.pair : re.single, pair ? 2 : 1);
            return r || [fallback, fallback];
        }
        return {
            get: function (anim) { return parts(anim)[idx]; },
            set: function (v) {
                var n = convert(v);
                var p = parts(false);
                p[idx] = n;
                el.setAttribute(attr, pair ? format(p[0]) + ' ' + format(p[1]) : format(n));
            }
        };
    }

    var NUMBER_PARSERS = { single: NUMBER_RE, pair: NUMBER_PAIR_RE };
    var INTEGER_PARSERS = { single: INTEGER_RE, pair: INTEGER_PAIR_RE };

    function numberAnimated(el, def) {
        var s = pairAnimated(el, def, NUMBER_PARSERS, toFloat);
        if (def.attr === 'offset' && el.localName === 'stop') {
            return make(AnimatedNumber, {
                get: function (anim) {
                    var t = attrText(el, 'offset', anim);
                    var m = t === null ? null : OFFSET_RE.exec(t);
                    if (!m) return def.def;
                    var n = parseFloat(m[1]) / (m[2] ? 100 : 1);
                    return Math.min(1, Math.max(0, n));
                },
                set: s.set
            });
        }
        return make(AnimatedNumber, s);
    }

    function integerAnimated(el, def) {
        return make(AnimatedInteger, pairAnimated(el, def, INTEGER_PARSERS, toLong));
    }

    function booleanAnimated(el, def) {
        return make(AnimatedBoolean, {
            get: function (anim) { return attrText(el, def.attr, anim) === 'true'; },
            set: function (v) { el.setAttribute(def.attr, v ? 'true' : 'false'); }
        });
    }

    function stringAnimated(el, def) {
        return make(AnimatedString, {
            get: function (anim) {
                var t = attrText(el, def.attr, anim);
                return t === null ? '' : t;
            },
            set: function (v) { el.setAttribute(def.attr, String(v)); }
        });
    }

    function enumerationAnimated(el, def) {
        var words = def.words;
        function read(anim) {
            var t = attrText(el, def.attr, anim);
            var i = t === null ? -1 : words.indexOf(t.replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g, ''));
            return i < 0 ? def.def : i + 1;
        }
        return make(AnimatedEnumeration, {
            get: read,
            set: function (v) {
                var n = toUint16(v);
                if (n < 1 || n > words.length) throw new TypeError('The enumeration value is out of range');
                el.setAttribute(def.attr, words[n - 1]);
            }
        });
    }

    function orientTypeAnimated(el) {
        function read(anim) {
            var t = attrText(el, 'orient', anim);
            t = t === null ? '' : t.trim();
            if (t === 'auto') return 1;
            if (t === 'auto-start-reverse') return 0;
            return 2;
        }
        return make(AnimatedEnumeration, {
            get: read,
            set: function (v) {
                var n = toUint16(v);
                if (n !== 1 && n !== 2) throw new TypeError('The enumeration value is out of range');
                if (n === 1) el.setAttribute('orient', 'auto');
                else if (read(false) !== 2) el.setAttribute('orient', '0');
            }
        });
    }

    var KINDS = {
        length: lengthAnimated, angle: angleAnimated, number: numberAnimated, integer: integerAnimated,
        boolean: booleanAnimated, string: stringAnimated, enumeration: enumerationAnimated, orientType: orientTypeAnimated
    };

    var cache = new WeakMap();

    function define(iface, prop, kind, def) {
        var C = global[iface];
        if (typeof C !== 'function') return;
        def.attr = def.attr || prop;
        accessor(C.prototype, prop, function () {
            if (this === C.prototype || !C.prototype.isPrototypeOf(this)) throw new TypeError('Illegal invocation');
            var per = cache.get(this);
            if (!per) { per = {}; cache.set(this, per); }
            var key = iface + '.' + prop;
            return per[key] || (per[key] = KINDS[kind](this, def));
        });
    }

    var UNITS = ['userSpaceOnUse', 'objectBoundingBox'];
    var EDGE = ['duplicate', 'wrap', 'none'];

    var TRANSFER_TYPES = ['identity', 'table', 'discrete', 'linear', 'gamma'];
    var BLEND_MODES = ['normal', 'multiply', 'screen', 'darken', 'lighten', 'overlay',
        'color-dodge', 'color-burn', 'hard-light', 'soft-light', 'difference', 'exclusion', 'hue', 'saturation',
        'color', 'luminosity'];
    var COLOR_MATRIX_TYPES = ['matrix', 'saturate', 'hueRotate', 'luminanceToAlpha'];
    var COMPOSITE_OPERATORS = ['over', 'in', 'out', 'atop', 'xor', 'arithmetic'];
    var CHANNELS = ['R', 'G', 'B', 'A'];
    var MORPHOLOGY_OPERATORS = ['erode', 'dilate'];
    var TURBULENCE_TYPES = ['fractalNoise', 'turbulence'];
    var STITCH_TYPES = ['stitch', 'noStitch'];
    var SPREAD_METHODS = ['pad', 'reflect', 'repeat'];
    var MARKER_UNITS = ['userSpaceOnUse', 'strokeWidth'];
    var LENGTH_ADJUST = ['spacing', 'spacingAndGlyphs'];
    var PATH_METHODS = ['align', 'stretch'];
    var PATH_SPACING = ['auto', 'exact'];

    var FE_PRIMITIVES = ['Blend', 'ColorMatrix', 'ComponentTransfer', 'Composite', 'ConvolveMatrix',
        'DiffuseLighting', 'DisplacementMap', 'DropShadow', 'Flood', 'GaussianBlur', 'Image', 'Merge',
        'Morphology', 'Offset', 'SpecularLighting', 'Tile', 'Turbulence'].map(function (n) { return 'SVGFE' + n + 'Element'; });

    var CONSTANT_SETS = [
        ['SVGComponentTransferFunctionElement', 'SVG_FECOMPONENTTRANSFER_TYPE_', TRANSFER_TYPES],
        ['SVGFEBlendElement', 'SVG_FEBLEND_MODE_', BLEND_MODES],
        ['SVGFEColorMatrixElement', 'SVG_FECOLORMATRIX_TYPE_', COLOR_MATRIX_TYPES],
        ['SVGFECompositeElement', 'SVG_FECOMPOSITE_OPERATOR_', COMPOSITE_OPERATORS],
        ['SVGFEConvolveMatrixElement', 'SVG_EDGEMODE_', EDGE],
        ['SVGFEGaussianBlurElement', 'SVG_EDGEMODE_', EDGE],
        ['SVGFEDisplacementMapElement', 'SVG_CHANNEL_', CHANNELS],
        ['SVGFEMorphologyElement', 'SVG_MORPHOLOGY_OPERATOR_', MORPHOLOGY_OPERATORS],
        ['SVGFETurbulenceElement', 'SVG_TURBULENCE_TYPE_', TURBULENCE_TYPES],
        ['SVGFETurbulenceElement', 'SVG_STITCHTYPE_', STITCH_TYPES],
        ['SVGGradientElement', 'SVG_SPREADMETHOD_', SPREAD_METHODS],
        ['SVGMarkerElement', 'SVG_MARKERUNITS_', MARKER_UNITS],
        ['SVGMarkerElement', 'SVG_MARKER_ORIENT_', ['auto', 'angle']],
        ['SVGTextContentElement', 'LENGTHADJUST_', LENGTH_ADJUST],
        ['SVGTextPathElement', 'TEXTPATH_METHODTYPE_', PATH_METHODS],
        ['SVGTextPathElement', 'TEXTPATH_SPACINGTYPE_', PATH_SPACING]
    ];

    CONSTANT_SETS.forEach(function (set) {
        var C = global[set[0]];
        if (typeof C !== 'function') return;
        var consts = {};
        consts[set[1] + 'UNKNOWN'] = 0;
        set[2].forEach(function (w, i) { consts[set[1] + w.toUpperCase().replace(/-/g, '_')] = i + 1; });
        defineConstants(C, consts);
    });

    function lengths(iface, names, defs) {
        names.split(' ').forEach(function (n) {
            define(iface, n, 'length', { def: defs && defs[n] });
        });
    }

    function numbers(iface, names, def) {
        names.split(' ').forEach(function (n) { define(iface, n, 'number', { def: def || 0 }); });
    }

    function pairs(iface, attr, xName, yName, kind, def) {
        define(iface, xName, kind, { attr: attr, index: 0, pair: true, def: def });
        define(iface, yName, kind, { attr: attr, index: 1, pair: true, def: def });
    }

    function enums(iface, prop, words, def, attr) {
        define(iface, prop, 'enumeration', { words: words, def: def, attr: attr });
    }

    var BOX = { x: '-10%', y: '-10%', width: '120%', height: '120%' };
    var PRIMITIVE_BOX = { x: '0%', y: '0%', width: '100%', height: '100%' };
    var RECT4 = 'x y width height';

    lengths('SVGSVGElement', RECT4, { width: '100%', height: '100%' });
    lengths('SVGRectElement', RECT4 + ' rx ry');
    lengths('SVGCircleElement', 'cx cy r');
    lengths('SVGEllipseElement', 'cx cy rx ry');
    lengths('SVGLineElement', 'x1 y1 x2 y2');
    ['SVGImageElement', 'SVGForeignObjectElement', 'SVGUseElement', 'SVGPatternElement'].forEach(function (i) { lengths(i, RECT4); });
    lengths('SVGMaskElement', RECT4, BOX);
    lengths('SVGFilterElement', RECT4, BOX);
    FE_PRIMITIVES.forEach(function (i) {
        lengths(i, RECT4, PRIMITIVE_BOX);
        define(i, 'result', 'string', {});
    });
    lengths('SVGMarkerElement', 'refX refY markerWidth markerHeight', { markerWidth: '3', markerHeight: '3' });
    lengths('SVGLinearGradientElement', 'x1 y1 x2 y2', { x1: '0%', y1: '0%', x2: '100%', y2: '0%' });
    lengths('SVGRadialGradientElement', 'cx cy r fx fy fr', { cx: '50%', cy: '50%', r: '50%', fx: '50%', fy: '50%', fr: '0%' });
    lengths('SVGTextContentElement', 'textLength');
    lengths('SVGTextPathElement', 'startOffset');

    define('SVGMarkerElement', 'orientAngle', 'angle', { attr: 'orient' });
    define('SVGMarkerElement', 'orientType', 'orientType', {});
    enums('SVGMarkerElement', 'markerUnits', MARKER_UNITS, 2);
    enums('SVGClipPathElement', 'clipPathUnits', UNITS, 1);
    enums('SVGComponentTransferFunctionElement', 'type', TRANSFER_TYPES, 1);
    enums('SVGFEBlendElement', 'mode', BLEND_MODES, 1);
    enums('SVGFEColorMatrixElement', 'type', COLOR_MATRIX_TYPES, 1);
    enums('SVGFECompositeElement', 'operator', COMPOSITE_OPERATORS, 1);
    enums('SVGFEConvolveMatrixElement', 'edgeMode', EDGE, 1);
    enums('SVGFEGaussianBlurElement', 'edgeMode', EDGE, 3);
    enums('SVGFEDisplacementMapElement', 'xChannelSelector', CHANNELS, 4);
    enums('SVGFEDisplacementMapElement', 'yChannelSelector', CHANNELS, 4);
    enums('SVGFEMorphologyElement', 'operator', MORPHOLOGY_OPERATORS, 1);
    enums('SVGFETurbulenceElement', 'stitchTiles', STITCH_TYPES, 2);
    enums('SVGFETurbulenceElement', 'type', TURBULENCE_TYPES, 2);
    enums('SVGFilterElement', 'filterUnits', UNITS, 2);
    enums('SVGFilterElement', 'primitiveUnits', UNITS, 1);
    enums('SVGGradientElement', 'gradientUnits', UNITS, 2);
    enums('SVGGradientElement', 'spreadMethod', SPREAD_METHODS, 1);
    enums('SVGMaskElement', 'maskUnits', UNITS, 2);
    enums('SVGMaskElement', 'maskContentUnits', UNITS, 1);
    enums('SVGPatternElement', 'patternUnits', UNITS, 2);
    enums('SVGPatternElement', 'patternContentUnits', UNITS, 1);
    enums('SVGTextContentElement', 'lengthAdjust', LENGTH_ADJUST, 1);
    enums('SVGTextPathElement', 'method', PATH_METHODS, 1);
    enums('SVGTextPathElement', 'spacing', PATH_SPACING, 2);

    numbers('SVGComponentTransferFunctionElement', 'intercept offset');
    numbers('SVGComponentTransferFunctionElement', 'slope amplitude exponent', 1);
    numbers('SVGFECompositeElement', 'k1 k2 k3 k4');
    numbers('SVGFEConvolveMatrixElement', 'bias');
    numbers('SVGFEConvolveMatrixElement', 'divisor', 1);
    numbers('SVGFEDiffuseLightingElement', 'surfaceScale diffuseConstant', 1);
    numbers('SVGFESpecularLightingElement', 'surfaceScale specularConstant specularExponent', 1);
    numbers('SVGFEDisplacementMapElement', 'scale');
    numbers('SVGFEDistantLightElement', 'azimuth elevation');
    numbers('SVGFEOffsetElement', 'dx dy');
    numbers('SVGFEPointLightElement', 'x y z');
    numbers('SVGFESpotLightElement', 'x y z pointsAtX pointsAtY pointsAtZ limitingConeAngle');
    numbers('SVGFESpotLightElement', 'specularExponent', 1);
    numbers('SVGFETurbulenceElement', 'seed');
    numbers('SVGGeometryElement', 'pathLength');
    numbers('SVGStopElement', 'offset');
    numbers('SVGFEDropShadowElement', 'dx dy', 2);
    pairs('SVGFEConvolveMatrixElement', 'kernelUnitLength', 'kernelUnitLengthX', 'kernelUnitLengthY', 'number', 0);
    pairs('SVGFEDiffuseLightingElement', 'kernelUnitLength', 'kernelUnitLengthX', 'kernelUnitLengthY', 'number', 0);
    pairs('SVGFESpecularLightingElement', 'kernelUnitLength', 'kernelUnitLengthX', 'kernelUnitLengthY', 'number', 0);
    pairs('SVGFEDropShadowElement', 'stdDeviation', 'stdDeviationX', 'stdDeviationY', 'number', 2);
    pairs('SVGFEGaussianBlurElement', 'stdDeviation', 'stdDeviationX', 'stdDeviationY', 'number', 0);
    pairs('SVGFEMorphologyElement', 'radius', 'radiusX', 'radiusY', 'number', 0);
    pairs('SVGFETurbulenceElement', 'baseFrequency', 'baseFrequencyX', 'baseFrequencyY', 'number', 0);
    pairs('SVGFEConvolveMatrixElement', 'order', 'orderX', 'orderY', 'integer', 3);
    define('SVGFEConvolveMatrixElement', 'targetX', 'integer', { def: 0 });
    define('SVGFEConvolveMatrixElement', 'targetY', 'integer', { def: 0 });
    define('SVGFETurbulenceElement', 'numOctaves', 'integer', { def: 1 });
    define('SVGFEConvolveMatrixElement', 'preserveAlpha', 'boolean', {});

    ['SVGFEBlendElement', 'SVGFEColorMatrixElement', 'SVGFECompositeElement', 'SVGFEConvolveMatrixElement',
        'SVGFEDiffuseLightingElement', 'SVGFEDisplacementMapElement', 'SVGFEDropShadowElement',
        'SVGFEGaussianBlurElement', 'SVGFEMergeNodeElement', 'SVGFEMorphologyElement', 'SVGFEOffsetElement',
        'SVGFESpecularLightingElement', 'SVGFEComponentTransferElement', 'SVGFETileElement'].forEach(function (i) {
        define(i, 'in1', 'string', { attr: 'in' });
    });
    ['SVGFEBlendElement', 'SVGFECompositeElement', 'SVGFEDisplacementMapElement'].forEach(function (i) {
        define(i, 'in2', 'string', {});
    });
    define('SVGElement', 'className', 'string', { attr: 'class' });

    var SVGSVG = global.SVGSVGElement && global.SVGSVGElement.prototype;
    if (SVGSVG) {
        method(SVGSVG, 'createSVGLength', function () {
            return make(SVGLength, detachedValue({ n: 0, u: 1 }));
        });
        method(SVGSVG, 'createSVGAngle', function () {
            return make(SVGAngle, detachedValue({ n: 0, u: 1 }));
        });
        method(SVGSVG, 'createSVGNumber', function () {
            return make(SVGNumber, { value: 0 });
        });
    }

    var marker = global.SVGMarkerElement && global.SVGMarkerElement.prototype;
    if (marker) {
        method(marker, 'setOrientToAuto', function () { this.setAttribute('orient', 'auto'); });
        method(marker, 'setOrientToAngle', function (angle) {
            var s = angle && slots.get(angle);
            if (!s || !(angle instanceof SVGAngle)) throw new TypeError('The provided value is not an SVGAngle');
            this.setAttribute('orient', formatAngle(s.read()));
        });
    }
})(this);
