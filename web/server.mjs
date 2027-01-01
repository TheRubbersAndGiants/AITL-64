
import { ThoughtBus } from "../js/aitl64.mjs";
import { readFileSync } from "node:fs";

const bus = new ThoughtBus();
const html = readFileSync(new URL("./index.html", import.meta.url), "utf8");
const clients = new Set();

const server = Bun.serve({
  port: 3064,
  fetch(req, srv) {
    if (srv.upgrade(req)) return;
    return new Response(html, { headers: { "Content-Type": "text/html; charset=utf-8" } });
  },
  websocket: {
    open(ws) { clients.add(ws); },
    close(ws) { clients.delete(ws); },
    message() {}
  }
});

// Zero-copy binary drain loop: forwards raw 8-byte registers straight from RAM to WebSocket
setInterval(() => {
  if (clients.size === 0) return;
  const pkts = bus.pollBatch(128);
  if (pkts.length === 0) return;
  const rawBuf = new BigUint64Array(pkts).buffer;
  for (const ws of clients) ws.send(rawBuf);
}, 4); // 250 Hz tick (<4ms UI latency)

console.log(`AITL-64 Zero-Copy Binary WebSocket UI running at http://localhost:${server.port}`);

