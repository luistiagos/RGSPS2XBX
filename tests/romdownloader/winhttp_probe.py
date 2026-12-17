# Sonda WinHTTP que reproduz RomDownloader::PerformStreamingDownload (XBSX2 2.0.9.1).
# Mesmo UA, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, timeouts 15/15/20/20 s, redirect ALWAYS,
# header Range, leitura em blocos de 128 KB. Os bytes sao descartados (nada vai a disco).
import ctypes, ctypes.wintypes as W, sys, time, json, argparse
from urllib.parse import urlsplit

wh = ctypes.WinDLL("winhttp", use_last_error=True)
HINTERNET = ctypes.c_void_p
wh.WinHttpOpen.restype = HINTERNET
wh.WinHttpOpen.argtypes = [W.LPCWSTR, W.DWORD, W.LPCWSTR, W.LPCWSTR, W.DWORD]
wh.WinHttpConnect.restype = HINTERNET
wh.WinHttpConnect.argtypes = [HINTERNET, W.LPCWSTR, W.WORD, W.DWORD]
wh.WinHttpOpenRequest.restype = HINTERNET
wh.WinHttpOpenRequest.argtypes = [HINTERNET, W.LPCWSTR, W.LPCWSTR, W.LPCWSTR, W.LPCWSTR, ctypes.c_void_p, W.DWORD]
wh.WinHttpSetTimeouts.argtypes = [HINTERNET, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int]
wh.WinHttpSetOption.argtypes = [HINTERNET, W.DWORD, ctypes.c_void_p, W.DWORD]
wh.WinHttpAddRequestHeaders.argtypes = [HINTERNET, W.LPCWSTR, W.DWORD, W.DWORD]
wh.WinHttpSendRequest.argtypes = [HINTERNET, W.LPCWSTR, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, ctypes.c_size_t]
wh.WinHttpReceiveResponse.argtypes = [HINTERNET, ctypes.c_void_p]
wh.WinHttpQueryHeaders.argtypes = [HINTERNET, W.DWORD, W.LPCWSTR, ctypes.c_void_p, ctypes.POINTER(W.DWORD), ctypes.POINTER(W.DWORD)]
wh.WinHttpQueryOption.argtypes = [HINTERNET, W.DWORD, ctypes.c_void_p, ctypes.POINTER(W.DWORD)]
wh.WinHttpReadData.argtypes = [HINTERNET, ctypes.c_void_p, W.DWORD, ctypes.POINTER(W.DWORD)]
wh.WinHttpCloseHandle.argtypes = [HINTERNET]

UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36"
ERRS = {12002: "TIMEOUT", 12007: "NAME_NOT_RESOLVED", 12029: "CANNOT_CONNECT", 12030: "CONNECTION_ERROR",
        12152: "INVALID_SERVER_RESPONSE", 12175: "SECURE_FAILURE", 12017: "OPERATION_CANCELLED"}

def err(code):
    return f"{code} {ERRS.get(code, '')}".strip()

def log(**kw):
    kw["t"] = round(time.time() - T0, 2)
    print(json.dumps(kw, ensure_ascii=False), flush=True)

