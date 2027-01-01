
use aitl64::{decode, ThoughtBus};

fn main() {
let mut bus = ThoughtBus::connect().expect("Failed to connect to /aitl64_bus_v50");
let cid = bus.mint_concept("RUST_CANDLE_M1").expect("Failed to mint concept");
bus.publish_burst(12, cid, 512, 0, "RUST_OK!");

let packets = bus.poll_batch(16);
assert_eq!(packets.len(), 2);

let d = decode(packets[0]);
let label = bus.lookup_concept(d.concept_id).unwrap_or_else(|| "UNKNOWN".into());
let raw_bytes = packets[1].to_le_bytes();
let text = String::from_utf8_lossy(&raw_bytes).trim_end_matches(0 as char).to_string();

println!("=========================================================================");
println!("  AITL-64 NATIVE RUST CRATE VERIFIED ON APPLE SILICON");
println!("=========================================================================");
println!("  Header Register : 0x{:016X} -> Domain={} | Concept=#{} ({}) | State=0x{:X}",
packets[0], d.domain_id, d.concept_id, label, d.exec_state);
println!("  Burst Payload   : 0x{:016X} -> \"{}\"", packets[1], text);
}

