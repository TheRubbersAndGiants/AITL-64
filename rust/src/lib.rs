
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_float};

pub const STATE_LEARN_CONCEPT: u8 = 0xD;
pub const STATE_CHAIN_NEXT: u8    = 0xE;
pub const STATE_COMMIT_FINAL: u8  = 0xF;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DecodedThought {
    pub domain_id: u16,
    pub concept_id: u16,
    pub nuance_id: u32,
    pub parent_ref: u16,
    pub exec_state: u8,
}

extern "C" {
    fn aitl_shm_init() -> bool;
    fn aitl_shm_publish(pkt: u64);
    fn aitl_shm_publish_burst(header_pkt: u64, payload_pkt: u64);
    fn aitl_shm_subscribe() -> u64;
    fn aitl_shm_poll_batch(local_cursor: *mut u64, out_buf: *mut u64, max_count: usize) -> usize;
    fn aitl_shm_mint_shared_concept(label: *const c_char, optional_vec: *const c_float) -> u16;
    fn aitl_shm_lookup_shared_concept(id: u16, out_buf54: *mut c_char) -> bool;
    fn aitl_pack_bytes8(bytes8: *const c_char) -> u64;
}

#[inline(always)]
pub const fn encode(domain_id: u16, concept_id: u16, nuance_id: u32, parent_ref: u16, exec_state: u8) -> u64 {
    ((domain_id as u64 & 0xFFF) << 0)
        | ((concept_id as u64 & 0xFFFF) << 12)
        | ((nuance_id as u64 & 0xFFFFF) << 28)
        | ((parent_ref as u64 & 0xFFF) << 48)
        | ((exec_state as u64 & 0xF) << 60)
}

#[inline(always)]
pub const fn decode(pkt: u64) -> DecodedThought {
    DecodedThought {
        domain_id: ((pkt >> 0) & 0xFFF) as u16,
        concept_id: ((pkt >> 12) & 0xFFFF) as u16,
        nuance_id: ((pkt >> 28) & 0xFFFFF) as u32,
        parent_ref: ((pkt >> 48) & 0xFFF) as u16,
        exec_state: ((pkt >> 60) & 0xF) as u8,
    }
}

pub struct ThoughtBus {
    cursor: u64,
}

impl ThoughtBus {
    pub fn connect() -> Result<Self, &'static str> {
unsafe {
if !aitl_shm_init() {
return Err("Failed to initialize POSIX Shared Memory Bus (/aitl64_bus_v50)");
}
Ok(Self {
cursor: aitl_shm_subscribe(),
})
}
}

#[inline]
pub fn publish(&self, domain_id: u16, concept_id: u16, nuance_id: u32, parent_ref: u16, exec_state: u8) {
let pkt = encode(domain_id, concept_id, nuance_id, parent_ref, exec_state);
unsafe { aitl_shm_publish(pkt) };
}

#[inline]
pub fn publish_burst(&self, domain_id: u16, concept_id: u16, nuance_id: u32, parent_ref: u16, inline_text: &str) {
let hdr = encode(domain_id, concept_id, nuance_id, parent_ref, STATE_CHAIN_NEXT);
let c_str = CString::new(inline_text).unwrap_or_default();
unsafe {
let pay = aitl_pack_bytes8(c_str.as_ptr());
aitl_shm_publish_burst(hdr, pay);
}
}

pub fn poll_batch(&mut self, max_count: usize) -> Vec<u64> {
let mut buf = vec![0u64; max_count];
let count = unsafe { aitl_shm_poll_batch(&mut self.cursor, buf.as_mut_ptr(), max_count) };
buf.truncate(count);
buf
}

pub fn mint_concept(&self, label: &str) -> Option<u16> {
let c_str = CString::new(label).ok()?;
let id = unsafe { aitl_shm_mint_shared_concept(c_str.as_ptr(), std::ptr::null()) };
if id == 0 { None } else { Some(id) }
}

pub fn lookup_concept(&self, id: u16) -> Option<String> {
let mut buf = [0 as c_char; 54];
let ok = unsafe { aitl_shm_lookup_shared_concept(id, buf.as_mut_ptr()) };
if ok {
let s = unsafe { CStr::from_ptr(buf.as_ptr()) };
Some(s.to_string_lossy().into_owned())
} else {
None
}
}
}