def raw_headers(h):
    size = W.DWORD(0)
    wh.WinHttpQueryHeaders(h, 22, None, None, ctypes.byref(size), None)
    buf = ctypes.create_unicode_buffer(size.value // 2 + 1)
    if wh.WinHttpQueryHeaders(h, 22, None, buf, ctypes.byref(size), None):
        return buf.value
    return ""

def final_url(h):
    size = W.DWORD(0)
    wh.WinHttpQueryOption(h, 34, None, ctypes.byref(size))
    buf = ctypes.create_unicode_buffer(size.value // 2 + 1)
    if wh.WinHttpQueryOption(h, 34, buf, ctypes.byref(size)):
        return buf.value
    return ""

def open_request(url, range_from=None, follow=True):
    s = wh.WinHttpOpen(UA, 4, None, None, 0)  # WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
    if not s:
        log(stage="WinHttpOpen", error=err(ctypes.get_last_error()))
        return None, None, None, None
    wh.WinHttpSetTimeouts(s, 15000, 15000, 20000, 20000)
    u = urlsplit(url)
    port = u.port or (443 if u.scheme == "https" else 80)
    c = wh.WinHttpConnect(s, u.hostname, port, 0)
    path = u.path + (("?" + u.query) if u.query else "")
    r = wh.WinHttpOpenRequest(c, "GET", path, None, None, None, 0x00800000 if u.scheme == "https" else 0)
    pol = W.DWORD(2 if follow else 0)  # REDIRECT_POLICY_ALWAYS / NEVER
    wh.WinHttpSetOption(r, 88, ctypes.byref(pol), 4)
    if range_from:
        hdr = f"Range: bytes={range_from}-"
        wh.WinHttpAddRequestHeaders(r, hdr, len(hdr), 0x20000000 | 0x80000000)
    t = time.time()
    if not wh.WinHttpSendRequest(r, None, 0, None, 0, 0, 0) or not wh.WinHttpReceiveResponse(r, None):
        log(stage="Send/ReceiveResponse", error=err(ctypes.get_last_error()), secs=round(time.time() - t, 2))
        for hh in (r, c, s):
            wh.WinHttpCloseHandle(hh)
        return None, None, None, None
    code = W.DWORD(0); sz = W.DWORD(4)
    wh.WinHttpQueryHeaders(r, 19 | 0x20000000, None, ctypes.byref(code), ctypes.byref(sz), None)
    log(stage="response", status=code.value, ttfb_s=round(time.time() - t, 2), final_url=final_url(r)[:120])
    return s, c, r, code.value

def close(*hs):
    for h in hs:
        if h:
            wh.WinHttpCloseHandle(h)

def read_loop(r, max_bytes=None, pause_after=None, pause_secs=0, report_every=64 << 20):
    buf = ctypes.create_string_buffer(128 * 1024)
    got = 0; paused = False; max_gap = 0.0; last = time.time(); next_rep = report_every
    while True:
        if pause_after is not None and not paused and got >= pause_after:
            log(stage="pause", bytes=got, secs=pause_secs)
            time.sleep(pause_secs); paused = True; last = time.time()
        n = W.DWORD(0)
        ok = wh.WinHttpReadData(r, buf, 128 * 1024, ctypes.byref(n))
        now = time.time()
        if not ok:
            log(stage="ReadData", error=err(ctypes.get_last_error()), bytes=got, gap_s=round(now - last, 2), max_gap_s=round(max_gap, 2))
            return got, False
        if n.value == 0:
            log(stage="eof", bytes=got, max_gap_s=round(max_gap, 2))
            return got, True
        max_gap = max(max_gap, now - last); last = now
        got += n.value
        if got >= next_rep:
            log(stage="progress", mb=got >> 20, max_gap_s=round(max_gap, 2)); next_rep += report_every
        if max_bytes and got >= max_bytes:
            log(stage="stop", bytes=got, max_gap_s=round(max_gap, 2))
            return got, True

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["headers", "read", "pause"])
    ap.add_argument("url")
    ap.add_argument("--range", type=int, default=None)
    ap.add_argument("--max-mb", type=int, default=None)
    ap.add_argument("--pause-after-mb", type=int, default=4)
    ap.add_argument("--pause-secs", type=int, default=90)
    a = ap.parse_args()
    T0 = time.time()
    if a.mode == "headers":
        s, c, r, code = open_request(a.url, a.range, follow=False)
        if r:
            print(raw_headers(r)); close(r, c, s)
        sys.exit(0)
    res = open_request(a.url, a.range)
    if res[0] is None:
        sys.exit(1)
    s, c, r, code = res
    print(raw_headers(r).split("\r\n\r\n")[0][:1500], flush=True)
    if code not in (200, 206):
        close(r, c, s); sys.exit(2)
    if a.mode == "read":
        read_loop(r, max_bytes=(a.max_mb << 20) if a.max_mb else None)
    else:
        read_loop(r, max_bytes=(a.max_mb << 20) if a.max_mb else None,
                  pause_after=a.pause_after_mb << 20, pause_secs=a.pause_secs)
    close(r, c, s)
