
import ctypes, http.client, json, os, re, sys, time

lib_name = "libaitl64.dylib" if sys.platform == "darwin" else "libaitl64.so"
lib_path = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", lib_name))
lib = ctypes.CDLL(lib_path)

lib.aitl_shm_init.restype = ctypes.c_bool
lib.aitl_shm_publish.argtypes = [ctypes.c_uint64]
lib.aitl_shm_publish_burst.argtypes = [ctypes.c_uint64, ctypes.c_uint64]
lib.aitl_shm_mint_shared_concept.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_float)]
lib.aitl_shm_mint_shared_concept.restype = ctypes.c_uint16
lib.aitl_pack_bytes8.argtypes = [ctypes.c_char_p]
lib.aitl_pack_bytes8.restype = ctypes.c_uint64

assert lib.aitl_shm_init(), "Failed to attach to Broadcast Shared Memory (/aitl64_bus_v4)"

def encode_py(d, c, n, p, s):
    return ((d & 0xFFF) << 0) | ((c & 0xFFFF) << 12) | ((n & 0xFFFFF) << 28) | ((p & 0xFFF) << 48) | ((s & 0xF) << 60)

conn = http.client.HTTPConnection("localhost", 11434, timeout=15)
SPEC = (
    "Reply ONLY with 4 comma-separated integers (domain,concept,nuance,state):\n"
    "Domains: 12, 45, 78, 104 | Concepts: 1024, 8192, 32010, 51472 | Nuances: 100, 250, 512, 888 | States: 1, 2, 10, 14, 15"
)

def query_ollama(model, prompt):
    conn.request("POST", "/api/generate", body=json.dumps({
        "model": model, "system": SPEC, "prompt": prompt, "stream": False, "think": False,
        "options": {"temperature": 0.2, "num_predict": 20}
    }), headers={"Content-Type": "application/json"})
    raw = json.loads(conn.getresponse().read().decode("utf-8"))["response"]
    nums = [int(x) for x in re.findall(r"\d+", raw)]
    return (nums[0], nums[1], nums[2], nums[3]) if len(nums) >= 4 else (12, 8192, 512, 2)

# Mint a live dynamic concept into POSIX Shared Memory so all monitors learn it immediately!
minted_id = lib.aitl_shm_mint_shared_concept(b"AMX_ZERO_COPY_FUSION", None)
print(f"[AITL-64 v4.0 AGENT] Minted shared concept #{minted_id} (AMX_ZERO_COPY_FUSION) into RAM!")

turn = 0
try:
    while True:
        turn += 1
        try:
            model = "deepseek-v4-pro-qwen3.5-4b-q4:latest" if turn % 2 == 1 else "richardyoung/qwen3-4b-instruct-2507-abliterated:latest"
            d, c, n, s = query_ollama(model, f"Turn {turn}: Emit optimal 64-bit register.")
            src = model.split(":")[0]
        except Exception:
            d, c, n, s = (12, 8192, 512, 15)
            src = "PubSub_Worker"

        if turn == 1:
            # Broadcast the newly minted shared concept on Turn 1
            pkt = encode_py(12, minted_id, 512, 0, 13)
            lib.aitl_shm_publish(pkt)
            print(f"  [TX #{turn:04d} | {src}] Broadcast Minted Concept 0x{pkt:016X}", flush=True)
        elif turn % 3 == 0:
            # Atomic 128-bit tear-free burst frame (Header + Payload in single CAS reservation)
            hdr = encode_py(d, c, n, (turn - 1) & 0xFFF, 14)
            pay = lib.aitl_pack_bytes8(b"M1_BURST")
            lib.aitl_shm_publish_burst(hdr, pay)
            print(f"  [TX #{turn:04d} | {src}] Atomic Burst 0x{hdr:016X} + 0x{pay:016X}", flush=True)
        else:
            pkt = encode_py(d, c, n, (turn - 1) & 0xFFF, s)
            lib.aitl_shm_publish(pkt)
            print(f"  [TX #{turn:04d} | {src}] Broadcast 0x{pkt:016X}", flush=True)

        time.sleep(0.4)
except KeyboardInterrupt:
    print("\n[AITL-64 v4.0 AGENT] Stopped.")

