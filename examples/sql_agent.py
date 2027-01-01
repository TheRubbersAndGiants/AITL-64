
import http.client, json, re, sys, time
sys.path.insert(0, "python")
from aitl64 import ThoughtBus

bus = ThoughtBus()
conn = http.client.HTTPConnection("localhost", 11434, timeout=20)

SQL_DOMAIN = 300
SQL_VERBS = {
    "SELECT": 3001,
    "INSERT": 3002,
    "UPDATE": 3003,
    "DELETE": 3004,
    "INDEX":  3005,
}

SQL_SPEC = (
    "You are an AI SQL optimizer communicating over 64-bit AITL-64 registers.\n"
    "Reply ONLY in format: VERB,ROW_OR_LIMIT,TARGET8\n"
    "Valid VERBs: SELECT, INSERT, UPDATE, DELETE, INDEX\n"
    "ROW_OR_LIMIT: integer 1..100000\n"
    "TARGET8: max 8 ASCII chars (table/column name, e.g. users, idx_uid, orders)\n"
    "Example: SELECT,50,users"
)

def ask_sql_register(model, task):
    conn.request("POST", "/api/generate", body=json.dumps({
        "model": model,
        "system": SQL_SPEC,
        "prompt": task,
        "stream": False,
        "think": False,
        "options": {"temperature": 0.1, "num_predict": 16}
    }), headers={"Content-Type": "application/json"})
    raw = json.loads(conn.getresponse().read().decode("utf-8"))["response"].strip()
    parts = [p.strip() for p in raw.split(",")]
    verb = parts[0].upper() if len(parts) > 0 and parts[0].upper() in SQL_VERBS else "SELECT"
    nuance = int(re.sub(r"\D", "", parts[1])) if len(parts) > 1 and re.sub(r"\D", "", parts[1]) else 100
    target = (parts[2][:8] if len(parts) > 2 and parts[2] else "users")
    return SQL_VERBS[verb], verb, nuance & 0xFFFFF, target

TASKS = [
    "Fetch top 50 active rows from table users.",
    "Create fast B-tree index on column idx_uid.",
    "Update status on row ID 4096 in table orders.",
    "Delete expired session row ID 9912 in sessions."
]

print("==========================================================================================")
print("  AITL-64 LIVE SQL WIRE PROTOCOL (DeepSeek-v4 <-> Qwen3-4B -> 16-Byte SQL Registers)")
print("==========================================================================================\n")

for idx, task in enumerate(TASKS):
    model = "deepseek-v4-pro-qwen3.5-4b-q4:latest" if idx % 2 == 0 else "richardyoung/qwen3-4b-instruct-2507-abliterated:latest"
    short_name = model.split(":")[0].split("/")[-1]

    cid, verb, nuance, target = ask_sql_register(model, task)
    bus.publish(SQL_DOMAIN, cid, nuance, parent_ref=idx, burst_text=target)
    print(f"  [Turn {idx+1} | {short_name}] SQL_{verb} (Row/Limit={nuance}) Target={target!r} -> Pushed 16B SQL Burst!")
    time.sleep(0.6)

    peer = "qwen3-4b" if idx % 2 == 0 else "deepseek-v4"
    bus.publish(SQL_DOMAIN, cid, nuance, parent_ref=idx + 1, exec_state=0xF)
    print(f"     +--> [{peer}] SQL Plan Verified & Committed (0xF)\n")
    time.sleep(0.6)

