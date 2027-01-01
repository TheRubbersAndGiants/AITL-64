
#include "../include/aitl64.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

extern "C" {
bool aitl_shm_init();
void aitl_shm_publish(uint64_t pkt);
void aitl_shm_publish_burst(uint64_t header_pkt, uint64_t payload_pkt);
uint64_t aitl_shm_subscribe();
bool aitl_shm_poll_wait(uint64_t* local_cursor, uint64_t* out, uint32_t spin_iters);
size_t aitl_shm_poll_batch(uint64_t* local_cursor, uint64_t* out_buf, size_t max_count);
uint16_t aitl_shm_mint_shared_concept(const char* label, const float* optional_vec);
bool aitl_shm_lookup_shared_concept(uint16_t id, char* out_buf54);
void aitl_load_codebooks(size_t dim, const uint32_t* d_ids, const float* d_vecs, size_t d_len,
                         const uint32_t* c_ids, const float* c_vecs, size_t c_len,
                         const uint32_t* n_ids, const float* n_vecs, size_t n_len);
void aitl_quantize_and_publish_batch(const float* batch_vecs, size_t B);
}

int main() {
    printf("[TEST 1/4] Initializing Seqlock Shared Memory Bus (/aitl64_bus_v50)...\n");
    assert(aitl_shm_init());

    printf("[TEST 2/4] Verifying Concurrent FNV-1a Shared Concept Deduplication...\n");
    uint16_t id1 = 0, id2 = 0;
    std::thread t1([&]() { id1 = aitl_shm_mint_shared_concept("APPLE_AMX_FUSION_V5", nullptr); });
    std::thread t2([&]() { id2 = aitl_shm_mint_shared_concept("APPLE_AMX_FUSION_V5", nullptr); });
    t1.join(); t2.join();
    assert(id1 != 0 && id1 == id2);
    char label_buf[54]{};
    assert(aitl_shm_lookup_shared_concept(id1, label_buf));
    assert(std::strcmp(label_buf, "APPLE_AMX_FUSION_V5") == 0);
    printf("           -> Passed: Both threads resolved to identical ConceptID #%u (%s)\n", id1, label_buf);

    printf("[TEST 3/4] Verifying Multi-Subscriber Pub/Sub + Atomic 128-Bit Bursts...\n");
    uint64_t sub1 = aitl_shm_subscribe();
    uint64_t sub2 = aitl_shm_subscribe();
    uint64_t hdr = aitl64::encode(12, id1, 512, 0, aitl64::STATE_CHAIN_NEXT);
    uint64_t pay = 0x1122334455667788ULL;
    aitl_shm_publish_burst(hdr, pay);

    uint64_t rx1[2]{}, rx2[2]{};
    assert(aitl_shm_poll_batch(&sub1, rx1, 2) == 2);
    assert(aitl_shm_poll_batch(&sub2, rx2, 2) == 2);
    assert(rx1[0] == hdr && rx1[1] == pay);
    assert(rx2[0] == hdr && rx2[1] == pay);
    printf("           -> Passed: Both subscribers received tear-free 128-bit burst independently!\n");

    printf("[TEST 4/4] Verifying Fused Quantize-and-Publish Pipeline...\n");
    uint32_t d_id = 12, c_id = 8192, n_id = 512;
    float vec[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    aitl_load_codebooks(4, &d_id, vec, 1, &c_id, vec, 1, &n_id, vec, 1);
    uint64_t sub3 = aitl_shm_subscribe();
    float batch[8] = {1,0,0,0, 1,0,0,0};
    aitl_quantize_and_publish_batch(batch, 2);
    uint64_t out_pkts[2]{};
    assert(aitl_shm_poll_batch(&sub3, out_pkts, 2) == 2);
    assert(aitl64::decode(out_pkts[0]).concept_id == 8192);
    printf("           -> Passed: Fused AMX Quantize -> Seqlock Bus verified (0x%016llX)!\n", (unsigned long long)out_pkts[0]);

    printf("\nALL 4 AITL-64 v5.0 HARDWARE & CONCURRENCY TESTS PASSED!\n");
    return 0;
}

