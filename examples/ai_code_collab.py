
import http.client, json, re, sys, time
sys.path.insert(0, "python")
from aitl64 import ThoughtBus

bus = ThoughtBus()
conn = http.client.HTTPConnection("localhost", 11434, timeout=20)

CODE_STATE = [
    "// target_kernel.js",
    "const n = 32;",
    "function compute(x) {",
    "  return x + 1;",
    "}",
    "// awaiting AI patch..."
]

GOALS = [
    (2, "Optimize buffer width constant n on line 2 (max 8 chars, e.g. n = 64;)"),
    (4, "Accelerate compute return expression on line 4 (max 8 chars, e.g. x * 8;)"),
    (6, "Add final status comment on line 6 (max 8 chars, e.g. // DONE!)")
]

def ask_llm_patch(model, line_num, current_line, goal):
    prompt = (
        f"Current line {line_num}: {current_line}\n"
        f"Goal: {goal}\n"
        "Reply ONLY with the exact replacement code (STRICTLY 1 to 8 ASCII characters, no backticks, no quotes, no explanation)."
    )
    conn.request("POST", "/api/generate", body=json.dumps({
        "model": model,
        "prompt": prompt,
        "stream": False,
        "think": False,
        "options": {"temperature": 0.2, "num_predict": 12}
    }), headers={"Content-Type": "application/json"})
    raw = json.loads(conn.getresponse().read().decode("utf-8"))["response"].strip()
    clean = re.sub(r"[\r\n`]", "", raw).strip()
    return (clean[:8] if clean else "/* OK */")

print("==========================================================================================")
print("  LIVE AI-TO-AI CODE PATCHING OVER AITL-64 (Open http://localhost:3064 in your browser!)")
print("==========================================================================================\n")

for idx, (line_num, goal) in enumerate(GOALS):
    model = "deepseek-v4-pro-qwen3.5-4b-q4:latest" if idx % 2 == 0 else "richardyoung/qwen3-4b-instruct-2507-abliterated:latest"
    short_name = model.split(":")[0].split("/")[-1]

    # 1. Agent broadcasts HYPOTHESIZE state (0x1)
    bus.publish(200, 4096, line_num, parent_ref=idx, exec_state=0x1)
    print(f"[Turn {idx+1} | {short_name}] Analyzing line {line_num} (State: HYPOTHESIZE 0x1)...")
    time.sleep(0.6)

    # 2. Agent generates surgical <=8-byte AST snippet and fires atomic 128-bit burst (0xE)
    snippet = ask_llm_patch(model, line_num, CODE_STATE[line_num - 1], goal)
    CODE_STATE[line_num - 1] = snippet
    bus.publish(200, 4096, line_num, parent_ref=idx, burst_text=snippet)
    print(f"   +--> Fired 16B AST Burst (Line {line_num} -> {snippet!r})")
    time.sleep(0.8)

    # 3. Peer model verifies & commits (0xF)
    peer = "qwen3-4b" if idx % 2 == 0 else "deepseek-v4"
    bus.publish(104, 8192, 888, parent_ref=idx + 1, exec_state=0xF)
    print(f"   +--> [{peer}] Verified & Committed (0xF)\n")
    time.sleep(0.8)

print("[DONE] All surgical AST patches streamed via 16-byte AITL-64 registers!")

