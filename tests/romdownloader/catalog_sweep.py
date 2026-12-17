# Varre o catalogo PS2 do XBSX2: HEAD em cada URL de download (sem seguir redirect).
# 302 = arquivo existe (X-Linked-Size traz o tamanho); outro status = link quebrado.
# Ritmo ~3 req/s para ficar longe da cota anonima do HF (3000 resolves / 5 min por IP).
import http.client, sys, time, json, csv
from urllib.parse import urlsplit

manifest, out_path = sys.argv[1], sys.argv[2]
rows = []
with open(manifest, encoding="utf-8") as f:
    for line in f:
        if not line.strip() or line.startswith("#"):
            continue
        parts = line.rstrip("\n").split("|")
        if len(parts) >= 4 and parts[3].startswith("http"):
            rows.append((parts[0], parts[3]))

conn = None
host = None
with open(out_path, "w", newline="", encoding="utf-8") as fo:
    w = csv.writer(fo)
    w.writerow(["fileName", "status", "linked_size", "ratelimit", "secs"])
    for i, (name, url) in enumerate(rows):
        u = urlsplit(url)
        for attempt in range(3):
            try:
                if conn is None or host != u.hostname:
                    conn = http.client.HTTPSConnection(u.hostname, timeout=20)
                    host = u.hostname
                t = time.time()
                conn.request("HEAD", u.path + (("?" + u.query) if u.query else ""),
                             headers={"User-Agent": "Mozilla/5.0"})
                r = conn.getresponse(); r.read()
                w.writerow([name, r.status, r.getheader("X-Linked-Size", ""),
                            r.getheader("RateLimit", ""), round(time.time() - t, 2)])
                break
            except Exception as e:
                conn = None
                if attempt == 2:
                    w.writerow([name, "EXC " + type(e).__name__, "", "", ""])
                time.sleep(2)
        fo.flush()
        time.sleep(0.33)
print("done", len(rows))
