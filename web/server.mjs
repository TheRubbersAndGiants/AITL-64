
import { ThoughtBus } from "../js/aitl64.mjs";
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
      const label = bus.lookupConcept(id);
      return Response.json({ id, label });
    }
    if (srv.upgrade(req)) return;
    return new Response(html, { headers: { "Content-Type": "text/html; charset=utf-8" } });
  },
  websocket: {
    open(ws) { clients.add(ws); },
    close(ws) { clients.delete(ws); },
    message(ws, msg) {
      // Bi-directional steering: Browser sends raw 8-byte ArrayBuffer -> pushed directly to /aitl64_bus_v50!
      if (msg instanceof Uint8Array && msg.byteLength >= 8) {
        const view = new DataView(msg.buffer, msg.byteOffset, 8);
        const raw = view.getBigUint64(0, true);
        const dom = Number((raw >> 0n) & 0xFFFn);
        const con = Number((raw >> 12n) & 0xFFFFn);
        const nua = Number((raw >> 28n) & 0xFFFFFn);
        const ref = Number((raw >> 48n) & 0xFFFn);
        const st  = Number((raw >> 60n) & 0xFn);
        bus.publish(dom, con, nua, ref, st);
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

console.log(`AITL-64 Bi-Directional + Acoustic/Optical Transceiver UI: http://localhost:${server.port}`);

