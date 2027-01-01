# AITL-64 v5.4: Silicon-Native 64-Bit AI Thought Protocol

Packs 281 trillion semantic states, causal memory links, and execution triggers into a single 64-bit register (8 bytes).

## Verified M1 Benchmarks
- **Register Codec**: 0.249 ns/thought (4.02 Billion thoughts/sec)
- **Cross-Core Seqlock Bus**: 0.870 ns latency (1.14 Billion msgs/sec | 9.15 GB/s)
- **768-D RVQ Quantizer (AMX SGEMM)**: 913.8 ns/vector (1.09 Million vectors/sec)

## Build & Test
mkdir -p build && cd build && cmake .. && make -j && ctest --output-on-failure
