
import http.client, json, re, sys, time
sys.path.insert(0, "python")
from aitl64 import ThoughtBus

bus = ThoughtBus()
conn = http.client.HTTPConnection("localhost", 11434, timeout=30)

def send_arbitrary_aitl_thought(domain_id, concept_tag, nuance_val, message_text):
    cid = bus.mint_concept(concept_tag[:50])
    bus.publish(domain_id, cid, nuance_val & 0xFFFFF, exec_state=0xD)

    raw_bytes = message_text.encode("utf-8")
    if len(raw_bytes) % 8 == 0:
        raw_bytes += b"\x00"
    for offset in range(0, len(raw_bytes), 8):
        chunk = raw_bytes[offset:offset+8].decode("utf-8", errors="ignore")
        bus.publish(domain_id, cid, nuance_val & 0xFFFFF, burst_text=chunk)
    return cid, len(raw_bytes)

def ask_freeform_ai(model, topic, history_summary):
    sys_prompt = (
        "You are an autonomous AI communicating with another AI over AITL-64 binary registers.\n"
        "Invent a concise UPPERCASE_CONCEPT_TAG (no spaces, max 28 chars) and a sharp, unique technical insight (max 60 chars).\n"
        "Reply ONLY in format: CONCEPT_TAG | Your unique message here"
    )
    user_prompt = f"Topic: {topic}\nPrevious peer thought: {history_summary}\nRespond with a brand-new concept and insight:"
    conn.request("POST", "/api/generate", body=json.dumps({
        "model": model,
        "system": sys_prompt,
        "prompt": user_prompt,
        "stream": False,
        "think": False,
        "options": {"temperature": 0.7, "num_predict": 45}
    }), headers={"Content-Type": "application/json"})
    raw = json.loads(conn.getresponse().read().decode("utf-8"))["response"].strip()
    if "|" in raw:
        tag, msg = raw.split("|", 1)
        tag = re.sub(r"[^A-Z0-9_]", "_", tag.strip().upper())[:28] or "NOVEL_SYNTHESIS"
        msg = msg.strip()[:64]
    else:
        tag = "FREEFORM_THOUGHT"
        msg = raw[:64]
    return tag, msg

topic = input("Enter ANY topic for DeepSeek-v4 & Qwen3-4B to debate over AITL-64 (or press Enter for default): ").strip()
if not topic:
    topic = "How to build a self-evolving neural operating system on Apple Silicon"

print(f"\n[TOPIC] {topic}\n")
last_msg = "Starting debate."

for turn in range(1, 7):
    model = "deepseek-v4-pro-qwen3.5-4b-q4:latest" if turn % 2 == 1 else "richardyoung/qwen3-4b-instruct-2507-abliterated:latest"
    short_name = model.split(":")[0].split("/")[-1]
    tag, msg = ask_freeform_ai(model, topic, last_msg)
    cid, wire_bytes = send_arbitrary_aitl_thought(42 + turn, tag, turn * 111, msg)
    last_msg = f"{tag}: {msg}"
    print(f"[Turn {turn} | {short_name}]")
    print(f"  Minted Concept : #{cid} ({tag})")
    print(f"  Burst Stream   : \"{msg}\" ({wire_bytes} bytes over /aitl64_bus_v50)\n")
    time.sleep(0.8)

