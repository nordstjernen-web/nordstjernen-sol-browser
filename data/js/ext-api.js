/* Nordstjernen — WebExtensions API for content scripts, extension pages and background scripts. */
(function (N) {
  var P = Promise, AI = Array.isArray, OK = Object.keys, RA = Reflect.apply;
  var G = N.G || globalThis;

  function trace() {
    if (!N.dbg) return;
    try {
      G.console.warn('[extension] ' + Array.prototype.map.call(arguments, function (a) {
        var t = typeof a === 'string' ? a : JSON.stringify(a);
        return t && t.length > 300 ? t.slice(0, 300) + '…' : t;
      }).join(' '));
    } catch (e) {}
  }

  function jclone(v) {
    if (v === undefined) return undefined;
    try { return JSON.parse(JSON.stringify(v)); } catch (e) { return undefined; }
  }

  function event() {
    var list = [];
    return {
      addListener: function (f) { if (typeof f === 'function' && list.indexOf(f) < 0) list.push(f); },
      removeListener: function (f) { var i = list.indexOf(f); if (i >= 0) list.splice(i, 1); },
      hasListener: function (f) { return list.indexOf(f) >= 0; },
      hasListeners: function () { return list.length > 0; },
      list: list,
      fire: function () {
        var args = arguments;
        list.slice().forEach(function (f) {
          try { f.apply(null, args); } catch (e) { try { G.console.error('[extension]', e); } catch (_) {} }
        });
      }
    };
  }

  function asyncApi(f) {
    return function () {
      var args = Array.prototype.slice.call(arguments);
      var cb = typeof args[args.length - 1] === 'function' ? args.pop() : null;
      var p;
      try { p = P.resolve(f.apply(this, args)); } catch (e) { p = P.reject(e); }
      if (!cb) return p;
      p.then(function (v) { cb(v); }, function () { cb(); });
    };
  }

  function wrapAsync(obj, names) {
    names.forEach(function (n) { obj[n] = asyncApi(obj[n]); });
    return obj;
  }

  function dispatch(list, msg, sender) {
    return new P(function (resolve) {
      var done = false, waiting = false;
      function reply(v) {
        if (done) return;
        done = true;
        resolve({ handled: true, value: jclone(v) });
      }
      list.slice().forEach(function (f) {
        var r;
        try { r = f(msg, sender, reply); } catch (e) {
          try { G.console.error('[extension]', e); } catch (_) {}
          return;
        }
        if (r === true) waiting = true;
        else if (r && typeof r.then === 'function') {
          waiting = true;
          r.then(reply, function () { reply(undefined); });
        }
      });
      if (!done && !waiting) { done = true; resolve({ handled: false }); }
    });
  }

  function storageArea(X, name) {
    var changed = event();
    function read(keys) {
      var out = {};
      function take(k, fallback, has) {
        var v = X.kg(name, k);
        if (v !== undefined) out[k] = v;
        else if (has) out[k] = fallback;
      }
      if (keys == null) X.kk(name).forEach(function (k) { take(k); });
      else if (typeof keys === 'string') take(keys);
      else if (AI(keys)) keys.forEach(function (k) { take(String(k)); });
      else OK(keys).forEach(function (k) { take(k, keys[k], true); });
      return out;
    }
    function listed(keys) { return keys == null ? [] : AI(keys) ? keys.map(String) : [String(keys)]; }
    var area = {
      get: function (keys) { return read(keys); },
      getKeys: function () { return X.kk(name); },
      getBytesInUse: function () { return 0; },
      set: function (items) {
        var changes = {};
        OK(items || {}).forEach(function (k) {
          var next = jclone(items[k]);
          if (next === undefined) return;
          if (changed.hasListeners()) changes[k] = { oldValue: X.kg(name, k), newValue: next };
          X.ks(name, k, next);
        });
        if (OK(changes).length) changed.fire(changes, name);
      },
      remove: function (keys) {
        var changes = {};
        listed(keys).forEach(function (k) {
          if (changed.hasListeners()) {
            var old = X.kg(name, k);
            if (old !== undefined) changes[k] = { oldValue: old };
          }
          X.kd(name, k);
        });
        if (OK(changes).length) changed.fire(changes, name);
      },
      clear: function () { X.kc(name); },
      setAccessLevel: function () {},
      onChanged: changed
    };
    return wrapAsync(area, ['get', 'getKeys', 'getBytesInUse', 'set', 'remove', 'clear', 'setAccessLevel']);
  }

  function storageApi(X) {
    var all = event();
    var api = { onChanged: all };
    ['local', 'sync', 'managed', 'session'].forEach(function (name) {
      api[name] = storageArea(X, name);
      api[name].onChanged.addListener(function (changes) { all.fire(changes, name); });
    });
    return api;
  }

  function i18nApi(X, manifest) {
    var catalogue = null;
    function load() {
      if (catalogue) return catalogue;
      catalogue = {};
      var ui = N.l();
      var langs = [ui.replace('-', '_'), ui.split('-')[0], manifest().default_locale || 'en'];
      langs.forEach(function (lang) {
        var text = X.f('_locales/' + lang + '/messages.json');
        if (!text) return;
        var parsed;
        try { parsed = JSON.parse(text); } catch (e) { return; }
        OK(parsed).forEach(function (k) {
          var key = k.toLowerCase();
          if (!(key in catalogue)) catalogue[key] = parsed[k];
        });
      });
      return catalogue;
    }
    function getMessage(name, subs) {
      name = String(name == null ? '' : name);
      if (name === '@@extension_id') return X.host;
      if (name === '@@ui_locale') return N.l().replace('-', '_');
      if (name === '@@bidi_dir') return 'ltr';
      var entry = load()[name.toLowerCase()];
      if (!entry || typeof entry.message !== 'string') return '';
      var list = subs == null ? [] : AI(subs) ? subs : [subs];
      var holders = {};
      OK(entry.placeholders || {}).forEach(function (k) { holders[k.toLowerCase()] = entry.placeholders[k]; });
      function positional(s) {
        return s.replace(/\$(\d)/g, function (_, d) { return list[d - 1] != null ? String(list[d - 1]) : ''; });
      }
      var text = entry.message.replace(/\$([a-z0-9_@]+)\$/gi, function (_, n) {
        var h = holders[n.toLowerCase()];
        return h && typeof h.content === 'string' ? positional(h.content) : '';
      });
      return positional(text).replace(/\$\$/g, '$');
    }
    return {
      getMessage: getMessage,
      getUILanguage: function () { return N.l(); },
      getAcceptLanguages: asyncApi(function () { return [N.l()]; }),
      detectLanguage: asyncApi(function () { return { isReliable: false, languages: [] }; })
    };
  }

  function dnrApi(X) {
    function load(area) { var v = X.kg(area, 'rules'); return AI(v) ? v : []; }
    function filtered(rules, filter) {
      return filter && AI(filter.ruleIds)
        ? rules.filter(function (r) { return filter.ruleIds.indexOf(r.id) >= 0; }) : rules;
    }
    function update(area, options) {
      options = options || {};
      var remove = options.removeRuleIds || [], add = jclone(options.addRules) || [];
      var rules = load(area).filter(function (r) { return remove.indexOf(r.id) < 0; });
      var ids = {};
      rules.forEach(function (r) { ids[r.id] = true; });
      add.forEach(function (r) {
        if (!r || typeof r.id !== 'number') throw new Error('Rule is missing an id.');
        if (ids[r.id]) throw new Error('Rule with id ' + r.id + ' does not have a unique ID.');
        if (r.condition && typeof r.condition.regexFilter === 'string' && !X.rx(r.condition.regexFilter))
          throw new Error('Rule with id ' + r.id + ' has an unsupported regexFilter.');
        ids[r.id] = true;
        rules.push(r);
      });
      X.ks(area, 'rules', rules);
      X.dr();
    }
    var api = {
      getDynamicRules: function (filter) { return filtered(load('_dnr'), filter); },
      getSessionRules: function (filter) { return filtered(load('_session_dnr'), filter); },
      updateDynamicRules: function (options) { update('_dnr', options); },
      updateSessionRules: function (options) { update('_session_dnr', options); },
      getEnabledRulesets: function () { return X.de(); },
      updateEnabledRulesets: function (options) {
        options = options || {};
        var overrides = X.kg('_dnr', 'enabled');
        if (!overrides || typeof overrides !== 'object') overrides = {};
        (options.disableRulesetIds || []).forEach(function (id) { overrides[id] = false; });
        (options.enableRulesetIds || []).forEach(function (id) { overrides[id] = true; });
        X.ks('_dnr', 'enabled', overrides);
        X.dr();
      },
      getAvailableStaticRuleCount: function () { return 300000; },
      getDisabledRuleIds: function () { return []; },
      updateStaticRules: function () {},
      isRegexSupported: function (options) {
        return options && X.rx(String(options.regex), options.isCaseSensitive !== false)
          ? { isSupported: true } : { isSupported: false, reason: 'syntaxError' };
      },
      getMatchedRules: function () { return { rulesMatchedInfo: [] }; },
      testMatchOutcome: function () { return { matchedRules: [] }; },
      setExtensionActionOptions: function () {}
    };
    wrapAsync(api, OK(api));
    api.onRuleMatchedDebug = event();
    api.MAX_NUMBER_OF_REGEX_RULES = 1000;
    api.MAX_NUMBER_OF_DYNAMIC_RULES = 30000;
    api.MAX_NUMBER_OF_UNSAFE_DYNAMIC_RULES = 5000;
    api.MAX_NUMBER_OF_SESSION_RULES = 5000;
    api.MAX_NUMBER_OF_UNSAFE_SESSION_RULES = 5000;
    api.MAX_NUMBER_OF_STATIC_RULESETS = 100;
    api.MAX_NUMBER_OF_ENABLED_STATIC_RULESETS = 50;
    api.MAX_NUMBER_OF_DISABLED_STATIC_RULES = 5000;
    api.GUARANTEED_MINIMUM_STATIC_RULES = 30000;
    api.GETMATCHEDRULES_QUOTA_INTERVAL = 10;
    api.MAX_GETMATCHEDRULES_CALLS_PER_INTERVAL = 20;
    api.DYNAMIC_RULESET_ID = '_dynamic';
    api.SESSION_RULESET_ID = '_session';
    return api;
  }

  function scriptingApi(X, call) {
    function load() { var v = X.kg('_scripting', 'scripts'); return AI(v) ? v : []; }
    function save(list) { X.ks('_scripting', 'scripts', list); }
    function wanted(filter) {
      return filter && AI(filter.ids) ? function (s) { return filter.ids.indexOf(s.id) >= 0; }
                                      : function () { return true; };
    }
    function injection(inj) {
      inj = inj || {};
      var out = { target: jclone(inj.target) || {}, files: jclone(inj.files), world: inj.world, css: inj.css };
      if (typeof inj.func === 'function')
        out.code = 'return (' + inj.func.toString() + ').apply(null,' + JSON.stringify(inj.args || []) + ')';
      return out;
    }
    var api = {
      registerContentScripts: function (scripts) {
        var list = load(), ids = {};
        list.forEach(function (s) { ids[s.id] = true; });
        (jclone(scripts) || []).forEach(function (s) {
          if (!s || typeof s.id !== 'string') throw new Error('Content script is missing an id.');
          if (ids[s.id]) throw new Error("Duplicate script ID '" + s.id + "'");
          ids[s.id] = true;
          list.push(s);
        });
        save(list);
      },
      updateContentScripts: function (scripts) {
        var list = load();
        (jclone(scripts) || []).forEach(function (s) {
          var found = list.filter(function (o) { return o.id === s.id; })[0];
          if (!found) throw new Error("Script with ID '" + s.id + "' does not exist");
          OK(s).forEach(function (k) { found[k] = s[k]; });
        });
        save(list);
      },
      unregisterContentScripts: function (filter) {
        var hit = wanted(filter);
        save(load().filter(function (s) { return !hit(s); }));
      },
      getRegisteredContentScripts: function (filter) { return load().filter(wanted(filter)); },
      executeScript: function (inj) { return call('exec', injection(inj)); },
      insertCSS: function (inj) { return call('css', injection(inj)).then(function () {}); },
      removeCSS: function (inj) {
        var a = injection(inj);
        a.remove = true;
        return call('css', a).then(function () {});
      }
    };
    return wrapAsync(api, OK(api));
  }

  function alarmsApi() {
    var alarms = {}, fired = event();
    function clear(name) {
      var a = alarms[name];
      if (!a) return false;
      G.clearTimeout(a.timer);
      delete alarms[name];
      return true;
    }
    function arm(a) {
      a.timer = G.setTimeout(function () {
        if (alarms[a.info.name] !== a) return;
        if (a.info.periodInMinutes) {
          a.info.scheduledTime = Date.now() + a.info.periodInMinutes * 60000;
          arm(a);
        } else {
          delete alarms[a.info.name];
        }
        fired.fire({ name: a.info.name, scheduledTime: a.info.scheduledTime, periodInMinutes: a.info.periodInMinutes });
      }, Math.max(0, a.info.scheduledTime - Date.now()));
    }
    var api = {
      create: function (name, info) {
        if (typeof name !== 'string') { info = name; name = ''; }
        info = info || {};
        clear(name);
        var when = typeof info.when === 'number' ? info.when
          : Date.now() + (info.delayInMinutes || info.periodInMinutes || 0) * 60000;
        var a = { info: { name: name, scheduledTime: when } };
        if (info.periodInMinutes) a.info.periodInMinutes = info.periodInMinutes;
        alarms[name] = a;
        arm(a);
      },
      get: function (name) { var a = alarms[name == null ? '' : name]; return a ? jclone(a.info) : undefined; },
      getAll: function () { return OK(alarms).map(function (n) { return jclone(alarms[n].info); }); },
      clear: function (name) { return clear(name == null ? '' : name); },
      clearAll: function () { OK(alarms).forEach(clear); return true; }
    };
    wrapAsync(api, OK(api));
    api.onAlarm = fired;
    return api;
  }

  function quiet(names) {
    var api = {};
    names.forEach(function (n) { api[n] = asyncApi(function () {}); });
    return api;
  }

  function makeApi(X, kind, wire) {
    var manifestCache = null;
    function manifest() {
      if (manifestCache === null) {
        try { manifestCache = JSON.parse(X.m()); } catch (e) { manifestCache = {}; }
      }
      return manifestCache;
    }
    function getURL(path) {
      path = String(path == null ? '' : path);
      return X.origin + (path.charAt(0) === '/' ? path : '/' + path);
    }
    var onMessage = event();
    var runtime = {
      id: X.id,
      lastError: null,
      getManifest: function () { return manifest(); },
      getURL: getURL,
      getPlatformInfo: asyncApi(function () { return { os: N.p(), arch: 'x86-64' }; }),
      getBrowserInfo: asyncApi(function () { return { name: 'Nordstjernen', vendor: 'Nordstjernen', version: '1' }; }),
      getContexts: asyncApi(function () { return []; }),
      setUninstallURL: asyncApi(function () {}),
      sendMessage: function () {
        var args = Array.prototype.slice.call(arguments);
        var cb = typeof args[args.length - 1] === 'function' ? args.pop() : null;
        var msg = args.length > 1 && typeof args[0] === 'string' ? args[1] : args[0];
        var p = P.resolve(wire.send(jclone(msg))).then(jclone);
        if (!cb) return p;
        p.then(function (v) { cb(v); }, function () { cb(); });
      },
      onMessage: onMessage,
      onMessageExternal: event(),
      onConnect: event(),
      onInstalled: event(),
      onStartup: event(),
      onSuspend: event(),
      onUpdateAvailable: event(),
      connect: function () { throw new Error('runtime.connect is not supported'); }
    };
    var api = {
      runtime: runtime,
      i18n: i18nApi(X, manifest),
      extension: { getURL: getURL, inIncognitoContext: false, isAllowedFileSchemeAccess: asyncApi(function () { return false; }) },
      storage: storageApi(X)
    };
    wire.listeners = onMessage.list;
    if (kind === 'content') return api;

    var call = wire.call;
    runtime.openOptionsPage = asyncApi(function () {
      var m = manifest();
      var page = (m.options_ui && m.options_ui.page) || m.options_page;
      if (page) return call('create', { url: getURL(page) }).then(function () {});
    });
    runtime.reload = function () {};
    api.declarativeNetRequest = dnrApi(X);
    api.scripting = scriptingApi(X, call);
    api.alarms = alarmsApi();
    api.permissions = wrapAsync({
      getAll: function () { return { permissions: manifest().permissions || [], origins: manifest().host_permissions || [] }; },
      contains: function () { return true; },
      request: function () { return true; },
      remove: function () { return false; }
    }, ['getAll', 'contains', 'request', 'remove']);
    api.permissions.onAdded = event();
    api.permissions.onRemoved = event();
    api.tabs = wrapAsync({
      query: function () { return call('tab').then(function (t) { return [t]; }); },
      get: function () { return call('tab'); },
      getCurrent: function () { return call('tab'); },
      reload: function () { return call('reload').then(function () {}); },
      update: function (id, props) {
        if (id && typeof id === 'object') props = id;
        return props && props.url ? call('navigate', { url: String(props.url) }) : call('tab');
      },
      create: function (props) { return call('create', { url: String((props && props.url) || '') }); },
      remove: function () {},
      sendMessage: function (id, msg, options) {
        return call('tabmsg', { msg: jclone(msg), frameId: options && options.frameId });
      }
    }, ['query', 'get', 'getCurrent', 'reload', 'update', 'create', 'remove', 'sendMessage']);
    ['onUpdated', 'onRemoved', 'onActivated', 'onCreated', 'onReplaced'].forEach(function (n) { api.tabs[n] = event(); });
    api.tabs.TAB_ID_NONE = -1;
    api.windows = wrapAsync({
      create: function (props) {
        var url = props && props.url;
        return call('create', { url: String(AI(url) ? url[0] : url || '') }).then(function () { return { id: 1 }; });
      },
      update: function () { return { id: 1 }; },
      get: function () { return { id: 1, focused: true, type: 'normal' }; },
      getCurrent: function () { return { id: 1, focused: true, type: 'normal' }; },
      getLastFocused: function () { return { id: 1, focused: true, type: 'normal' }; },
      getAll: function () { return [{ id: 1, focused: true, type: 'normal' }]; }
    }, ['create', 'update', 'get', 'getCurrent', 'getLastFocused', 'getAll']);
    api.windows.onFocusChanged = event();
    api.windows.WINDOW_ID_NONE = -1;
    api.windows.WINDOW_ID_CURRENT = -2;
    api.action = quiet(['setIcon', 'setTitle', 'setPopup', 'setBadgeText', 'setBadgeBackgroundColor',
      'setBadgeTextColor', 'enable', 'disable', 'openPopup']);
    api.action.getBadgeText = asyncApi(function () { return ''; });
    api.action.getTitle = asyncApi(function () { return manifest().name || ''; });
    api.action.onClicked = event();
    api.commands = { getAll: asyncApi(function () { return []; }), onCommand: event() };
    return api;
  }

  function installBackground() {
    var X = N[0], G = globalThis, post = G.postMessage.bind(G);
    var pending = {}, seq = 1;
    var wire = {
      send: function (msg) { return call('rtmsg', { msg: msg }); },
      call: call
    };
    function call(op, a) {
      return new P(function (resolve, reject) {
        var id = seq++;
        pending[id] = { resolve: resolve, reject: reject };
        post({ extwire: 1, t: 'req', id: id, op: op, a: a });
      });
    }
    var api = makeApi(X, 'background', wire);
    G.addEventListener('message', function (e) {
      var m = e.data;
      if (!m || m.extwire !== 1) return;
      if (typeof e.stopImmediatePropagation === 'function') e.stopImmediatePropagation();
      if (m.t === 'res') {
        var p = pending[m.id];
        delete pending[m.id];
        if (!p) return;
        if (m.e !== undefined) p.reject(new Error(m.e)); else p.resolve(m.v);
      } else if (m.t === 'msg') {
        trace('background got', m.id, m.msg, 'listeners', wire.listeners.length);
        dispatch(wire.listeners, m.msg, m.sender).then(function (r) {
          post({ extwire: 1, t: 'reply', id: m.id, v: r.value });
        });
      }
    });
    G.browser = G.chrome = api;
    if (typeof G.BroadcastChannel !== 'function') {
      G.BroadcastChannel = function (name) {
        this.name = String(name);
        this.onmessage = null;
      };
      G.BroadcastChannel.prototype = {
        postMessage: function (msg) { call('broadcast', { name: this.name, msg: jclone(msg) }); },
        close: function () {},
        addEventListener: function () {},
        removeEventListener: function () {}
      };
    }
    trace('background installed', X.id);
    G.setTimeout(function () {
      var version = X.ver, previous = X.kg('_meta', 'version');
      if (previous !== version) {
        X.ks('_meta', 'version', version);
        api.runtime.onInstalled.fire(previous === undefined
          ? { reason: 'install' } : { reason: 'update', previousVersion: previous });
      }
      if (X.kg('_session_run', 'startup') === undefined) {
        X.ks('_session_run', 'startup', true);
        api.runtime.onStartup.fire();
      }
    }, 0);
  }

  if (N.bg) { installBackground(); return; }

  var S = N.S;
  if (!S.hub || (N.start && !N.W)) {
    if (S.hub) OK(S.hub.bg).forEach(function (i) { try { S.hub.bg[i].worker.terminate(); } catch (e) {} });
    S.hub = { frames: [], nextFrame: 1, bg: {}, X: {}, pages: {} };
  }
  var H = S.hub;

  function frameRecord() {
    var W = N.W || G, i;
    for (i = 0; i < H.frames.length; i++) if (H.frames[i].W === W) return H.frames[i];
    var fr = {
      id: N.W ? H.nextFrame++ : 0, W: W, D: N.D || G.document, G: G, e: N.e,
      url: N.u, origin: N.o, wrapMain: !!N.wm, scopes: {}, listeners: {}, css: []
    };
    H.frames.push(fr);
    return fr;
  }
  var frame = frameRecord();

  for (var x = 0; x < N.n && !N.W; x++) H.X[x] = N[x];

  function tabInfo() {
    var top = H.frames.filter(function (fr) { return fr.id === 0; })[0], D = top ? top.D : G.document;
    var href = String((D && D.URL) || (top ? top.W : G).location.href);
    return {
      id: N.tid(), index: 0, windowId: 1, active: true, highlighted: true, pinned: false, incognito: false,
      status: D && D.readyState === 'complete' ? 'complete' : 'loading',
      url: href, title: D ? String(D.title || '') : ''
    };
  }

  function senderFor(i, fr) {
    var url = String((fr.D && fr.D.URL) || '');
    if (url.indexOf(fr.origin + '/') !== 0) url = fr.url;
    return { id: H.X[i] ? H.X[i].id : undefined, url: url, origin: fr.origin, frameId: fr.id,
             documentId: 'nd-' + fr.id, tab: tabInfo() };
  }

  function background(i) {
    var b = H.bg[i];
    if (b) return b;
    var X = H.X[i];
    if (!X || !X.hasBg) return null;
    var worker = X.spawn();
    trace('spawn background', X.id, !!worker);
    if (!worker) return null;
    b = H.bg[i] = { worker: worker, pending: {}, seq: 1 };
    worker.onerror = function (e) { trace('background error', String(e && e.message)); };
    worker.onmessage = function (e) {
      var m = e.data;
      if (!m || m.extwire !== 1) return;
      trace('from background', m.t, m.id, m.op || '', m.t === 'req' ? m.a : m.v);
      if (m.t === 'reply') {
        var resolve = b.pending[m.id];
        delete b.pending[m.id];
        if (resolve) resolve(m.v);
      } else if (m.t === 'req') {
        var answer;
        try { answer = P.resolve(handle(i, m.op, m.a || {})); } catch (err) { answer = P.reject(err); }
        answer.then(function (v) { worker.postMessage({ extwire: 1, t: 'res', id: m.id, v: jclone(v) }); },
                    function (err) { worker.postMessage({ extwire: 1, t: 'res', id: m.id, e: String(err && err.message || err) }); });
      }
    };
    return b;
  }

  function sendToBackground(i, fr, msg) {
    return new P(function (resolve) {
      var b = background(i);
      if (!b) { resolve(undefined); return; }
      var id = b.seq++;
      b.pending[id] = resolve;
      trace('to background', id, msg);
      try {
        b.worker.postMessage({ extwire: 1, t: 'msg', id: id, msg: msg, sender: senderFor(i, fr) });
      } catch (e) {
        delete b.pending[id];
        report('runtime.sendMessage', e);
        resolve(undefined);
      }
    });
  }

  function addCss(fr, text) {
    var D = fr.D;
    if (!D || !text) return;
    var el = D.createElementNS('http://www.w3.org/1999/xhtml', 'style');
    el.textContent = text;
    (D.head || D.documentElement || D).appendChild(el);
    fr.css.push({ text: text, el: el });
  }

  function removeCss(fr, text) {
    for (var i = fr.css.length - 1; i >= 0; i--) {
      if (fr.css[i].text !== text) continue;
      var el = fr.css[i].el;
      if (el.parentNode) el.parentNode.removeChild(el);
      fr.css.splice(i, 1);
      return;
    }
  }

  function scopeFor(i, fr) {
    var scope = fr.scopes[i];
    if (scope) return scope;
    var W = fr.W, FG = fr.G;
    var fallback = new Proxy({}, {
      has: function (t, k) { return typeof k === 'string' && (k in W || k in FG); },
      get: function (t, k) {
        if (typeof k !== 'string') return undefined;
        var v = k in W ? W[k] : FG[k];
        if (typeof v !== 'function') return v;
        var c = k.charCodeAt(0);
        var kept = c >= 97 && c <= 122 ? v.bind(W) : v;
        Object.defineProperty(scope, k, { value: kept, writable: true, enumerable: false, configurable: true });
        return kept;
      },
      set: function (t, k, v, receiver) {
        Object.defineProperty(receiver, k, { value: v, writable: true, enumerable: true, configurable: true });
        return true;
      }
    });
    scope = Object.create(fallback);
    var api = contentApi(i, fr);
    var own = {
      self: scope, window: scope, globalThis: scope, frames: scope,
      top: W.top === W ? scope : W.top, parent: W.parent === W ? scope : W.parent,
      document: fr.D, chrome: api, browser: api
    };
    OK(own).forEach(function (k) {
      Object.defineProperty(scope, k, { value: own[k], writable: true, enumerable: false, configurable: true });
    });
    fr.scopes[i] = scope;
    return scope;
  }

  function contentApi(i, fr) {
    var wire = { send: function (msg) { return sendToBackground(i, fr, msg); } };
    var api = makeApi(H.X[i], 'content', wire);
    (fr.listeners[i] = fr.listeners[i] || []).push(wire);
    return api;
  }

  function pageApi(i, fr) {
    var wire = {
      send: function (msg) { return sendToBackground(i, fr, msg); },
      call: function (op, a) {
        try { return P.resolve(handle(i, op, a || {})); } catch (e) { return P.reject(e); }
      }
    };
    var api = makeApi(H.X[i], 'page', wire);
    (H.pages[i] = H.pages[i] || []).push(wire);
    return api;
  }

  function report(name, e) {
    try { G.console.error('[extension] ' + name + ': ' + e + (e && e.stack ? ' ' + e.stack : '')); } catch (_) {}
  }

  function runCode(i, fr, world, name, code) {
    if (world === 'MAIN') {
      if (!fr.wrapMain) return fr.e(code, name);
      var W = fr.W;
      var fn = fr.e('(function(window,self,globalThis,top,parent,document){with(window){' + code + '\n}})', name);
      return RA(fn, W, [W, W, W, W.top, W.parent, fr.D]);
    }
    var scope = scopeFor(i, fr);
    var kind = /\bawait\b/.test(code) ? 'async function' : 'function';
    var inner = fr.e('(function(extscope){with(extscope){return (' + kind + '(){' + code +
                     '\n});}})', name)(scope);
    return RA(inner, scope, []);
  }

  function runFiles(i, fr, world, files) {
    var last;
    files.forEach(function (f) {
      try {
        last = runCode(i, fr, world, f[0], f[1]);
        if (last && typeof last.then === 'function') last.then(null, function (e) { report(f[0], e); });
      } catch (e) { report(f[0], e); }
    });
    return last;
  }

  function targetFrames(target) {
    target = target || {};
    if (target.allFrames) return H.frames.slice();
    var ids = AI(target.frameIds) ? target.frameIds : [0];
    return H.frames.filter(function (fr) { return ids.indexOf(fr.id) >= 0; });
  }

  function fileList(i, files) {
    var X = H.X[i];
    return (files || []).map(function (path) {
      var text = X.f(String(path));
      if (text === undefined) throw new Error("Could not load file: '" + path + "'.");
      return [String(path), text];
    });
  }

  function handle(i, op, a) {
    if (op === 'tab') return tabInfo();
    if (op === 'reload') { topWindow().location.reload(); return; }
    if (op === 'navigate') { grantOwn(i, a.url); topWindow().location.href = a.url; return tabInfo(); }
    if (op === 'create') {
      if (a.url) {
        grantOwn(i, a.url);
        H.X[i].gesture();
        closePopup();
        topWindow().open(a.url, '_blank');
      }
      return { id: -1 };
    }
    if (op === 'css') {
      var sheets = a.css ? [a.css] : fileList(i, a.files).map(function (f) { return f[1]; });
      targetFrames(a.target).forEach(function (fr) {
        sheets.forEach(function (text) { if (a.remove) removeCss(fr, text); else addCss(fr, text); });
      });
      return;
    }
    if (op === 'exec') {
      var world = a.world === 'MAIN' ? 'MAIN' : 'ISOLATED';
      var files = a.code ? [['injected-function', a.code]] : fileList(i, a.files);
      return P.all(targetFrames(a.target).map(function (fr) {
        return P.resolve(runFiles(i, fr, world, files)).then(
          function (v) { return { frameId: fr.id, documentId: 'nd-' + fr.id, result: jclone(v) }; },
          function () { return { frameId: fr.id, documentId: 'nd-' + fr.id }; });
      }));
    }
    if (op === 'tabmsg') {
      var frames = typeof a.frameId === 'number' ? targetFrames({ frameIds: [a.frameId] }) : H.frames.slice();
      var lists = [];
      frames.forEach(function (fr) {
        (fr.listeners[i] || []).forEach(function (w) { if (w.listeners.length) lists.push(w.listeners); });
      });
      return answerFrom(lists, a.msg, { id: H.X[i].id });
    }
    if (op === 'broadcast') {
      H.frames.forEach(function (fr) {
        if (fr.origin !== H.X[i].origin || typeof fr.W.BroadcastChannel !== 'function') return;
        try {
          var bc = new fr.W.BroadcastChannel(a.name);
          bc.postMessage(a.msg);
          bc.close();
        } catch (e) {}
      });
      return;
    }
    if (op === 'rtmsg') {
      var pages = (H.pages[i] || []).map(function (w) { return w.listeners; });
      return answerFrom(pages, a.msg, { id: H.X[i].id, origin: H.X[i].origin });
    }
    throw new Error('Unsupported extension call: ' + op);
  }

  function topWindow() {
    var top = H.frames.filter(function (fr) { return fr.id === 0; })[0];
    return top ? top.W : G;
  }

  function grantOwn(i, url) {
    var X = H.X[i], prefix = X.origin + '/';
    url = String(url);
    if (url.charAt(0) === '/') X.grant(url);
    else if (url.indexOf(prefix) === 0) X.grant(url.slice(prefix.length));
  }

  function closePopup() {
    var p = H.popup;
    if (!p) return;
    H.popup = null;
    G.clearInterval(p.timer);
    p.D.removeEventListener('mousedown', p.down, true);
    p.D.removeEventListener('keydown', p.key, true);
    if (p.host.parentNode) p.host.parentNode.removeChild(p.host);
  }

  function openPopup(i) {
    var X = H.X[i], top = H.frames.filter(function (fr) { return fr.id === 0; })[0];
    if (!top || !top.D || !X.popup) return;
    var D = top.D, url = X.origin + '/' + String(X.popup).replace(/^\/+/, '');
    var host = D.createElementNS('http://www.w3.org/1999/xhtml', 'div');
    host.setAttribute('style', 'all:initial;position:fixed;top:6px;right:6px;z-index:2147483647;' +
      'background:#fff;border-radius:8px;overflow:hidden;' +
      'box-shadow:0 6px 28px rgba(0,0,0,.4),0 0 0 1px rgba(0,0,0,.25);');
    var view = D.createElementNS('http://www.w3.org/1999/xhtml', 'iframe');
    view.setAttribute('style', 'all:initial;display:block;border:0;width:340px;height:420px;');
    X.grant(X.popup);
    view.src = url;
    host.appendChild(view);
    (D.body || D.documentElement).appendChild(host);
    var p = H.popup = { host: host, D: D };
    p.down = function (e) { if (!host.contains(e.target)) closePopup(); };
    p.key = function (e) { if (e.key === 'Escape') closePopup(); };
    D.addEventListener('mousedown', p.down, true);
    D.addEventListener('keydown', p.key, true);
    p.timer = G.setInterval(function () {
      var inner = H.frames.filter(function (fr) {
        return fr.id !== 0 && fr.D && String(fr.D.URL || '').indexOf(url) === 0;
      }).pop();
      var root = inner && (inner.D.body || inner.D.documentElement);
      if (!root) return;
      var w = Math.min(Math.max(root.scrollWidth, 200), 800);
      var h = Math.min(Math.max(root.scrollHeight, 80), 600);
      view.style.width = w + 'px';
      view.style.height = h + 'px';
    }, 200);
  }

  if (!N.W) {
    H.action = function (id) {
      if (H.popup) { closePopup(); return; }
      var hit = OK(H.X).filter(function (k) { return H.X[k].popup && (!id || H.X[k].id === id); });
      if (hit.length) openPopup(hit[0]);
    };
  }

  function answerFrom(lists, msg, sender) {
    return P.all(lists.map(function (l) { return dispatch(l, msg, sender); })).then(function (all) {
      for (var k = 0; k < all.length; k++) if (all[k].handled) return all[k].value;
      return undefined;
    });
  }

  if (N.cos) addCss(frame, N.cos);
  trace('inject', { start: !!N.start, frame: frame.id, jobs: (N.jobs || []).map(function (j) { return j.k + j.w + ':' + j.js.length + '/' + j.css.length; }) });

  (N.jobs || []).forEach(function (job) {
    var i = job.x;
    if (job.k === 2) {
      (N.wm ? frame.W : G).browser = (N.wm ? frame.W : G).chrome = pageApi(i, frame);
      return;
    }
    (job.css || []).forEach(function (text) { addCss(frame, text); });
    if (!job.js || !job.js.length) return;
    if (job.k === 0) {
      var api = contentApi(i, frame);
      job.js.forEach(function (f) {
        try {
          frame.e('(function(browser){var chrome=browser;' + f[1] + '\n})', f[0])(api);
        } catch (e) { report(f[0], e); }
      });
      return;
    }
    runFiles(i, frame, job.w === 'M' ? 'MAIN' : 'ISOLATED', job.js);
  });

  if (!N.W && !N.start) {
    OK(H.X).forEach(function (i) {
      var X = H.X[i];
      if (!X.hasBg || X.kg('_session_run', 'started') === X.ver) return;
      X.ks('_session_run', 'started', X.ver);
      background(i);
    });
  }
})
