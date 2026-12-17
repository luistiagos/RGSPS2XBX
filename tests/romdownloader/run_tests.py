# Runs the RomDownloader harness against fault_server.py and checks each scenario (AI-assisted).
# Usage: python run_tests.py <path to harness.exe> [work dir]
# Build harness.exe first with build.bat (needs the Release AVX2 common.lib/fmt.lib from the UWP build).
import os, re, socket, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
HARNESS = sys.argv[1]
WORK = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="romdl-")
SIZE = 8 * 1024 * 1024
MSG = "Não foi possível fazer o download, tente novamente mais tarde."
FAILED, COMPLETED = 7, 6  # RomDownloader::DownloadStatus

def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p

port = free_port()
srv = subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "fault_server.py"), str(port), str(SIZE)],
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8")
import atexit
atexit.register(srv.kill)
assert srv.stdout.readline().startswith("READY")
reqs = []
threading.Thread(target=lambda: [reqs.append(l.strip()) for l in srv.stdout], daemon=True).start()

def run(scen, *extra):
    before = len(reqs)
    t = time.time()
    p = subprocess.run([HARNESS, f"http://127.0.0.1:{port}/{scen}/Test%20Game%20(USA).chd",
                        os.path.join(WORK, scen), str(SIZE), *extra],
                       capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=240)
    time.sleep(0.3)
    out = p.stdout
    m = re.search(r"RESULT status=(\d+) bytes_ok=(\d) retries=(\d+) error=(.*?) toast=(.*)", out)
    if not m:
        print(out, p.stderr)
        srv.kill()
        raise SystemExit(f"{scen}: no RESULT line")
    mine = [r for r in reqs[before:] if r.startswith(f"REQ {scen} ")]
    return dict(status=int(m[1]), bytes_ok=m[2] == "1", error=m[4].strip(), toast=m[5].strip(),
                reqs=mine, secs=round(time.time() - t, 1), out=out)

failures = []
def check(name, cond, r):
    print(("PASS " if cond else "FAIL ") + name, f"({r['secs']} s, {len(r['reqs'])} req: {r['reqs']})")
    if not cond:
        print(r["out"]); failures.append(name)

r = run("ok")
check("ok: baixa inteiro", r["status"] == COMPLETED and r["bytes_ok"] and len(r["reqs"]) == 1, r)

r = run("drop")
check("drop: conexao cai no meio, retoma pelo .part e termina",
      r["status"] == COMPLETED and r["bytes_ok"] and len(r["reqs"]) == 2 and "range=bytes=3145728-" in r["reqs"][1], r)

r = run("e503")
check("e503: dois 503 e depois baixa", r["status"] == COMPLETED and r["bytes_ok"] and len(r["reqs"]) == 3, r)

r = run("e404")
check("e404: nao repete, frase unica no erro e no toast",
      r["status"] == FAILED and len(r["reqs"]) == 1 and r["error"] == MSG and r["toast"] == "Test Game: " + MSG, r)

r = run("always503")
check("always503: 5 tentativas sem avanco e desiste com a frase unica",
      r["status"] == FAILED and len(r["reqs"]) == 5 and r["error"] == MSG and r["toast"] == "Test Game: " + MSG, r)

r = run("partfull", "--pre-part-full")
check("partfull: .part completo -> 416 -> apaga e baixa de novo",
      r["status"] == COMPLETED and r["bytes_ok"] and len(r["reqs"]) == 2
      and r["reqs"][0].endswith(f"range=bytes={SIZE}-") and r["reqs"][1].endswith("range=None"), r)

r = run("slow", "--pause-after-ms", "1500", "--pause-ms", "3000")
check("pause: pausar fecha a conexao; retomar pede Range e termina",
      r["status"] == COMPLETED and r["bytes_ok"] and len(r["reqs"]) == 2 and "range=bytes=" in r["reqs"][1]
      and not r["reqs"][1].endswith("range=None"), r)

r = run("huge")
check("huge: sem espaco -> texto de espaco no toast, sem repetir",
      r["status"] == FAILED and len(r["reqs"]) == 1 and r["error"].startswith("Espaço insuficiente")
      and r["toast"] == "Test Game: " + r["error"], r)

srv.terminate()
print("\n%d falha(s)" % len(failures) if failures else "\ntodos os cenarios passaram")
sys.exit(1 if failures else 0)
