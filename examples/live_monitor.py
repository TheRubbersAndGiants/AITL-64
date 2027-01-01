
import ctypes, os, struct, sys, time

lib_name = "libaitl64.dylib" if sys.platform == "darwin" else "libaitl64.so"
lib_path = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", lib_name))
lib = ctypes.CDLL(lib_path)

lib.aitl_shm_init.restype = ctypes.c_bool
lib.aitl_shm_subscribe.restype = ctypes.c_uint64
lib.aitl_shm_poll_batch.argtypes = [ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint64), ctypes.c_size_t]
lib.aitl_shm_poll_batch.restype = ctypes.c_size_t
lib.aitl_shm_lookup_shared_concept.argtypes = [ctypes.c_uint16, ctypes.c_char_p]
lib.aitl_shm_lookup_shared_concept.restype = ctypes.c_bool
lib.aitl_decode_raw.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint16),
                                ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint8)]

assert lib.aitl_shm_init(), "Failed to attach to Seqlock Shared Memory (/aitl64_bus_v50)"

DOMAINS  = {12: "SYS_ARCH", 45: "NEURAL_ENGINE", 78: "ASYNC_PIPELINE", 104: "CONSENSUS_SEC"}
CONCEPTS = {1024: "KV_CACHE_COMPRESS", 8192: "ZERO_COPY_RING_BUS", 32010: "PRUNE_THINK_TOKENS", 51472: "FIX_CONCURRENCY_LEAK"}
NUANCES  = {100: "LATENCY_<1MS", 250: "HIGH_LOAD_10K", 512: "M1_128B_CACHE_ALIGN", 888: "VERIFIED_CONF_99"}
STATES   = {1: "HYPOTHESIZE", 2: "VERIFY_PEER", 10: "AUTO_EXECUTE", 13: "LEARN_NEW_CONCEPT", 14: "CHAIN_BURST_NEXT", 15: "COMMIT_FINAL"}

cursor = ctypes.c_uint64(lib.aitl_shm_subscribe())
batch_buf = (ctypes.c_uint64 * 64)()
shared_buf = ctypes.create_string_buffer(54)

print("====================================================================================================")
print("  AITL-64 v5.1 SEQLOCK BATCH MONITOR (/aitl64_bus_v50) - Zero-Torn-Read Pub/Sub Listener")
print("====================================================================================================\n")

seq = 0
expect_burst = False

try:
    while True:
        count = lib.aitl_shm_poll_batch(ctypes.byref(cursor), batch_buf, 64)
        if count == 0:
            time.sleep(0.0002)
            continue
        for i in range(count):
            raw = batch_buf[i]
            if expect_burst:
                raw_bytes = struct.pack("<Q", raw).rstrip(b"\x00").decode("utf-8", errors="replace")
                print(f"    +--> [ATOMIC BURST PAYLOAD] 0x{raw:016X} -> \"{raw_bytes}\"", flush=True)
                expect_burst = False
                continue

            seq += 1
            d, c, n, p, s = ctypes.c_uint16(), ctypes.c_uint16(), ctypes.c_uint32(), ctypes.c_uint16(), ctypes.c_uint8()
            lib.aitl_decode_raw(raw, ctypes.byref(d), ctypes.byref(c), ctypes.byref(n), ctypes.byref(p), ctypes.byref(s))

            if c.value in CONCEPTS:
                c_label = CONCEPTS[c.value]
            elif lib.aitl_shm_lookup_shared_concept(c.value, shared_buf):
                c_label = f"SHARED_VOCAB(#{c.value}:{shared_buf.value.decode()})"
            else:
                c_label = f"CONCEPT_#{c.value}"

            print(f"  [RX #{seq:04d}] 0x{raw:016X} -> [{DOMAINS.get(d.value, d.value)}] :: {c_label} | {NUANCES.get(n.value, n.value)} (Ref:#{p.value}) => {STATES.get(s.value, s.value)}", flush=True)
            if s.value == 14:
                expect_burst = True
except KeyboardInterrupt:
    print("\n[AITL-64 v5.1 MONITOR] Stopped.")

