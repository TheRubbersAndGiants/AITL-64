#include <initializer_list>

#include <sys/stat.h>
#include "../include/aitl64.hpp"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(__APPLE__)
#define ACCELERATE_NEW_LAPACK
#include <Accelerate/Accelerate.h>
#elif defined(__AVX2__)
#include <immintrin.h>
#endif

using namespace aitl64;

static SharedBroadcastBusV5* g_shm = nullptr;
static const char* SHM_NAME = "/aitl64_bus_v50";

struct CodebookMatrix {
    uint32_t* ids    = nullptr;
    float*    mat    = nullptr;
    size_t    rows   = 0;
    size_t    cap    = 0;
    size_t    dim    = 0;
};

static CodebookMatrix g_dom, g_con, g_nua;

struct ScratchArena {
    float*         norm_batch = nullptr;
    float*         scores     = nullptr;
    float*         norms      = nullptr;
    uint16_t*      dom_ids    = nullptr;
    uint16_t*      con_ids    = nullptr;
    ThoughtPacket* pkts       = nullptr;
    size_t         cap_floats = 0;
    size_t         cap_batch  = 0;

    void ensure(size_t batch_size, size_t max_floats) {
        if (max_floats > cap_floats) {
            std::free(norm_batch); std::free(scores);
            cap_floats = max_floats * 2;
            norm_batch = static_cast<float*>(std::aligned_alloc(128, ((cap_floats * sizeof(float) + 127) & ~127ULL)));
            scores     = static_cast<float*>(std::aligned_alloc(128, ((cap_floats * sizeof(float) + 127) & ~127ULL)));
        }
        if (batch_size > cap_batch) {
            std::free(norms); std::free(dom_ids); std::free(con_ids); std::free(pkts);
            cap_batch = batch_size * 2;
            norms     = static_cast<float*>(std::aligned_alloc(64, ((cap_batch * sizeof(float) + 63) & ~63ULL)));
            dom_ids   = static_cast<uint16_t*>(std::aligned_alloc(64, ((cap_batch * sizeof(uint16_t) + 63) & ~63ULL)));
            con_ids   = static_cast<uint16_t*>(std::aligned_alloc(64, ((cap_batch * sizeof(uint16_t) + 63) & ~63ULL)));
            pkts      = static_cast<ThoughtPacket*>(std::aligned_alloc(64, ((cap_batch * sizeof(ThoughtPacket) + 63) & ~63ULL)));
        }
    }
};
static thread_local ScratchArena t_scratch;

static inline void cpu_relax() noexcept {
#if defined(__aarch64__)
    __builtin_arm_yield();
#elif defined(__x86_64__)
    __builtin_ia32_pause();
#endif
}

constexpr uint64_t VOCAB_COMMIT_BIT = 0x8000000000000000ULL;

static inline uint64_t fnv1a_64(const char* str) noexcept {
    if (!str) return 0;
    uint64_t h = 14695981039346656037ULL;
    while (*str) {
        h ^= static_cast<uint8_t>(*str++);
        h *= 1099511628211ULL;
    }
    h &= ~VOCAB_COMMIT_BIT;
    return h == 0 ? 1 : h;
}

static inline float fast_dot(const float* __restrict a, const float* __restrict b, size_t n) noexcept {
#if defined(__APPLE__)
    float res = 0.0f;
    vDSP_dotpr(a, 1, b, 1, &res, n);
    return res;
#elif defined(__AVX2__)
    __m256 sum = _mm256_setzero_ps();
    size_t i = 0;
    for (; i + 8 <= n; i += 8) sum = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), sum);
    alignas(32) float tmp[8];
    _mm256_store_ps(tmp, sum);
    float res = tmp[0]+tmp[1]+tmp[2]+tmp[3]+tmp[4]+tmp[5]+tmp[6]+tmp[7];
    for (; i < n; ++i) res += a[i] * b[i];
    return res;
#else
    float res = 0.0f;
    for (size_t i = 0; i < n; ++i) res += a[i] * b[i];
    return res;
#endif
}

