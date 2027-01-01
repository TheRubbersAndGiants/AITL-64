
#pragma once
#include <atomic>
#include <cstdint>
#include <cstddef>

namespace aitl64 {

using ThoughtPacket = uint64_t;

constexpr uint8_t SHIFT_DOMAIN  = 0;
constexpr uint8_t SHIFT_CONCEPT = 12;
constexpr uint8_t SHIFT_NUANCE  = 28;
constexpr uint8_t SHIFT_PARENT  = 48;
constexpr uint8_t SHIFT_STATE   = 60;

constexpr uint64_t MASK_12_BIT  = 0xFFFULL;
constexpr uint64_t MASK_16_BIT  = 0xFFFFULL;
constexpr uint64_t MASK_20_BIT  = 0xFFFFFULL;
constexpr uint64_t MASK_4_BIT   = 0xFULL;

constexpr uint8_t STATE_LEARN_CONCEPT = 0xD;
constexpr uint8_t STATE_CHAIN_NEXT    = 0xE;
constexpr uint8_t STATE_COMMIT_FINAL  = 0xF;

struct DecodedThought {
    uint16_t domain_id;
    uint16_t concept_id;
    uint32_t nuance_id;
    uint16_t parent_ref;
    uint8_t  exec_state;
};

[[nodiscard]] __attribute__((always_inline)) inline constexpr ThoughtPacket encode(
    uint16_t domain_id, uint16_t concept_id, uint32_t nuance_id, uint16_t parent_ref, uint8_t exec_state
) noexcept {
    return (static_cast<uint64_t>(domain_id  & MASK_12_BIT) << SHIFT_DOMAIN)  |
           (static_cast<uint64_t>(concept_id & MASK_16_BIT) << SHIFT_CONCEPT) |
           (static_cast<uint64_t>(nuance_id  & MASK_20_BIT) << SHIFT_NUANCE)  |
           (static_cast<uint64_t>(parent_ref & MASK_12_BIT) << SHIFT_PARENT)  |
           (static_cast<uint64_t>(exec_state & MASK_4_BIT)  << SHIFT_STATE);
}

[[nodiscard]] __attribute__((always_inline)) inline constexpr DecodedThought decode(ThoughtPacket pkt) noexcept {
    return DecodedThought{
        .domain_id  = static_cast<uint16_t>((pkt >> SHIFT_DOMAIN)  & MASK_12_BIT),
        .concept_id = static_cast<uint16_t>((pkt >> SHIFT_CONCEPT) & MASK_16_BIT),
        .nuance_id  = static_cast<uint32_t>((pkt >> SHIFT_NUANCE)  & MASK_20_BIT),
        .parent_ref = static_cast<uint16_t>((pkt >> SHIFT_PARENT)  & MASK_12_BIT),
        .exec_state = static_cast<uint8_t> ((pkt >> SHIFT_STATE)   & MASK_4_BIT)
    };
}

constexpr size_t SHM_CAPACITY  = 65536;
constexpr size_t MAX_DYN_VOCAB = 4096;

// Seqlock-Protected Broadcast Slot: Odd seq = write in-flight, Even seq = committed
struct alignas(128) SeqlockSlot {
    std::atomic<uint64_t> seq;
    ThoughtPacket         data;
};

struct alignas(64) SharedVocabSlot {
    std::atomic<uint64_t> hash;
    uint16_t              id;
    char                  label[54];
};

struct alignas(128) SharedBroadcastBusV5 {
    alignas(128) std::atomic<uint64_t> magic{0x4149544C36345636ULL}; // "AITL64V6"
    alignas(128) std::atomic<uint64_t> write_cursor{0};
    alignas(128) SharedVocabSlot       dyn_vocab[MAX_DYN_VOCAB];
    alignas(128) SeqlockSlot           slots[SHM_CAPACITY];
};

} // namespace aitl64

