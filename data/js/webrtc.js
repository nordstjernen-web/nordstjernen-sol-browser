(function (global) {
    'use strict';

    var native = global.__nd_rtc;
    try { delete global.__nd_rtc; } catch (e) {}
    if (!native || typeof native.create !== 'function') return;

    var Promise = global.Promise;
    var hostDefine = global.__ndDefineProperty;
    var MediaStream = global.MediaStream;
    var MediaStreamTrack = global.MediaStreamTrack;

    function domError(name, message) {
        try { return new global.DOMException(message, name); }
        catch (e) { var err = new Error(message); err.name = name; return err; }
    }

    function randomId(length) {
        var chars = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789';
        var bytes = new Uint8Array(length);
        global.crypto.getRandomValues(bytes);
        var out = '';
        for (var i = 0; i < length; i++) out += chars[bytes[i] % chars.length];
        return out;
    }

    function randomSsrc() {
        var words = new Uint32Array(1);
        global.crypto.getRandomValues(words);
        return (words[0] >>> 1) + 1;
    }

    var eventFields = new global.WeakMap();

    function eventClass(names) {
        class RTCEvent extends global.Event {
            constructor(type, init) {
                super(type, init);
                var values = {};
                names.forEach(function (name) {
                    values[name] = init && init[name] !== undefined ? init[name] : null;
                });
                eventFields.set(this, values);
            }
        }
        names.forEach(function (name) {
            Object.defineProperty(RTCEvent.prototype, name, {
                get: function () {
                    var values = eventFields.get(this);
                    return values ? values[name] : undefined;
                },
                enumerable: true, configurable: true
            });
        });
        return RTCEvent;
    }

    var RTCPeerConnectionIceEvent = eventClass(['candidate', 'url']);
    var RTCTrackEvent = eventClass(['receiver', 'track', 'streams', 'transceiver']);
    var RTCDataChannelEvent = eventClass(['channel']);
    var RTCErrorEvent = eventClass(['error']);
    var eventClasses = {
        icecandidate: RTCPeerConnectionIceEvent, track: RTCTrackEvent,
        datachannel: RTCDataChannelEvent, error: RTCErrorEvent,
        message: global.MessageEvent
    };

    function makeEvent(type, fields) {
        var ctor = fields && eventClasses[type];
        return ctor ? new ctor(type, fields) : new global.Event(type);
    }

    function eventTarget(ctor, handlers) {
        var proto = ctor.prototype;
        if (global.EventTarget)
            Object.setPrototypeOf(proto, global.EventTarget.prototype);
        proto.addEventListener = function (type, fn) {
            if (typeof fn !== 'function' && !(fn && typeof fn.handleEvent === 'function'))
                return;
            var map = this._ndListeners || (this._ndListeners = {});
            var list = map[type] || (map[type] = []);
            if (list.indexOf(fn) < 0) list.push(fn);
        };
        proto.removeEventListener = function (type, fn) {
            var list = this._ndListeners && this._ndListeners[type];
            if (!list) return;
            var at = list.indexOf(fn);
            if (at >= 0) list.splice(at, 1);
        };
        proto.dispatchEvent = function (ev) {
            var self = this;
            try {
                hostDefine(ev, 'target', { value: self, configurable: true });
                hostDefine(ev, 'currentTarget', { value: self, configurable: true });
            } catch (e) {}
            var handler = self['on' + ev.type];
            if (typeof handler === 'function') {
                try { handler.call(self, ev); }
                catch (e) { global.reportError ? global.reportError(e) : 0; }
            }
            var list = self._ndListeners && self._ndListeners[ev.type];
            if (list) list.slice().forEach(function (fn) {
                try {
                    if (typeof fn === 'function') fn.call(self, ev);
                    else fn.handleEvent(ev);
                } catch (e) { global.reportError ? global.reportError(e) : 0; }
            });
            return !ev.defaultPrevented;
        };
        handlers.forEach(function (name) {
            var slot = '_ndOn' + name;
            Object.defineProperty(proto, 'on' + name, {
                get: function () { return this[slot] || null; },
                set: function (fn) { this[slot] = typeof fn === 'function' ? fn : null; },
                enumerable: true, configurable: true
            });
        });
    }

    function expose(name, ctor) {
        Object.defineProperty(global, name, {
            value: ctor, writable: true, configurable: true, enumerable: false
        });
    }

    function later(fn) { Promise.resolve().then(fn); }

    function RTCSessionDescription(init) {
        if (!(this instanceof RTCSessionDescription))
            throw new TypeError("Failed to construct 'RTCSessionDescription'");
        init = init || {};
        this.type = init.type === undefined ? null : String(init.type);
        this.sdp = init.sdp === undefined ? '' : String(init.sdp);
    }
    RTCSessionDescription.prototype.toJSON = function () {
        return { type: this.type, sdp: this.sdp };
    };

    function parseCandidate(text) {
        var parts = String(text || '').replace(/^a=/, '').replace(/^candidate:/, '')
            .trim().split(/\s+/);
        if (parts.length < 8) return null;
        var out = {
            foundation: parts[0], component: parts[1] === '2' ? 'rtcp' : 'rtp',
            protocol: parts[2].toLowerCase(), priority: Number(parts[3]),
            address: parts[4], port: Number(parts[5]), type: parts[7],
            relatedAddress: null, relatedPort: null, tcpType: null
        };
        for (var i = 8; i + 1 < parts.length; i += 2) {
            if (parts[i] === 'raddr') out.relatedAddress = parts[i + 1];
            else if (parts[i] === 'rport') out.relatedPort = Number(parts[i + 1]);
            else if (parts[i] === 'tcptype') out.tcpType = parts[i + 1];
            else if (parts[i] === 'ufrag') out.usernameFragment = parts[i + 1];
        }
        return out;
    }

    function RTCIceCandidate(init) {
        if (!(this instanceof RTCIceCandidate))
            throw new TypeError("Failed to construct 'RTCIceCandidate'");
        if (typeof init === 'string') init = { candidate: init };
        init = init || {};
        if ((init.sdpMid === undefined || init.sdpMid === null) &&
            (init.sdpMLineIndex === undefined || init.sdpMLineIndex === null))
            throw new TypeError('RTCIceCandidate requires sdpMid or sdpMLineIndex');
        this.candidate = init.candidate === undefined ? '' : String(init.candidate);
        this.sdpMid = init.sdpMid === undefined || init.sdpMid === null
            ? null : String(init.sdpMid);
        this.sdpMLineIndex = init.sdpMLineIndex === undefined || init.sdpMLineIndex === null
            ? null : Number(init.sdpMLineIndex);
        var parsed = parseCandidate(this.candidate) || {};
        this.usernameFragment = init.usernameFragment === undefined || init.usernameFragment === null
            ? (parsed.usernameFragment || null) : String(init.usernameFragment);
        this.foundation = parsed.foundation || null;
        this.component = parsed.component || null;
        this.protocol = parsed.protocol || null;
        this.priority = parsed.priority === undefined ? null : parsed.priority;
        this.address = parsed.address || null;
        this.port = parsed.port === undefined ? null : parsed.port;
        this.type = parsed.type || null;
        this.tcpType = parsed.tcpType || null;
        this.relatedAddress = parsed.relatedAddress || null;
        this.relatedPort = parsed.relatedPort === undefined ? null : parsed.relatedPort;
    }
    RTCIceCandidate.prototype.toJSON = function () {
        return {
            candidate: this.candidate, sdpMid: this.sdpMid,
            sdpMLineIndex: this.sdpMLineIndex,
            usernameFragment: this.usernameFragment
        };
    };

    var AUDIO_CODECS = [
        { mimeType: 'audio/opus', clockRate: 48000, channels: 2,
          sdpFmtpLine: 'minptime=10;useinbandfec=1', payloadType: 111 }
    ];
    var VIDEO_CODECS = [
        { mimeType: 'video/VP8', clockRate: 90000, payloadType: 96 },
        { mimeType: 'video/rtx', clockRate: 90000, payloadType: 97,
          sdpFmtpLine: 'apt=96' }
    ];
    var AUDIO_EXTENSIONS = [
        { uri: 'urn:ietf:params:rtp-hdrext:ssrc-audio-level', id: 1 },
        { uri: 'http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time', id: 2 },
        { uri: 'urn:ietf:params:rtp-hdrext:sdes:mid', id: 4 }
    ];
    var VIDEO_EXTENSIONS = [
        { uri: 'http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time', id: 2 },
        { uri: 'urn:ietf:params:rtp-hdrext:sdes:mid', id: 4 }
    ];

    function capabilities(kind) {
        if (kind !== 'audio' && kind !== 'video') return null;
        var codecs = kind === 'audio' ? AUDIO_CODECS : VIDEO_CODECS;
        var extensions = kind === 'audio' ? AUDIO_EXTENSIONS : VIDEO_EXTENSIONS;
        return {
            codecs: codecs.map(function (c) {
                var out = { mimeType: c.mimeType, clockRate: c.clockRate };
                if (c.channels) out.channels = c.channels;
                if (c.sdpFmtpLine) out.sdpFmtpLine = c.sdpFmtpLine;
                return out;
            }),
            headerExtensions: extensions.map(function (e) { return { uri: e.uri }; })
        };
    }

    function codecParameters(kind) {
        return (kind === 'audio' ? AUDIO_CODECS : VIDEO_CODECS).map(function (c) {
            var out = { mimeType: c.mimeType, clockRate: c.clockRate,
                        payloadType: c.payloadType };
            if (c.channels) out.channels = c.channels;
            if (c.sdpFmtpLine) out.sdpFmtpLine = c.sdpFmtpLine;
            return out;
        });
    }

    function extensionParameters(kind) {
        return (kind === 'audio' ? AUDIO_EXTENSIONS : VIDEO_EXTENSIONS).map(function (e) {
            return { uri: e.uri, id: e.id, encrypted: false };
        });
    }

    function RTCIceTransport() {
        this.state = 'new';
        this.gatheringState = 'new';
        this.role = 'controlling';
        this.component = 'rtp';
        this._pc = null;
    }
    eventTarget(RTCIceTransport, ['statechange', 'gatheringstatechange',
                                  'selectedcandidatepairchange']);
    RTCIceTransport.prototype.getLocalCandidates = function () { return []; };
    RTCIceTransport.prototype.getRemoteCandidates = function () { return []; };
    RTCIceTransport.prototype.getLocalParameters = function () { return null; };
    RTCIceTransport.prototype.getRemoteParameters = function () { return null; };
    RTCIceTransport.prototype.getSelectedCandidatePair = function () {
        var pair = this._pc && !this._pc._closed ? native.pair(this._pc._id) : null;
        if (!pair) return null;
        return {
            local: new RTCIceCandidate({ candidate: pair[0], sdpMid: '0' }),
            remote: new RTCIceCandidate({ candidate: pair[1], sdpMid: '0' })
        };
    };

    function RTCDtlsTransport(ice) {
        this.iceTransport = ice;
        this.state = 'new';
    }
    eventTarget(RTCDtlsTransport, ['statechange', 'error']);
    RTCDtlsTransport.prototype.getRemoteCertificates = function () { return []; };

    function RTCSctpTransport(dtls) {
        this.transport = dtls;
        this.state = 'connecting';
        this.maxMessageSize = 262144;
        this.maxChannels = 65535;
    }
    eventTarget(RTCSctpTransport, ['statechange']);

    function remoteTrack(pc, kind, source) {
        var track = Object.create(MediaStreamTrack.prototype);
        MediaStreamTrack.call(track);
        source = source || { pc: pc, video: null, muted: true, tracks: [] };
        source.tracks.push(track);
        track.kind = kind;
        track.label = 'remote ' + kind;
        track.muted = source.muted;
        track._ndRemote = source;
        Object.defineProperty(track, '_ndPc', {
            get: function () { return source.pc; }, configurable: true
        });
        Object.defineProperty(track, '_ndRtcVideo', {
            get: function () { return source.video; }, configurable: true
        });
        track.clone = function () {
            var copy = remoteTrack(pc, kind, source);
            copy.enabled = this.enabled;
            copy.contentHint = this.contentHint;
            if (this.readyState === 'ended') copy.readyState = 'ended';
            return copy;
        };
        return track;
    }

    function remoteTracks(track) {
        return track._ndRemote.tracks.filter(function (t) {
            return t.readyState !== 'ended';
        });
    }

    function remoteMuted(track, muted) {
        var source = track._ndRemote;
        if (source.muted === muted) return;
        source.muted = muted;
        remoteTracks(track).forEach(function (t) {
            t.muted = muted;
            t.dispatchEvent(new global.Event(muted ? 'mute' : 'unmute'));
        });
    }

    function remoteVideo(track, token) {
        var source = track._ndRemote;
        if (source.video === token) return;
        source.video = token;
        if (typeof global.__nd_stream_changed !== 'function') return;
        remoteTracks(track).forEach(function (t) { global.__nd_stream_changed(t); });
    }

    function RTCRtpSender(pc, kind, track) {
        this.track = track || null;
        this.dtmf = null;
        this.transport = pc ? pc._dtls : null;
        this._pc = pc;
        this._kind = kind;
        this._streams = [];
        this._encodings = [{ active: true }];
        this._transaction = 0;
    }
    RTCRtpSender.prototype.getParameters = function () {
        this._transaction++;
        return {
            transactionId: 'nd-' + this._transaction,
            encodings: this._encodings.map(function (e) { return Object.assign({}, e); }),
            codecs: codecParameters(this._kind),
            headerExtensions: extensionParameters(this._kind),
            rtcp: { cname: this._pc ? this._pc._cname : '', reducedSize: true },
            degradationPreference: 'balanced'
        };
    };
    RTCRtpSender.prototype.setParameters = function (parameters) {
        if (parameters && Array.isArray(parameters.encodings))
            this._encodings = parameters.encodings.map(function (e) {
                return Object.assign({}, e);
            });
        return Promise.resolve();
    };
    RTCRtpSender.prototype.getStats = function () {
        return this._pc ? this._pc.getStats() : Promise.resolve(new global.Map());
    };
    RTCRtpSender.prototype.replaceTrack = function (track) {
        if (track && track.kind !== this._kind)
            return Promise.reject(new TypeError('Track kind does not match the sender'));
        this.track = track || null;
        if (this._pc) this._pc._senderChanged(this);
        return Promise.resolve();
    };
    RTCRtpSender.prototype.setStreams = function () {
        this._streams = Array.prototype.slice.call(arguments);
    };
    RTCRtpSender.getCapabilities = capabilities;

    function RTCRtpReceiver(pc, kind) {
        this.track = remoteTrack(pc, kind);
        this.transport = pc ? pc._dtls : null;
        this.jitterBufferTarget = null;
        this.playoutDelayHint = null;
        this._pc = pc;
        this._kind = kind;
    }
    RTCRtpReceiver.prototype.getParameters = function () {
        return {
            codecs: codecParameters(this._kind),
            headerExtensions: extensionParameters(this._kind),
            rtcp: { reducedSize: true }
        };
    };
    RTCRtpReceiver.prototype.getContributingSources = function () { return []; };
    RTCRtpReceiver.prototype.getSynchronizationSources = function () { return []; };
    RTCRtpReceiver.prototype.getStats = function () {
        return this._pc ? this._pc.getStats() : Promise.resolve(new global.Map());
    };
    RTCRtpReceiver.getCapabilities = capabilities;

    var DIRECTIONS = ['sendrecv', 'sendonly', 'recvonly', 'inactive'];

    function RTCRtpTransceiver(pc, kind, track, init) {
        init = init || {};
        this.mid = null;
        this.currentDirection = null;
        this.stopped = false;
        this.sender = new RTCRtpSender(pc, kind, track);
        this.receiver = new RTCRtpReceiver(pc, kind);
        this._pc = pc;
        this._kind = kind;
        this._direction = DIRECTIONS.indexOf(init.direction) >= 0
            ? init.direction : 'sendrecv';
        this._track = 0;
        this._ssrc = randomSsrc();
        this._rtxSsrc = randomSsrc();
        this._receiving = false;
        this._remoteStreamId = null;
        if (Array.isArray(init.streams)) this.sender._streams = init.streams.slice();
        if (Array.isArray(init.sendEncodings) && init.sendEncodings.length)
            this.sender._encodings = init.sendEncodings.map(function (e) {
                return Object.assign({ active: true }, e);
            });
    }
    Object.defineProperty(RTCRtpTransceiver.prototype, 'direction', {
        get: function () { return this._direction; },
        set: function (value) {
            if (DIRECTIONS.indexOf(value) < 0 || value === this._direction) return;
            this._direction = value;
            if (this._pc) this._pc._negotiationNeeded();
        },
        enumerable: true, configurable: true
    });
    RTCRtpTransceiver.prototype.stop = function () {
        if (this.stopped) return;
        this.stopped = true;
        this._direction = 'inactive';
        this.currentDirection = 'stopped';
        this.receiver.track.stop();
        if (this._pc) this._pc._negotiationNeeded();
    };
    RTCRtpTransceiver.prototype.setCodecPreferences = function () {};

    function mediaSection(pc, transceiver) {
        var audio = transceiver._kind === 'audio';
        var codecs = audio ? AUDIO_CODECS : VIDEO_CODECS;
        var extensions = audio ? AUDIO_EXTENSIONS : VIDEO_EXTENSIONS;
        var lines = [
            'm=' + transceiver._kind + ' 9 UDP/TLS/RTP/SAVPF ' +
                codecs.map(function (c) { return c.payloadType; }).join(' '),
            'c=IN IP4 0.0.0.0',
            'a=mid:' + transceiver.mid,
            'a=' + transceiver._direction,
            'a=rtcp-mux'
        ];
        if (!audio) lines.push('a=rtcp-rsize');
        extensions.forEach(function (e) {
            lines.push('a=extmap:' + e.id + ' ' + e.uri);
        });
        codecs.forEach(function (c) {
            lines.push('a=rtpmap:' + c.payloadType + ' ' +
                       c.mimeType.split('/')[1] + '/' + c.clockRate +
                       (c.channels ? '/' + c.channels : ''));
            if (c.sdpFmtpLine)
                lines.push('a=fmtp:' + c.payloadType + ' ' + c.sdpFmtpLine);
            if (!audio && !/rtx$/.test(c.mimeType)) {
                lines.push('a=rtcp-fb:' + c.payloadType + ' goog-remb');
                lines.push('a=rtcp-fb:' + c.payloadType + ' ccm fir');
                lines.push('a=rtcp-fb:' + c.payloadType + ' nack');
                lines.push('a=rtcp-fb:' + c.payloadType + ' nack pli');
            }
        });
        var sends = transceiver._direction === 'sendrecv' ||
                    transceiver._direction === 'sendonly';
        if (sends) {
            var stream = transceiver.sender._streams[0];
            var streamId = stream && stream.id ? stream.id : '-';
            var trackId = transceiver.sender.track
                ? transceiver.sender.track.id : 'nd-' + transceiver.mid;
            var ssrcs = audio ? [transceiver._ssrc]
                              : [transceiver._ssrc, transceiver._rtxSsrc];
            lines.push('a=msid:' + streamId + ' ' + trackId);
            if (!audio) lines.push('a=ssrc-group:FID ' + ssrcs.join(' '));
            ssrcs.forEach(function (ssrc) {
                lines.push('a=ssrc:' + ssrc + ' cname:' + pc._cname);
                lines.push('a=ssrc:' + ssrc + ' msid:' + streamId + ' ' + trackId);
            });
        }
        return lines.join('\r\n') + '\r\n';
    }

    function sdpSections(sdp) {
        var out = [];
        var current = null;
        String(sdp || '').split(/\r?\n/).forEach(function (line) {
            if (line.indexOf('m=') === 0) {
                current = { kind: line.slice(2).split(' ')[0], mid: null,
                            direction: 'sendrecv', msid: null, rejected: false,
                            lines: [] };
                current.rejected = line.split(' ')[1] === '0';
                out.push(current);
            } else if (current) {
                current.lines.push(line);
                if (line.indexOf('a=mid:') === 0) current.mid = line.slice(6).trim();
                else if (/^a=(sendrecv|sendonly|recvonly|inactive)$/.test(line))
                    current.direction = line.slice(2);
                else if (line.indexOf('a=msid:') === 0 && !current.msid)
                    current.msid = line.slice(7).trim().split(' ');
            }
        });
        return out;
    }

    function sectionsByMid(sdp) {
        var out = {};
        sdpSections(sdp).forEach(function (s) { if (s.mid !== null) out[s.mid] = s; });
        return out;
    }

    function sectionNumber(section, pattern) {
        for (var i = 0; section && i < section.lines.length; i++) {
            var match = pattern.exec(section.lines[i]);
            if (match) return Number(match[1]);
        }
        return -1;
    }

    var AUDIO_LEVEL_EXT = /^a=extmap:(\d+)(?:\/\w+)? urn:ietf:params:rtp-hdrext:ssrc-audio-level/;
    var MID_EXT = /^a=extmap:(\d+)(?:\/\w+)? urn:ietf:params:rtp-hdrext:sdes:mid/;

    function sectionSsrcs(section) {
        var out = [];
        for (var i = 0; section && i < section.lines.length && out.length < 8; i++) {
            var match = /^a=ssrc:(\d+) /.exec(section.lines[i]);
            if (match && out.indexOf(Number(match[1])) < 0) out.push(Number(match[1]));
        }
        return out;
    }
    var playingElements = [];

    function playsAudioOf(pc) {
        for (var i = 0; i < playingElements.length; i++) {
            var entry = playingElements[i];
            if (entry.element.muted) continue;
            var tracks = entry.stream.getAudioTracks();
            for (var k = 0; k < tracks.length; k++)
                if (tracks[k]._ndPc === pc && tracks[k].enabled !== false) return true;
        }
        return false;
    }

    var watchingSrcObject = false;

    function watchSrcObject() {
        if (watchingSrcObject) return;
        var proto = global.HTMLMediaElement && global.HTMLMediaElement.prototype;
        var desc = proto && Object.getOwnPropertyDescriptor(proto, 'srcObject');
        if (!desc || !desc.set) return;
        watchingSrcObject = true;
        Object.defineProperty(proto, 'srcObject', {
            get: desc.get,
            set: function (stream) {
                desc.set.call(this, stream);
                for (var i = playingElements.length - 1; i >= 0; i--)
                    if (playingElements[i].element === this) playingElements.splice(i, 1);
                if (!stream || typeof stream.getAudioTracks !== 'function') return;
                playingElements.push({ element: this, stream: stream });
                if (playingElements.length > 64) playingElements.shift();
                stream.getAudioTracks().forEach(function (t) {
                    if (t._ndPc) t._ndPc._syncMedia();
                });
            },
            enumerable: desc.enumerable, configurable: true
        });
    }

    function RTCDataChannel() {
        throw new TypeError('Illegal constructor');
    }
    eventTarget(RTCDataChannel, ['open', 'message', 'error', 'close', 'closing',
                                 'bufferedamountlow']);
    Object.defineProperty(RTCDataChannel.prototype, 'bufferedAmount', {
        get: function () {
            return this._open() ? native.channelBuffered(this._pc._id, this._id) : 0;
        },
        enumerable: true, configurable: true
    });
    Object.defineProperty(RTCDataChannel.prototype, 'bufferedAmountLowThreshold', {
        get: function () { return this._threshold; },
        set: function (value) {
            this._threshold = Math.max(0, Number(value) || 0);
            if (this._open())
                native.channelBuffered(this._pc._id, this._id, this._threshold);
        },
        enumerable: true, configurable: true
    });
    Object.defineProperty(RTCDataChannel.prototype, 'binaryType', {
        get: function () { return this._binaryType; },
        set: function (value) {
            if (value === 'arraybuffer' || value === 'blob') this._binaryType = value;
        },
        enumerable: true, configurable: true
    });
    RTCDataChannel.prototype._open = function () {
        return this.readyState === 'open' && this._pc && !this._pc._closed;
    };
    RTCDataChannel.prototype.send = function (data) {
        if (this.readyState !== 'open')
            throw domError('InvalidStateError', 'RTCDataChannel.readyState is not open');
        var self = this;
        if (global.Blob && data instanceof global.Blob) {
            data.arrayBuffer().then(function (buffer) {
                if (self._open()) native.channelSend(self._pc._id, self._id, buffer);
            });
            return;
        }
        native.channelSend(this._pc._id, this._id,
                           typeof data === 'string' ? data : data);
    };
    RTCDataChannel.prototype.close = function () {
        if (this.readyState === 'closing' || this.readyState === 'closed') return;
        this.readyState = 'closing';
        if (this._pc && !this._pc._closed)
            native.channelClose(this._pc._id, this._id);
    };

    function makeChannel(pc, id, label, init) {
        var channel = Object.create(RTCDataChannel.prototype);
        channel._pc = pc;
        channel._id = id;
        channel._threshold = 0;
        channel._binaryType = 'arraybuffer';
        channel.label = label;
        channel.ordered = init.ordered !== false;
        channel.maxPacketLifeTime = init.maxPacketLifeTime === undefined
            ? null : init.maxPacketLifeTime;
        channel.maxRetransmits = init.maxRetransmits === undefined
            ? null : init.maxRetransmits;
        channel.protocol = init.protocol || '';
        channel.negotiated = !!init.negotiated;
        channel.id = init.id === undefined || init.id === null ? null : init.id;
        channel.readyState = 'connecting';
        channel.priority = init.priority || 'low';
        pc._channels[id] = channel;
        return channel;
    }

    function serverUrls(config) {
        var out = [];
        (config && Array.isArray(config.iceServers) ? config.iceServers : [])
            .forEach(function (server) {
                if (!server) return;
                var urls = server.urls || server.url;
                (Array.isArray(urls) ? urls : [urls]).forEach(function (url) {
                    if (typeof url !== 'string') return;
                    var match = /^(stuns?|turns?):([^?]+)(\?.*)?$/.exec(url);
                    if (!match) return;
                    if (match[1].indexOf('turn') === 0) {
                        if (typeof server.username !== 'string' ||
                            typeof server.credential !== 'string') return;
                        out.push(match[1] + ':' + encodeURIComponent(server.username) +
                                 ':' + encodeURIComponent(server.credential) + '@' +
                                 match[2] + (match[3] || ''));
                    } else {
                        out.push(match[1] + ':' + match[2]);
                    }
                });
            });
        return out;
    }

    function RTCPeerConnection(config) {
        if (!(this instanceof RTCPeerConnection))
            throw new TypeError("Failed to construct 'RTCPeerConnection'");
        var self = this;
        watchSrcObject();
        config = config || {};
        this._config = config;
        this._closed = false;
        this._channels = {};
        this._transceivers = [];
        this._tracks = {};
        this._nextMid = 0;
        this._sent = {};
        this._cname = randomId(16);
        this._local = null;
        this._remote = null;
        this._negotiationQueued = false;
        this._operations = Promise.resolve();
        this.connectionState = 'new';
        this.iceConnectionState = 'new';
        this.iceGatheringState = 'new';
        this.signalingState = 'stable';
        this.canTrickleIceCandidates = null;
        this._ice = new RTCIceTransport();
        this._ice._pc = this;
        this._dtls = new RTCDtlsTransport(this._ice);
        this._sctp = null;
        this._id = native.create(serverUrls(config),
                                 config.iceTransportPolicy === 'relay',
                                 function (kind, id, payload, extra) {
                                     self._event(kind, id, payload, extra);
                                 });
    }
    eventTarget(RTCPeerConnection, [
        'connectionstatechange', 'datachannel', 'icecandidate', 'icecandidateerror',
        'iceconnectionstatechange', 'icegatheringstatechange', 'negotiationneeded',
        'signalingstatechange', 'track'
    ]);

    var pcProto = RTCPeerConnection.prototype;

    function description(pc, which) {
        if (pc._closed || !which || which !== pc._local || pc._localGiven) return which;
        var live = native.local(pc._id);
        if (live && which.sdp !== live)
            which = pc._local = new RTCSessionDescription({ type: which.type, sdp: live });
        return which;
    }

    ['localDescription', 'currentLocalDescription'].forEach(function (name) {
        Object.defineProperty(pcProto, name, {
            get: function () { return description(this, this._local); },
            enumerable: true, configurable: true
        });
    });
    ['remoteDescription', 'currentRemoteDescription'].forEach(function (name) {
        Object.defineProperty(pcProto, name, {
            get: function () { return this._remote; },
            enumerable: true, configurable: true
        });
    });
    ['pendingLocalDescription', 'pendingRemoteDescription'].forEach(function (name) {
        Object.defineProperty(pcProto, name, {
            get: function () { return null; }, enumerable: true, configurable: true
        });
    });
    Object.defineProperty(pcProto, 'sctp', {
        get: function () { return this._sctp; }, enumerable: true, configurable: true
    });

    pcProto._check = function () {
        if (this._closed)
            throw domError('InvalidStateError', 'The RTCPeerConnection is closed');
    };

    pcProto._chain = function (fn) {
        var self = this;
        var run = this._operations.then(function () {
            self._check();
            return fn.call(self);
        });
        this._operations = run.catch(function () {});
        return run;
    };

    pcProto._negotiationNeeded = function () {
        var self = this;
        if (this._negotiationQueued || this._closed) return;
        this._negotiationQueued = true;
        global.setTimeout(function () {
            self._negotiationQueued = false;
            if (self._closed || self.signalingState !== 'stable') return;
            self.dispatchEvent(makeEvent('negotiationneeded'));
        }, 0);
    };

    pcProto._senderChanged = function () {};

    pcProto._attach = function (transceiver) {
        if (transceiver._track || transceiver.stopped) return;
        var used = sectionsByMid(native.local(this._id));
        this._transceivers.forEach(function (t) {
            if (t.mid !== null) used[t.mid] = true;
        });
        while (used[String(this._nextMid)]) this._nextMid++;
        transceiver.mid = String(this._nextMid++);
        transceiver._track = native.trackAdd(this._id, mediaSection(this, transceiver));
        this._tracks[transceiver._track] = transceiver;
    };

    pcProto._event = function (kind, id, payload, extra) {
        var channel;
        if (this._closed) return;
        switch (kind) {
        case 'state':
            if (this.connectionState === payload) return;
            this.connectionState = payload;
            this._dtls.state = payload === 'connected' ? 'connected'
                : payload === 'failed' ? 'failed'
                : payload === 'closed' ? 'closed' : 'connecting';
            this._dtls.dispatchEvent(makeEvent('statechange'));
            if (this._sctp && payload === 'connected') {
                this._sctp.state = 'connected';
                this._sctp.dispatchEvent(makeEvent('statechange'));
            }
            this.dispatchEvent(makeEvent('connectionstatechange'));
            break;
        case 'ice':
            if (this.iceConnectionState === payload) return;
            this.iceConnectionState = payload;
            this._ice.state = payload;
            this._ice.dispatchEvent(makeEvent('statechange'));
            this.dispatchEvent(makeEvent('iceconnectionstatechange'));
            break;
        case 'gathering':
            if (this.iceGatheringState === payload) return;
            this.iceGatheringState = payload;
            this._ice.gatheringState = payload;
            this._ice.dispatchEvent(makeEvent('gatheringstatechange'));
            this.dispatchEvent(makeEvent('icegatheringstatechange'));
            if (payload === 'complete')
                this.dispatchEvent(makeEvent('icecandidate', { candidate: null, url: null }));
            break;
        case 'candidate':
            this.dispatchEvent(makeEvent('icecandidate', {
                candidate: new RTCIceCandidate({
                    candidate: String(payload).replace(/^a=/, ''),
                    sdpMid: extra || '0', sdpMLineIndex: 0
                }),
                url: null
            }));
            break;
        case 'datachannel':
            var info = native.channelAdopt(this._id, id);
            if (!info) return;
            channel = makeChannel(this, id, info.label, {
                ordered: info.ordered, protocol: info.protocol, id: info.id
            });
            if (!this._sctp) this._sctp = new RTCSctpTransport(this._dtls);
            if (info.open) channel.readyState = 'open';
            this.dispatchEvent(makeEvent('datachannel', { channel: channel }));
            break;
        case 'track':
            if (!native.channelAdopt(this._id, id)) return;
            this._transceivers.forEach(function (t) {
                if (t.mid === payload && !t._track) {
                    t._track = id;
                    this._tracks[id] = t;
                }
            }, this);
            break;
        case 'open':
            if (this._tracks[id]) {
                this._tracks[id]._open = true;
                this._syncMedia();
                return;
            }
            channel = this._channels[id];
            if (!channel || channel.readyState !== 'connecting') return;
            channel.readyState = 'open';
            if (channel._threshold)
                native.channelBuffered(this._id, id, channel._threshold);
            channel.dispatchEvent(makeEvent('open'));
            break;
        case 'closed':
            channel = this._channels[id];
            if (!channel || channel.readyState === 'closed') return;
            channel.readyState = 'closed';
            delete this._channels[id];
            channel.dispatchEvent(makeEvent('close'));
            break;
        case 'error':
            channel = this._channels[id];
            if (channel)
                channel.dispatchEvent(makeEvent('error', {
                    error: domError('OperationError', String(payload || 'error'))
                }));
            break;
        case 'low':
            channel = this._channels[id];
            if (channel) channel.dispatchEvent(makeEvent('bufferedamountlow'));
            break;
        case 'message':
            channel = this._channels[id];
            if (!channel || channel.readyState !== 'open') return;
            var data = payload;
            if (typeof data !== 'string' && channel._binaryType === 'blob' && global.Blob)
                data = new global.Blob([data]);
            channel.dispatchEvent(makeEvent('message', {
                data: data, origin: '', lastEventId: '', source: null, ports: []
            }));
            break;
        }
    };

    pcProto.createDataChannel = function (label, init) {
        this._check();
        if (arguments.length < 1)
            throw new TypeError("Failed to execute 'createDataChannel': 1 argument required");
        init = init || {};
        if (init.maxPacketLifeTime != null && init.maxRetransmits != null)
            throw new TypeError('maxPacketLifeTime and maxRetransmits cannot both be set');
        if (init.negotiated && (init.id === undefined || init.id === null))
            throw new TypeError('A negotiated data channel needs an id');
        label = String(label);
        var first = !this._sctp;
        var id = native.channelCreate(this._id, label, {
            ordered: init.ordered !== false,
            maxPacketLifeTime: init.maxPacketLifeTime == null ? undefined
                : Number(init.maxPacketLifeTime),
            maxRetransmits: init.maxRetransmits == null ? undefined
                : Number(init.maxRetransmits),
            protocol: init.protocol ? String(init.protocol) : '',
            negotiated: !!init.negotiated,
            id: init.id == null ? undefined : Number(init.id)
        });
        if (first) {
            this._sctp = new RTCSctpTransport(this._dtls);
            this._negotiationNeeded();
        }
        return makeChannel(this, id, label, init);
    };

    pcProto.addTransceiver = function (trackOrKind, init) {
        this._check();
        var track = trackOrKind && typeof trackOrKind === 'object' ? trackOrKind : null;
        var kind = track ? track.kind : String(trackOrKind);
        if (kind !== 'audio' && kind !== 'video')
            throw new TypeError("Failed to execute 'addTransceiver': invalid kind");
        var transceiver = new RTCRtpTransceiver(this, kind, track, init);
        this._transceivers.push(transceiver);
        this._negotiationNeeded();
        return transceiver;
    };

    pcProto.addTrack = function (track) {
        this._check();
        if (!track || (track.kind !== 'audio' && track.kind !== 'video'))
            throw new TypeError("Failed to execute 'addTrack': not a MediaStreamTrack");
        var streams = Array.prototype.slice.call(arguments, 1);
        var i, transceiver;
        for (i = 0; i < this._transceivers.length; i++)
            if (this._transceivers[i].sender.track === track)
                throw domError('InvalidAccessError', 'The track is already being sent');
        for (i = 0; i < this._transceivers.length; i++) {
            transceiver = this._transceivers[i];
            if (transceiver._kind === track.kind && !transceiver.sender.track &&
                !transceiver.stopped && !transceiver._track) {
                transceiver.sender.track = track;
                transceiver.sender._streams = streams;
                if (transceiver._direction === 'recvonly') transceiver._direction = 'sendrecv';
                else if (transceiver._direction === 'inactive') transceiver._direction = 'sendonly';
                this._negotiationNeeded();
                return transceiver.sender;
            }
        }
        transceiver = new RTCRtpTransceiver(this, track.kind, track,
                                            { direction: 'sendrecv', streams: streams });
        this._transceivers.push(transceiver);
        this._negotiationNeeded();
        return transceiver.sender;
    };

    pcProto.removeTrack = function (sender) {
        this._check();
        for (var i = 0; i < this._transceivers.length; i++) {
            var transceiver = this._transceivers[i];
            if (transceiver.sender !== sender) continue;
            sender.track = null;
            if (transceiver._direction === 'sendrecv') transceiver._direction = 'recvonly';
            else if (transceiver._direction === 'sendonly') transceiver._direction = 'inactive';
            this._negotiationNeeded();
        }
    };

    pcProto.getTransceivers = function () { return this._transceivers.slice(); };
    pcProto.getSenders = function () {
        return this._transceivers.map(function (t) { return t.sender; });
    };
    pcProto.getReceivers = function () {
        return this._transceivers.map(function (t) { return t.receiver; });
    };

    function settle(promise, onSuccess, onFailure) {
        if (typeof onSuccess !== 'function') return promise;
        promise.then(onSuccess, typeof onFailure === 'function' ? onFailure : function () {});
        return Promise.resolve();
    }

    pcProto.createOffer = function (a, b) {
        var legacy = typeof a === 'function';
        var promise = this._chain(function () {
            this._transceivers.forEach(function (t) { this._attach(t); }, this);
            return { type: 'offer', sdp: native.offer(this._id) };
        });
        return legacy ? settle(promise, a, b) : promise;
    };

    pcProto.createAnswer = function (a, b) {
        var legacy = typeof a === 'function';
        var promise = this._chain(function () {
            if (!this._remote)
                throw domError('InvalidStateError', 'No remote description to answer');
            return { type: 'answer', sdp: native.answer(this._id) };
        });
        return legacy ? settle(promise, a, b) : promise;
    };

    pcProto._syncMedia = function () {
        if (this._closed) return;
        var remote = sectionsByMid(this._remote && this._remote.sdp);
        var local = sectionsByMid(this._local && this._local.sdp);
        var sending = false;
        var receivePayload = -1;
        this._transceivers.forEach(function (t) {
            var theirs = remote[t.mid];
            if (t._kind !== 'audio' || !theirs || !t._track || t.stopped) return;
            var payload = sectionNumber(theirs, /^a=rtpmap:(\d+) opus\//i);
            if (payload < 0) return;
            var direction = t.currentDirection || '';
            if (/recv/.test(direction)) {
                receivePayload = payload;
                remoteMuted(t.receiver.track, false);
            }
            if (sending || !/send/.test(direction)) return;
            var track = t.sender.track;
            var ssrc = sectionNumber(local[t.mid], /^a=ssrc:(\d+) /);
            sending = !!track && track.enabled !== false &&
                      track.readyState !== 'ended' && t._open &&
                      native.audioSend(this._id, true, t._track,
                                       ssrc > 0 ? ssrc : t._ssrc, payload,
                                       sectionNumber(theirs, AUDIO_LEVEL_EXT));
            if (sending) this._sent.audio = { ssrc: ssrc > 0 ? ssrc : t._ssrc, mid: t.mid };
        }, this);
        if (!sending) native.audioSend(this._id, false);
        if (receivePayload >= 0) native.audioReceive(this._id, receivePayload);
        this._syncVideo(remote, local);
        native.audioPlay(this._id, receivePayload >= 0 && playsAudioOf(this));
        if (!this._mediaTimer) {
            var self = this;
            this._mediaTimer = global.setInterval(function () {
                self._syncMedia();
            }, 250);
        }
    };

    pcProto._syncVideo = function (remote, local) {
        var sending = false;
        this._transceivers.forEach(function (t) {
            var theirs = remote[t.mid];
            if (t._kind !== 'video' || !theirs || !t._track || t.stopped) return;
            var payload = sectionNumber(theirs, /^a=rtpmap:(\d+) VP8\//i);
            if (payload < 0) return;
            var direction = t.currentDirection || '';
            if (/recv/.test(direction)) {
                var ssrcs = sectionSsrcs(theirs);
                var key = [payload, t._open ? t._track : -1].concat(ssrcs).join(',');
                if (t._videoKey !== key) {
                    t._videoKey = key;
                    var token = native.videoReceive(this._id, String(t.mid), payload,
                                                    ssrcs, t._open ? t._track : null,
                                                    sectionNumber(theirs, MID_EXT));
                    if (token) remoteVideo(t.receiver.track, token);
                }
                if (t.receiver.track._ndRtcVideo) remoteMuted(t.receiver.track, false);
            }
            if (sending || !/send/.test(direction)) return;
            var source = t.sender.track;
            var ssrc = sectionNumber(local[t.mid], /^a=ssrc:(\d+) /);
            sending = !!source && !!source._ndCamera && source.enabled !== false &&
                      source.readyState !== 'ended' && t._open &&
                      native.videoSend(this._id, true, t._track,
                                       ssrc > 0 ? ssrc : t._ssrc, payload);
            if (sending) this._sent.video = { ssrc: ssrc > 0 ? ssrc : t._ssrc, mid: t.mid };
        }, this);
        if (!sending) native.videoSend(this._id, false);
    };

    pcProto._signaling = function (state) {
        if (this.signalingState === state) return;
        this.signalingState = state;
        this.dispatchEvent(makeEvent('signalingstatechange'));
    };

    pcProto._fireTracks = function () {
        var self = this;
        var remote = {};
        sdpSections(this._remote && this._remote.sdp).forEach(function (s) {
            if (s.mid !== null) remote[s.mid] = s;
        });
        var known = this._remoteStreams || (this._remoteStreams = {});
        this._transceivers.forEach(function (transceiver) {
            var theirs = remote[transceiver.mid];
            var track = transceiver.receiver.track;
            var receiving = !!theirs && !theirs.rejected && !transceiver.stopped &&
                            /send/.test(theirs.direction) &&
                            /recv/.test(transceiver._direction);
            var id = receiving && theirs.msid && theirs.msid[0] !== '-'
                ? theirs.msid[0] : null;
            var previous = transceiver._remoteStreamId;
            if (previous !== id && previous !== null && known[previous]) {
                known[previous].removeTrack(track);
                if (!known[previous].getTracks().length) delete known[previous];
            }
            var streams = [];
            if (id) {
                if (!known[id]) {
                    known[id] = new MediaStream();
                    known[id].id = id;
                }
                if (previous !== id) known[id].addTrack(track);
                streams.push(known[id]);
            }
            transceiver._remoteStreamId = id;
            var was = transceiver._receiving;
            transceiver._receiving = receiving;
            if (receiving === was) return;
            later(function () {
                if (self._closed) return;
                if (receiving) {
                    self.dispatchEvent(makeEvent('track', {
                        receiver: transceiver.receiver, track: track,
                        streams: streams, transceiver: transceiver
                    }));
                } else {
                    remoteMuted(track, true);
                }
            });
        });
    };

    pcProto._applyDirections = function () {
        var local = {};
        var remote = {};
        sdpSections(this._local && native.local(this._id)).forEach(function (s) {
            if (s.mid !== null) local[s.mid] = s;
        });
        sdpSections(this._remote && this._remote.sdp).forEach(function (s) {
            if (s.mid !== null) remote[s.mid] = s;
        });
        this._transceivers.forEach(function (transceiver) {
            var mine = local[transceiver.mid];
            var theirs = remote[transceiver.mid];
            if (!mine || !theirs || transceiver.stopped) return;
            var send = /send/.test(mine.direction) && /recv/.test(theirs.direction) &&
                       !theirs.rejected;
            var recv = /recv/.test(mine.direction) && /send/.test(theirs.direction) &&
                       !theirs.rejected;
            transceiver.currentDirection = send && recv ? 'sendrecv'
                : send ? 'sendonly' : recv ? 'recvonly' : 'inactive';
        });
    };

    pcProto.setLocalDescription = function (desc, b, c) {
        var legacy = typeof b === 'function';
        var promise = this._chain(function () {
            var type = desc && desc.type ? String(desc.type) : null;
            if (type === 'rollback') return undefined;
            if (!type)
                type = this.signalingState === 'have-remote-offer' ? 'answer' : 'offer';
            if (type === 'offer')
                this._transceivers.forEach(function (t) { this._attach(t); }, this);
            native.setLocal(this._id, type);
            this._localGiven = !!(desc && desc.sdp);
            this._local = new RTCSessionDescription({
                type: type,
                sdp: this._localGiven ? String(desc.sdp) : native.local(this._id) || ''
            });
            if (type === 'offer') {
                this._signaling('have-local-offer');
            } else {
                this._applyDirections();
                this._signaling('stable');
                this._syncMedia();
            }
            return undefined;
        });
        return legacy ? settle(promise, b, c) : promise;
    };

    pcProto._adoptRemoteMedia = function (sdp) {
        var known = {};
        this._transceivers.forEach(function (t) { if (t.mid !== null) known[t.mid] = t; });
        sdpSections(sdp).forEach(function (section) {
            if (section.kind !== 'audio' && section.kind !== 'video') return;
            if (section.mid === null || known[section.mid]) return;
            var direction = section.direction === 'sendonly' ? 'recvonly'
                : section.direction === 'recvonly' ? 'sendonly' : section.direction;
            var transceiver = new RTCRtpTransceiver(this, section.kind, null,
                                                    { direction: direction });
            transceiver.mid = section.mid;
            transceiver._remoteOffered = true;
            this._transceivers.push(transceiver);
            var next = Number(section.mid);
            if (next === next && next >= this._nextMid) this._nextMid = next + 1;
        }, this);
    };

    pcProto.setRemoteDescription = function (desc, b, c) {
        var legacy = typeof b === 'function';
        var promise = this._chain(function () {
            if (!desc || !desc.type)
                throw new TypeError('A session description needs a type');
            var type = String(desc.type);
            if (type === 'rollback') return undefined;
            var sdp = String(desc.sdp || '');
            if (type === 'offer') this._adoptRemoteMedia(sdp);
            native.setRemote(this._id, sdp, type);
            this._remote = new RTCSessionDescription({ type: type, sdp: sdp });
            this.canTrickleIceCandidates = true;
            this._fireTracks();
            if (type === 'offer') {
                this._signaling('have-remote-offer');
            } else {
                this._applyDirections();
                this._signaling('stable');
                this._syncMedia();
            }
            return undefined;
        });
        return legacy ? settle(promise, b, c) : promise;
    };

    pcProto.addIceCandidate = function (candidate, b, c) {
        var legacy = typeof b === 'function';
        var promise = this._chain(function () {
            if (!candidate || !candidate.candidate) return undefined;
            if (!this._remote)
                throw domError('InvalidStateError', 'The remote description is not set');
            native.addCandidate(this._id, String(candidate.candidate),
                                candidate.sdpMid == null ? undefined
                                    : String(candidate.sdpMid));
            return undefined;
        });
        return legacy ? settle(promise, b, c) : promise;
    };

    pcProto.getConfiguration = function () {
        return Object.assign({ iceServers: [], iceTransportPolicy: 'all',
                               bundlePolicy: 'max-bundle', rtcpMuxPolicy: 'require',
                               iceCandidatePoolSize: 0 }, this._config);
    };
    pcProto.setConfiguration = function (config) {
        this._check();
        this._config = Object.assign({}, this._config, config || {});
    };
    pcProto.restartIce = function () { this._negotiationNeeded(); };

    pcProto.getStats = function () {
        var report = new global.Map();
        var now = global.performance && global.performance.timeOrigin
            ? global.performance.timeOrigin + global.performance.now() : Date.now();
        report.set('P', {
            id: 'P', type: 'peer-connection', timestamp: now,
            dataChannelsOpened: Object.keys(this._channels).length,
            dataChannelsClosed: 0
        });
        report.set('T01', {
            id: 'T01', type: 'transport', timestamp: now,
            dtlsState: this._dtls.state, iceState: this.iceConnectionState,
            bytesSent: 0, bytesReceived: 0, selectedCandidatePairId: 'CP01'
        });
        var pair = this._closed ? null : native.pair(this._id);
        if (pair) {
            var local = parseCandidate(pair[0]) || {};
            var remote = parseCandidate(pair[1]) || {};
            report.set('CP01', {
                id: 'CP01', type: 'candidate-pair', timestamp: now, transportId: 'T01',
                localCandidateId: 'L01', remoteCandidateId: 'R01', state: 'succeeded',
                nominated: true, writable: true, bytesSent: 0, bytesReceived: 0,
                currentRoundTripTime: 0, totalRoundTripTime: 0
            });
            report.set('L01', {
                id: 'L01', type: 'local-candidate', timestamp: now, transportId: 'T01',
                address: local.address, ip: local.address, port: local.port,
                protocol: local.protocol, candidateType: local.type,
                priority: local.priority, networkType: 'ethernet'
            });
            report.set('R01', {
                id: 'R01', type: 'remote-candidate', timestamp: now, transportId: 'T01',
                address: remote.address, ip: remote.address, port: remote.port,
                protocol: remote.protocol, candidateType: remote.type,
                priority: remote.priority
            });
        }
        var self = this;
        function received(kind, ssrc) {
            var found = { ssrc: ssrc, mid: undefined, trackIdentifier: undefined };
            sdpSections(self._remote && self._remote.sdp).forEach(function (section) {
                if (section.kind !== kind || sectionSsrcs(section).indexOf(ssrc) < 0) return;
                found.mid = section.mid;
            });
            self._transceivers.forEach(function (t) {
                if (t._kind !== kind || t.stopped) return;
                if (found.mid === undefined ? t._receiving : t.mid === found.mid) {
                    found.mid = t.mid;
                    found.trackIdentifier = t.receiver.track.id;
                }
            });
            return found;
        }
        var audio = this._closed ? null : native.audioStats(this._id);
        var from = audio && audio.packetsReceived ? received('audio', audio.ssrcReceived) : null;
        if (from)
            report.set('IA01', {
                id: 'IA01', type: 'inbound-rtp', kind: 'audio', mediaType: 'audio',
                timestamp: now, transportId: 'T01', ssrc: from.ssrc, mid: from.mid,
                trackIdentifier: from.trackIdentifier,
                packetsReceived: audio.packetsReceived,
                bytesReceived: audio.bytesReceived, packetsLost: 0, jitter: 0,
                audioLevel: Math.pow(10, -audio.levelReceived / 20)
            });
        if (audio && audio.packetsSent && this._sent.audio)
            report.set('OA01', {
                id: 'OA01', type: 'outbound-rtp', kind: 'audio', mediaType: 'audio',
                timestamp: now, transportId: 'T01', ssrc: this._sent.audio.ssrc,
                mid: this._sent.audio.mid,
                packetsSent: audio.packetsSent, bytesSent: audio.bytesSent
            });
        var video = this._closed ? null : native.videoStats(this._id);
        from = video && video.packetsReceived ? received('video', video.ssrcReceived) : null;
        if (from)
            report.set('IV01', {
                id: 'IV01', type: 'inbound-rtp', kind: 'video', mediaType: 'video',
                timestamp: now, transportId: 'T01', ssrc: from.ssrc, mid: from.mid,
                trackIdentifier: from.trackIdentifier,
                framesReceived: video.framesDecoded,
                packetsReceived: video.packetsReceived,
                bytesReceived: video.bytesReceived, packetsLost: video.packetsLost,
                framesDecoded: video.framesDecoded,
                keyFramesDecoded: video.keyFramesDecoded, pliCount: video.pliSent,
                frameWidth: video.widthReceived, frameHeight: video.heightReceived,
                jitter: 0
            });
        if (video && video.packetsSent && this._sent.video)
            report.set('OV01', {
                id: 'OV01', type: 'outbound-rtp', kind: 'video', mediaType: 'video',
                timestamp: now, transportId: 'T01', ssrc: this._sent.video.ssrc,
                mid: this._sent.video.mid,
                packetsSent: video.packetsSent, bytesSent: video.bytesSent,
                framesEncoded: video.framesEncoded,
                keyFramesEncoded: video.keyFramesEncoded,
                pliCount: video.pliReceived,
                frameWidth: video.widthSent, frameHeight: video.heightSent
            });
        return Promise.resolve(report);
    };

    pcProto.close = function () {
        if (this._closed) return;
        var id = this._id;
        if (this._mediaTimer) global.clearInterval(this._mediaTimer);
        Object.keys(this._channels).forEach(function (key) {
            this._channels[key].readyState = 'closed';
        }, this);
        this._transceivers.forEach(function (t) {
            t.stopped = true;
            t.currentDirection = 'stopped';
            t.receiver.track._ndRemote.tracks.forEach(function (track) {
                track.readyState = 'ended';
            });
        });
        this._closed = true;
        this._channels = {};
        this.connectionState = 'closed';
        this.iceConnectionState = 'closed';
        this.signalingState = 'closed';
        this._ice.state = 'closed';
        this._dtls.state = 'closed';
        if (this._sctp) this._sctp.state = 'closed';
        native.close(id);
    };

    RTCPeerConnection.generateCertificate = function () {
        return Promise.resolve({
            expires: Date.now() + 2592000000,
            getFingerprints: function () { return []; }
        });
    };

    expose('RTCPeerConnection', RTCPeerConnection);
    expose('webkitRTCPeerConnection', RTCPeerConnection);
    expose('RTCSessionDescription', RTCSessionDescription);
    expose('RTCIceCandidate', RTCIceCandidate);
    expose('RTCDataChannel', RTCDataChannel);
    expose('RTCRtpSender', RTCRtpSender);
    expose('RTCRtpReceiver', RTCRtpReceiver);
    expose('RTCRtpTransceiver', RTCRtpTransceiver);
    expose('RTCIceTransport', RTCIceTransport);
    expose('RTCDtlsTransport', RTCDtlsTransport);
    expose('RTCSctpTransport', RTCSctpTransport);
    expose('RTCPeerConnectionIceEvent', RTCPeerConnectionIceEvent);
    expose('RTCTrackEvent', RTCTrackEvent);
    expose('RTCDataChannelEvent', RTCDataChannelEvent);
    expose('RTCErrorEvent', RTCErrorEvent);
})(globalThis);