static inline void normalize_batch_rows(float* mat, size_t B, size_t dim, float* scratch_norms, uint8_t* valid_flags = nullptr) noexcept {
    if (valid_flags) {
        for (size_t b = 0; b < B; ++b) {
            float* row = mat + b * dim;
            float sum_sq = 0.0f;
            bool ok = true;
            for (size_t c = 0; c < dim; ++c) {
                float v = row[c];
                if (!std::isfinite(v)) { ok = false; break; }
                sum_sq += v * v;
            }
            valid_flags[b] = (ok && sum_sq > 1e-12f) ? 1 : 0;
            if (!valid_flags[b]) std::memset(row, 0, dim * sizeof(float));
        }
    }
#if defined(__APPLE__)
    for (size_t b = 0; b < B; ++b) {
        vDSP_svesq(mat + b * dim, 1, &scratch_norms[b], dim);
        scratch_norms[b] += 1e-12f;
    }
    int n_int = static_cast<int>(B);
    vvrsqrtf(scratch_norms, scratch_norms, &n_int);
    for (size_t b = 0; b < B; ++b) {
        vDSP_vsmul(mat + b * dim, 1, &scratch_norms[b], mat + b * dim, 1, dim);
    }
#else
    for (size_t b = 0; b < B; ++b) {
        float* row = mat + b * dim;
        float inv = 1.0f / (std::sqrt(fast_dot(row, row, dim)) + 1e-9f);
        for (size_t c = 0; c < dim; ++c) row[c] *= inv;
    }
#endif
}

static inline void vec_sub(float* __restrict dst, const float* __restrict sub, size_t dim) noexcept {
#if defined(__APPLE__)
    vDSP_vsub(sub, 1, dst, 1, dst, 1, dim);
#else
    for (size_t i = 0; i < dim; ++i) dst[i] -= sub[i];
#endif
}

static void alloc_cb(CodebookMatrix& cb, size_t cap, size_t dim) {
    std::free(cb.ids); std::free(cb.mat);
    cb.cap = cap; cb.dim = dim; cb.rows = 0;
    cb.ids = static_cast<uint32_t*>(std::aligned_alloc(128, ((cap * sizeof(uint32_t) + 127) & ~127ULL)));
    cb.mat = static_cast<float*>(std::aligned_alloc(128, ((cap * dim * sizeof(float) + 127) & ~127ULL)));
}

static void append_cb(CodebookMatrix& cb, uint32_t id, const float* vec) {
    if (cb.rows >= cb.cap || !vec) return;
    size_t r = cb.rows++;
    cb.ids[r] = id;
    float* dst = cb.mat + r * cb.dim;
    std::memcpy(dst, vec, cb.dim * sizeof(float));
    float tmp = 0.0f;
    normalize_batch_rows(dst, 1, cb.dim, &tmp);
}

static inline void batch_mat_mul(const float* A, size_t B, size_t dim, const CodebookMatrix& cb, float* out_scores) noexcept {
#if defined(__APPLE__)
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasTrans,
                static_cast<int>(B), static_cast<int>(cb.rows), static_cast<int>(dim),
                1.0f, A, static_cast<int>(dim), cb.mat, static_cast<int>(dim),
                0.0f, out_scores, static_cast<int>(cb.rows));
#else
    for (size_t b = 0; b < B; ++b) {
        for (size_t r = 0; r < cb.rows; ++r) {
            out_scores[b * cb.rows + r] = fast_dot(A + b * dim, cb.mat + r * dim, dim);
        }
    }
#endif
}

static inline size_t row_argmax(const float* row, size_t len) noexcept {
#if defined(__APPLE__)
    float mv = -1e9f; vDSP_Length idx = 0;
    vDSP_maxvi(row, 1, &mv, &idx, len);
    return static_cast<size_t>(idx);
#else
    size_t best = 0; float mv = row[0];
    for (size_t i = 1; i < len; ++i) if (row[i] > mv) { mv = row[i]; best = i; }
    return best;
#endif
}

