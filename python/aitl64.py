
import ctypes, os, struct, sys

class ThoughtBus:
    """Zero-boilerplate Python SDK for AITL-64 Seqlock Shared Memory & AMX/BLAS Quantizer."""
    def __init__(self, lib_path=None):
        if lib_path is None:
            name = "libaitl64.dylib" if sys.platform == "darwin" else "libaitl64.so"
            base = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
            for candidate in [os.path.join(base, name), os.path.join(base, "build", name)]:
                if os.path.exists(candidate):
                    lib_path = candidate
                    break
        if not lib_path or not os.path.exists(lib_path):
            raise FileNotFoundError("libaitl64 shared library not found. Build with CMake first.")

        self.lib = ctypes.CDLL(lib_path)
        self.lib.aitl_shm_init.restype = ctypes.c_bool
        self.lib.aitl_shm_publish.argtypes = [ctypes.c_uint64]
        self.lib.aitl_shm_publish_burst.argtypes = [ctypes.c_uint64, ctypes.c_uint64]
        self.lib.aitl_shm_subscribe.restype = ctypes.c_uint64
        self.lib.aitl_shm_poll_batch.argtypes = [ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint64), ctypes.c_size_t]
        self.lib.aitl_shm_poll_batch.restype = ctypes.c_size_t
        self.lib.aitl_shm_mint_shared_concept.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_float)]
        self.lib.aitl_shm_mint_shared_concept.restype = ctypes.c_uint16
        self.lib.aitl_shm_lookup_shared_concept.argtypes = [ctypes.c_uint16, ctypes.c_char_p]
        self.lib.aitl_shm_lookup_shared_concept.restype = ctypes.c_bool
        self.lib.aitl_pack_bytes8.argtypes = [ctypes.c_char_p]
        self.lib.aitl_pack_bytes8.restype = ctypes.c_uint64
        self.lib.aitl_decode_raw.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint16),
                                             ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint8)]

        if not self.lib.aitl_shm_init():
            raise RuntimeError("Failed to initialize POSIX Shared Memory Bus")
        self._cursor = ctypes.c_uint64(self.lib.aitl_shm_subscribe())
        self._buf = (ctypes.c_uint64 * 128)()
        self._str_buf = ctypes.create_string_buffer(54)

    @staticmethod
    def encode(domain_id: int, concept_id: int, nuance_id: int, parent_ref: int = 0, exec_state: int = 0xF) -> int:
        return ((domain_id & 0xFFF) << 0) | ((concept_id & 0xFFFF) << 12) | ((nuance_id & 0xFFFFF) << 28) | ((parent_ref & 0xFFF) << 48) | ((exec_state & 0xF) << 60)

    def decode(self, pkt: int) -> dict:
        d, c, n, p, s = ctypes.c_uint16(), ctypes.c_uint16(), ctypes.c_uint32(), ctypes.c_uint16(), ctypes.c_uint8()
        self.lib.aitl_decode_raw(pkt, ctypes.byref(d), ctypes.byref(c), ctypes.byref(n), ctypes.byref(p), ctypes.byref(s))
        return {"domain": d.value, "concept": c.value, "nuance": n.value, "parent": p.value, "state": s.value}

    def publish(self, domain_id: int, concept_id: int, nuance_id: int, parent_ref: int = 0, exec_state: int = 0xF, burst_text: str = None):
        pkt = self.encode(domain_id, concept_id, nuance_id, parent_ref, exec_state if not burst_text else 0xE)
        if burst_text:
            payload = self.lib.aitl_pack_bytes8(burst_text.encode("utf-8")[:8])
            self.lib.aitl_shm_publish_burst(pkt, payload)
        else:
            self.lib.aitl_shm_publish(pkt)

    def poll(self) -> list:
        count = self.lib.aitl_shm_poll_batch(ctypes.byref(self._cursor), self._buf, 128)
        return [self._buf[i] for i in range(count)]

    def mint_concept(self, label: str) -> int:
        return self.lib.aitl_shm_mint_shared_concept(label.encode("utf-8"), None)

    def lookup_concept(self, concept_id: int):
        if self.lib.aitl_shm_lookup_shared_concept(concept_id, self._str_buf):
            return self._str_buf.value.decode("utf-8", errors="replace")
        return None

