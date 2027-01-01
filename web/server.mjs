
import { ThoughtBus, decode } from "../js/aitl64.mjs";
import { readFileSync } from "node:fs";

const bus = new ThoughtBus();
const html = readFileSync(new URL("./index.html", import.meta.url), "utf8");
const clients = new Set();

const server = Bun.serve({
  port: 3064,
  fetch(req, srv) {
    const url = new URL(req.url);
    if (url.pathname.startsWith("/vocab/")) {
      const id = Number(url.pathname.split("/")[2]);
      const label = Number.isFinite(id) ? bus.lookupConcept(id) : null;
      return Response.json({ id, label });
    }
    if (srv.upgrade(req)) return;
    return new Response(html, { headers: { "Content-Type": "text/html; charset=utf-8" } });
  },
  websocket: {
    open(ws) { clients.add(ws); },
    close(ws) { clients.delete(ws); },
    message(ws, msg) {
      if (msg instanceof Uint8Array && msg.byteLength === 8) {
        const raw = new DataView(msg.buffer, msg.byteOffset, 8).getBigUint64(0, true);
        const d = decode(raw);
        bus.publish(d.domain, d.concept, d.nuance, d.parent, d.state);
      } else if (msg instanceof Uint8Array && msg.byteLength === 16) {
        const dv = new DataView(msg.buffer, msg.byteOffset, 16);
        const d = decode(dv.getBigUint64(0, true));
        const text = new TextDecoder().decode(new Uint8Array(msg.buffer, msg.byteOffset + 8, 8)).replace(/\0/g, "");
        bus.publishBurst(d.domain, d.concept, d.nuance, d.parent, text);
      }
    }
  }
});

setInterval(() => {
  if (clients.size === 0) return;
  const pkts = bus.pollBatch(128);
  if (pkts.length === 0) return;
  const rawBuf = new BigUint64Array(pkts).buffer;
  for (const ws of clients) ws.send(rawBuf);
}, 4);

console.log(`AITL-64 Live Code-Patch & Binary WebSocket UI running at http://localhost:${server.port}`);

