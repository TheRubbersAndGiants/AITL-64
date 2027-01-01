
import ctypes, http.client, json, os, time

lib = ctypes.CDLL(os.path.abspath("./libaitl64.dylib"))
lib.aitl_shm_init.restype = ctypes.c_bool
lib.aitl_load_snapshot.argtypes = [ctypes.c_char_p]
lib.aitl_load_snapshot.restype = ctypes.c_bool
lib.aitl_quantize_batch_sgemm.argtypes = [ctypes.POINTER(ctypes.c_float), ctypes.c_size_t, ctypes.POINTER(ctypes.c_uint64)]

assert lib.aitl_shm_init()
assert lib.aitl_load_snapshot(b"codebook_v2.aitl"), "Run previous snapshot step if missing"

conn = http.client.HTTPConnection("localhost", 11434, timeout=30)
conn.request("POST", "/api/embeddings", body=json.dumps({"model": "nomic-embed-text:latest", "prompt": "Zero-copy 128B ring buffer"}),
             headers={"Content-Type": "application/json"})
vec = json.loads(conn.getresponse().read().decode("utf-8"))["embedding"]

BATCH = 64
batch_in  = (ctypes.c_float * (BATCH * len(vec)))(*(vec * BATCH))
batch_out = (ctypes.c_uint64 * BATCH)()

# Warmup
lib.aitl_quantize_batch_sgemm(batch_in, BATCH, batch_out)

ITERS = 10000
t0 = time.perf_counter_ns()
for _ in range(ITERS):
    lib.aitl_quantize_batch_sgemm(batch_in, BATCH, batch_out)
total_vecs = ITERS * BATCH
ns_per_vec = (time.perf_counter_ns() - t0) / total_vecs

print("====================================================================================================")
print("  AITL-64 v4.2 ZERO-ALLOCATION HIERARCHICAL RVQ + APPLE AMX SGEMM BATCH BENCHMARK")
print("====================================================================================================")
print(f"  -> Batch-64 RVQ SGEMM Latency : {ns_per_vec:.1f} ns/vector ({1e9/ns_per_vec:,.0f} neural vectors/sec)")
print(f"  -> Sample Quantized Register  : 0x{batch_out[0]:016X} (8 bytes)")

