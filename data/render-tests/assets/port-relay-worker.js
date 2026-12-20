let port = null;
let name = "";
onmessage = (event) => {
  name = event.data.name;
  port = event.ports[0];
  port.onmessage = (inner) => {
    const data = inner.data;
    if (data.kind === "ping") {
      port.postMessage({ kind: "pong", from: name, bytes: data.buffer.byteLength, text: data.text });
    } else if (data.kind === "port") {
      inner.ports[0].postMessage("through-relayed-port:" + name);
    } else {
      postMessage({ kind: "result", from: name, data });
      const extra = new MessageChannel();
      extra.port1.onmessage = (reply) => postMessage({ kind: "result", from: name, data: { kind: "nested", text: reply.data } });
      port.postMessage({ kind: "port" }, [extra.port2]);
    }
  };
  if (event.data.start) {
    const buffer = new Uint8Array([1, 2, 3, 4, 5]).buffer;
    port.postMessage({ kind: "ping", text: "queued-before-arrival", buffer }, [buffer]);
  }
};