extern "C" {

void aitl_shm_reset() {
    shm_unlink(SHM_NAME);
    g_shm = nullptr;
}

bool aitl_shm_init() {
    int fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    if (fd < 0) return false;
    struct stat st{};
    if (fstat(fd, &st) != 0) { close(fd); return false; }
    if (st.st_size == 0 && ftruncate(fd, sizeof(SharedBroadcastBusV5)) != 0) { close(fd); return false; }
    void* ptr = mmap(nullptr, sizeof(SharedBroadcastBusV5), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (ptr == MAP_FAILED) return false;
    g_shm = reinterpret_cast<SharedBroadcastBusV5*>(ptr);
    if (g_shm->magic.load(std::memory_order_acquire) != 0x4149544C36345636ULL) {
        for (size_t i = 0; i < SHM_CAPACITY; ++i) g_shm->slots[i].seq.store(0, std::memory_order_relaxed);
        for (size_t i = 0; i < MAX_DYN_VOCAB; ++i) g_shm->dyn_vocab[i].hash.store(0, std::memory_order_relaxed);
        g_shm->write_cursor.store(0, std::memory_order_relaxed);
        g_shm->magic.store(0x4149544C36345636ULL, std::memory_order_release);
    }
    return true;
}

void aitl_shm_publish(ThoughtPacket pkt) {
    if (!g_shm) return;
    uint64_t pos = g_shm->write_cursor.fetch_add(1, std::memory_order_relaxed);
    SeqlockSlot& slot = g_shm->slots[pos & (SHM_CAPACITY - 1)];
    slot.seq.store(pos * 2 + 1, std::memory_order_release);
    slot.data = pkt;
    slot.seq.store(pos * 2 + 2, std::memory_order_release);
}

void aitl_shm_publish_batch(const ThoughtPacket* pkts, size_t count) {
    if (!g_shm || !pkts || count == 0) return;
    uint64_t base = g_shm->write_cursor.fetch_add(count, std::memory_order_relaxed);
    for (size_t i = 0; i < count; ++i) {
        uint64_t pos = base + i;
        SeqlockSlot& slot = g_shm->slots[pos & (SHM_CAPACITY - 1)];
        slot.seq.store(pos * 2 + 1, std::memory_order_release);
        slot.data = pkts[i];
        slot.seq.store(pos * 2 + 2, std::memory_order_release);
    }
}

void aitl_shm_publish_burst(ThoughtPacket header_pkt, ThoughtPacket payload_pkt) {
    ThoughtPacket pair[2] = {header_pkt, payload_pkt};
    aitl_shm_publish_batch(pair, 2);
}

uint64_t aitl_shm_subscribe() {
    return g_shm ? g_shm->write_cursor.load(std::memory_order_acquire) : 0;
}

bool aitl_shm_poll_wait(uint64_t* local_cursor, ThoughtPacket* out, uint32_t spin_iters) {
    if (!g_shm || !local_cursor || !out) return false;
    uint64_t pos = *local_cursor;
    for (uint32_t i = 0; i <= spin_iters; ++i) {
        SeqlockSlot& slot = g_shm->slots[pos & (SHM_CAPACITY - 1)];
        uint64_t s1 = slot.seq.load(std::memory_order_acquire);
        uint64_t expected_even = pos * 2 + 2;
        if (s1 >= expected_even && (s1 & 1ULL) == 0) {
            if (s1 > expected_even) {
                pos = (s1 - 2) / 2;
                continue;
            }
            ThoughtPacket val = slot.data;
            std::atomic_thread_fence(std::memory_order_acquire);
            uint64_t s2 = slot.seq.load(std::memory_order_relaxed);
            if (s1 == s2) {
                *out = val;
                *local_cursor = pos + 1;
                return true;
            }
        }
        cpu_relax();
    }
    usleep(200);
    return false;
}

size_t aitl_shm_poll_batch(uint64_t* local_cursor, ThoughtPacket* out_buf, size_t max_count) {
    if (!g_shm || !local_cursor || !out_buf || max_count == 0) return 0;
    size_t read = 0;
    while (read < max_count) {
        uint64_t pos = *local_cursor;
        SeqlockSlot& slot = g_shm->slots[pos & (SHM_CAPACITY - 1)];
        uint64_t s1 = slot.seq.load(std::memory_order_acquire);
        uint64_t expected_even = pos * 2 + 2;
        if (s1 < expected_even || (s1 & 1ULL) != 0) break;
        if (s1 > expected_even) { pos = (s1 - 2) / 2; *local_cursor = pos; continue; }
        ThoughtPacket val = slot.data;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (slot.seq.load(std::memory_order_relaxed) == s1) {
            out_buf[read++] = val;
            *local_cursor = pos + 1;
        }
    }
    return read;
}

uint16_t aitl_shm_mint_shared_concept(const char* label, const float* optional_vec) {
    if (!g_shm || !label || !label[0]) return 0;
    uint64_t h = fnv1a_64(label);
    uint64_t committed_h = h | VOCAB_COMMIT_BIT;
    size_t idx = h & (MAX_DYN_VOCAB - 1);
    for (size_t probe = 0; probe < MAX_DYN_VOCAB; ++probe) {
        size_t slot_idx = (idx + probe) & (MAX_DYN_VOCAB - 1);
        SharedVocabSlot& entry = g_shm->dyn_vocab[slot_idx];
        uint64_t existing = entry.hash.load(std::memory_order_acquire);
        if ((existing & ~VOCAB_COMMIT_BIT) == h) {
            while ((entry.hash.load(std::memory_order_acquire) & VOCAB_COMMIT_BIT) == 0) cpu_relax();
            if (std::strncmp(entry.label, label, 53) == 0) return entry.id;
            continue;
        }
        if (existing == 0) {
            uint64_t expected = 0;
            if (entry.hash.compare_exchange_strong(expected, h, std::memory_order_acq_rel)) {
                uint16_t assigned_id = static_cast<uint16_t>(20000 + slot_idx);
                entry.id = assigned_id;
                std::strncpy(entry.label, label, 53);
                entry.label[53] = 0;
                if (optional_vec && g_con.mat) append_cb(g_con, assigned_id, optional_vec);
                entry.hash.store(committed_h, std::memory_order_release);
                return assigned_id;
            }
            existing = entry.hash.load(std::memory_order_acquire);
            if ((existing & ~VOCAB_COMMIT_BIT) == h) {
                while ((entry.hash.load(std::memory_order_acquire) & VOCAB_COMMIT_BIT) == 0) cpu_relax();
                if (std::strncmp(entry.label, label, 53) == 0) return entry.id;
            }
        }
    }
    return 0;
}

bool aitl_shm_lookup_shared_concept(uint16_t id, char* out_buf54) {
    if (!g_shm || !out_buf54 || id < 20000 || id >= 20000 + MAX_DYN_VOCAB) return false;
    SharedVocabSlot& entry = g_shm->dyn_vocab[id - 20000];
    uint64_t h = entry.hash.load(std::memory_order_acquire);
    if (h == 0) return false;
    while ((entry.hash.load(std::memory_order_acquire) & VOCAB_COMMIT_BIT) == 0) cpu_relax();
    std::memcpy(out_buf54, entry.label, 54);
    return true;
}

void aitl_load_codebooks(
size_t dim,
const uint32_t* d_ids, const float* d_vecs, size_t d_len,
const uint32_t* c_ids, const float* c_vecs, size_t c_len,
const uint32_t* n_ids, const float* n_vecs, size_t n_len
) {
if (dim == 0 || dim > 16384) return;
if (!d_ids || !d_vecs || d_len == 0 || d_len > 4096) return;
if (!c_ids || !c_vecs || c_len == 0 || c_len > 65536) return;
if (!n_ids || !n_vecs || n_len == 0 || n_len > 16384) return;
alloc_cb(g_dom, 4096, dim); alloc_cb(g_con, 65536, dim); alloc_cb(g_nua, 16384, dim);
for (size_t i = 0; i < d_len; ++i) append_cb(g_dom, d_ids[i], d_vecs + i * dim);
for (size_t i = 0; i < c_len; ++i) append_cb(g_con, c_ids[i], c_vecs + i * dim);
for (size_t i = 0; i < n_len; ++i) append_cb(g_nua, n_ids[i], n_vecs + i * dim);
}

bool aitl_save_snapshot(const char* path) {
if (!path || g_dom.dim == 0) return false;
FILE* f = std::fopen(path, "wb");
if (!f) return false;
uint64_t hdr[4] = {g_dom.dim, g_dom.rows, g_con.rows, g_nua.rows};
std::fwrite(hdr, sizeof(uint64_t), 4, f);
for (const auto* cb : {&g_dom, &g_con, &g_nua}) {
std::fwrite(cb->ids, sizeof(uint32_t), cb->rows, f);
std::fwrite(cb->mat, sizeof(float), cb->rows * cb->dim, f);
}
std::fclose(f);
return true;
}

bool aitl_load_snapshot(const char* path) {
if (!path) return false;
FILE* f = std::fopen(path, "rb");
if (!f) return false;
uint64_t hdr[4]{};
if (std::fread(hdr, sizeof(uint64_t), 4, f) != 4) { std::fclose(f); return false; }
size_t dim = hdr[0];
if (dim == 0 || dim > 16384) { std::fclose(f); return false; }
CodebookMatrix* cbs[3] = {&g_dom, &g_con, &g_nua};
size_t caps[3] = {4096, 65536, 16384};
for (int i = 0; i < 3; ++i) {
size_t rows = hdr[i + 1];
if (rows == 0 || rows > caps[i]) { std::fclose(f); return false; }
alloc_cb(*cbs[i], caps[i], dim);
if (!cbs[i]->ids || !cbs[i]->mat) { std::fclose(f); return false; }
cbs[i]->rows = rows;
if (std::fread(cbs[i]->ids, sizeof(uint32_t), rows, f) != rows ||
std::fread(cbs[i]->mat, sizeof(float), rows * dim, f) != rows * dim) {
cbs[i]->rows = 0;
std::fclose(f);
return false;
}
}
std::fclose(f);
return true;
}

void aitl_quantize_batch_sgemm(const float* batch_vecs, size_t B, ThoughtPacket* out_pkts) {
if (!batch_vecs || !out_pkts || B == 0) return;
if (!g_dom.mat || !g_con.mat || !g_nua.mat || g_dom.rows == 0 || g_con.rows == 0 || g_nua.rows == 0 || g_dom.dim == 0) {
std::memset(out_pkts, 0, B * sizeof(ThoughtPacket));
return;
}
const size_t dim = g_dom.dim;
const size_t max_rows = (g_con.rows > g_nua.rows) ? g_con.rows : ((g_dom.rows > g_nua.rows) ? g_dom.rows : g_nua.rows);
const size_t max_floats = (B * dim > B * max_rows) ? (B * dim) : (B * max_rows);
t_scratch.ensure(B, max_floats);

float* res = t_scratch.norm_batch;
float* sc  = t_scratch.scores;
alignas(64) uint8_t valid_stack[1024];
uint8_t* valid = (B <= 1024) ? valid_stack : new uint8_t[B];
std::memcpy(res, batch_vecs, B * dim * sizeof(float));
normalize_batch_rows(res, B, dim, t_scratch.norms, valid);

batch_mat_mul(res, B, dim, g_dom, sc);
for (size_t b = 0; b < B; ++b) {
size_t idx = row_argmax(sc + b * g_dom.rows, g_dom.rows);
t_scratch.dom_ids[b] = static_cast<uint16_t>(g_dom.ids[idx]);
vec_sub(res + b * dim, g_dom.mat + idx * dim, dim);
}
normalize_batch_rows(res, B, dim, t_scratch.norms);

batch_mat_mul(res, B, dim, g_con, sc);
for (size_t b = 0; b < B; ++b) {
size_t idx = row_argmax(sc + b * g_con.rows, g_con.rows);
t_scratch.con_ids[b] = static_cast<uint16_t>(g_con.ids[idx]);
vec_sub(res + b * dim, g_con.mat + idx * dim, dim);
}
normalize_batch_rows(res, B, dim, t_scratch.norms);

batch_mat_mul(res, B, dim, g_nua, sc);
for (size_t b = 0; b < B; ++b) {
size_t idx = row_argmax(sc + b * g_nua.rows, g_nua.rows);
uint8_t state = valid[b] ? 0xF : 0x0;
out_pkts[b] = encode(t_scratch.dom_ids[b], t_scratch.con_ids[b], g_nua.ids[idx], static_cast<uint16_t>(b & 0xFFF), state);
}
if (B > 1024) delete[] valid;
}

void aitl_quantize_and_publish_batch(const float* batch_vecs, size_t B) {
if (!batch_vecs || B == 0 || g_dom.dim == 0) return;
t_scratch.ensure(B, B * g_dom.dim);
aitl_quantize_batch_sgemm(batch_vecs, B, t_scratch.pkts);
aitl_shm_publish_batch(t_scratch.pkts, B);
}

ThoughtPacket aitl_quantize_vector(const float* raw_vec, uint16_t parent_ref, uint8_t exec_state) {
if (!raw_vec) return 0;
ThoughtPacket pkt = 0;
aitl_quantize_batch_sgemm(raw_vec, 1, &pkt);
DecodedThought dt = decode(pkt);
if (dt.exec_state == 0) return 0;
return encode(dt.domain_id, dt.concept_id, dt.nuance_id, parent_ref, exec_state);
}

ThoughtPacket aitl_pack_bytes8(const char* bytes8) {
ThoughtPacket out = 0;
if (bytes8) {
size_t len = strnlen(bytes8, 8);
std::memcpy(&out, bytes8, len);
}
return out;
}

void aitl_decode_raw(ThoughtPacket pkt, uint16_t* d, uint16_t* c, uint32_t* n, uint16_t* p, uint8_t* s) {
if (!d || !c || !n || !p || !s) return;
DecodedThought dt = decode(pkt);
*d = dt.domain_id; *c = dt.concept_id; *n = dt.nuance_id; *p = dt.parent_ref; *s = dt.exec_state;
}

}

