
import { dlopen, FFIType, ptr } from "bun:ffi";
import { existsSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const __dir = dirname(fileURLToPath(import.meta.url));
const ext = process.platform === "darwin" ? "dylib" : "so";
const candidates = [
  resolve(__dir, "..", `libaitl64.${ext}`),
  resolve(__dir, "..", "build", `libaitl64.${ext}`),
];
const libPath = candidates.find((p) => existsSync(p));
if (!libPath) throw new Error(`libaitl64.${ext} not found. Build with CMake first.`);

const { symbols } = dlopen(libPath, {
  aitl_shm_init: { args: [], returns: FFIType.bool },
  aitl_shm_publish: { args: [FFIType.u64], returns: FFIType.void },
  aitl_shm_publish_burst: { args: [FFIType.u64, FFIType.u64], returns: FFIType.void },
  aitl_shm_subscribe: { args: [], returns: FFIType.u64 },
  aitl_shm_poll_batch: { args: [FFIType.ptr, FFIType.ptr, FFIType.u64], returns: FFIType.u64 },
  aitl_shm_mint_shared_concept: { args: [FFIType.ptr, FFIType.ptr], returns: FFIType.u16 },
  aitl_shm_lookup_shared_concept: { args: [FFIType.u16, FFIType.ptr], returns: FFIType.bool },
  aitl_pack_bytes8: { args: [FFIType.ptr], returns: FFIType.u64 },
});

export const STATE_LEARN_CONCEPT = 0xD;
export const STATE_CHAIN_NEXT    = 0xE;
export const STATE_COMMIT_FINAL  = 0xF;

export function encode(domainId, conceptId, nuanceId, parentRef = 0, execState = 0xF) {
  return (
    (BigInt(domainId & 0xfff) << 0n) |
    (BigInt(conceptId & 0xffff) << 12n) |
    (BigInt(nuanceId & 0xfffff) << 28n) |
    (BigInt(parentRef & 0xfff) << 48n) |
    (BigInt(execState & 0xf) << 60n)
  );
}

export function decode(pkt) {
  const v = BigInt(pkt);
  return {
    domain: Number((v >> 0n) & 0xfffn),
    concept: Number((v >> 12n) & 0xffffn),
    nuance: Number((v >> 28n) & 0xfffffn),
    parent: Number((v >> 48n) & 0xfffn),
    state: Number((v >> 60n) & 0xfn),
  };
}

export class ThoughtBus {
  constructor() {
    if (!symbols.aitl_shm_init()) {
      throw new Error("Failed to attach to POSIX Shared Memory (/aitl64_bus_v50)");
    }
    this._cursor = new BigUint64Array([BigInt(symbols.aitl_shm_subscribe())]);
    this._batchBuf = new BigUint64Array(128);
    this._strBuf = new Uint8Array(54);
  }

  publish(domainId, conceptId, nuanceId, parentRef = 0, execState = 0xF) {
    symbols.aitl_shm_publish(encode(domainId, conceptId, nuanceId, parentRef, execState));
  }

  publishBurst(domainId, conceptId, nuanceId, parentRef = 0, inlineText = "") {
    const hdr = encode(domainId, conceptId, nuanceId, parentRef, STATE_CHAIN_NEXT);
    const cBytes = new TextEncoder().encode(inlineText + "\0");
    const pay = symbols.aitl_pack_bytes8(ptr(cBytes));
    symbols.aitl_shm_publish_burst(hdr, pay);
  }

  pollBatch(maxCount = 128) {
    const count = Number(symbols.aitl_shm_poll_batch(ptr(this._cursor), ptr(this._batchBuf), Math.min(maxCount, 128)));
    return Array.from(this._batchBuf.subarray(0, count));
  }

  mintConcept(label) {
    const cBytes = new TextEncoder().encode(label + "\0");
    return symbols.aitl_shm_mint_shared_concept(ptr(cBytes), null);
  }

  lookupConcept(id) {
    this._strBuf.fill(0);
    if (!symbols.aitl_shm_lookup_shared_concept(id, ptr(this._strBuf))) return null;
    const end = this._strBuf.indexOf(0);
    return new TextDecoder().decode(this._strBuf.subarray(0, end === -1 ? 54 : end));
  }
}

