"""Stand-in for Ollama, used only to test the ai module's plumbing (HTTP, requests, parsing,
caching, replay, ai_defaults). It returns canned answers in the documented shapes; it
is not a model, and it never talks to a real Ollama.

    mock_ollama.py PORT [CONFIDENCE] [--chunked] [--slow S] [--fail-first PATH:N]
                   [--misfit-first N] [--tool-misfit N] [--tool-unknown N]
                   [--required-only] [--raw FILE]
                   [--close]

A /api/chat request with "tools" is answered as a model that uses them: when the last
message is the user's, it calls every offered tool once, in order, with canned arguments
(and thinking text); when results follow, it answers in one line that repeats them.

A /api/chat request with "stream": true gets the same reply as with false, as Ollama streams
it: one JSON object per line, each in a chunk of its own, the thinking and the content a word
at a time, each tool call on a line, and a last line with "done": true and the counts. When
the user's text holds "[stream error]", an error line comes after the second word; when it is
"[stream long]", the reply is one word of 1500 bytes, one of 200 as thinking, and 17 tool calls,
all sent in one write, so that the client allocates the same each time (tests/oom/oom_ai.c).

Every request is written to stderr, one line each:
    mock: PATH JSON        a model call (/api/chat, /v1/systemone, /api/embed)
    get: PATH              a GET (/api/version, /api/tags)
    fail: PATH             a model call answered with the injected HTTP 500
    conn:                  a client connected
Connections stay open for further requests; with --close every reply says "Connection:
close" and ends its connection.
With --raw, FILE gets one line "PATH BODY" per model call, the body's bytes as received.
"""
import argparse, hashlib, io, json, math, re, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import socketserver

ap = argparse.ArgumentParser()
ap.add_argument("port", type=int)
ap.add_argument("conf", type=float, nargs="?", default=0.93)
ap.add_argument("--chunked", action="store_true", help="send bodies chunked")
ap.add_argument("--slow", type=float, default=0, help="seconds before each model reply")
ap.add_argument("--gen", type=float, default=0.2, help="seconds a /api/chat reply takes (generation)")
ap.add_argument("--fail-first", default="", help="PATH:N, first N calls to PATH get 500")
ap.add_argument("--misfit-first", type=int, default=0,
                help="the first N /api/chat replies to a schema do not fit: every list "
                     "is empty, whatever minItems says, and every string with a "
                     "maxLength is one character longer")
ap.add_argument("--tool-misfit", type=int, default=0,
                help="the first N replies that call tools give every call empty arguments {}")
ap.add_argument("--tool-unknown", type=int, default=0,
                help="the first N replies that call tools name a tool that was not offered")
ap.add_argument("--required-only", action="store_true",
                help="leave out every member that a schema does not list as required")
ap.add_argument("--close", action="store_true", help="close the connection after every reply")
ap.add_argument("--raw", default="", help="file for the bodies as received")
args = ap.parse_args()

CLOUD_HOST = "https://ollama.com:443"
TAGS = [
    {"name": "inkling-2-mini:latest", "model": "inkling-2-mini:latest", "digest": "sha256:aaa",
     "size": 3300000000},
    {"name": "autotrust-jev:latest", "model": "autotrust-jev:latest", "digest": "sha256:bbb",
     "size": 900000000},
    {"name": "embeddinggemma-2:latest", "model": "embeddinggemma-2:latest",
     "digest": "sha256:ccc", "size": 620000000},
    {"name": "other-model:latest", "model": "other-model:latest", "digest": "sha256:ddd",
     "size": 5000000000},
    {"name": "alt-llm:latest", "model": "alt-llm:latest", "digest": "sha256:a11",
     "size": 1000000000},
    {"name": "alt-decider:latest", "model": "alt-decider:latest", "digest": "sha256:a22",
     "size": 1000000000},
    {"name": "alt-embedder:latest", "model": "alt-embedder:latest", "digest": "sha256:a33",
     "size": 1000000000},
    {"name": "gpt-oss:120b-cloud", "model": "gpt-oss:120b-cloud", "digest": "sha256:eee",
     "size": 384, "remote_model": "gpt-oss:120b", "remote_host": CLOUD_HOST},
]
lock = threading.Lock()
fail_path, _, fail_n = args.fail_first.partition(":")
fails = {"left": int(fail_n or 0)}
fills = {"n": 0}
misfits = {"left": args.misfit_first}
toolmis = {"left": args.tool_misfit}
toolunk = {"left": args.tool_unknown}


def norm(m):
    return m if ":" in m.rsplit("/", 1)[-1] else m + ":latest"


def log(line):
    sys.stderr.write(line + "\n")
    sys.stderr.flush()


def fake(schema, n, empty=False):
    """A canned object for a schema. A list gets two entries, or as many as minItems and
    maxItems allow (strings are numbered from 1); a string is cut to its maxLength. With
    empty (a reply that does not fit), every list has none and a string with a maxLength
    is "é" repeated maxLength + 1 times, like a model that repeats one character."""
    def text(t, p):
        if "maxLength" not in p:
            return t
        return "\u00e9" * (p["maxLength"] + 1) if empty else t[:p["maxLength"]]

    def value(k, p):
        if p["type"] == "array":
            it = p["items"]
            m = 0 if empty else min(max(2, p.get("minItems", 0)), p.get("maxItems", 2 ** 31))
            if it["type"] == "object":
                return [fake(it, n, empty) for _ in range(m)]
            if it["type"] == "string":
                return [text(f"mock {k} {i + 1}", it) for i in range(m)]
            return [value(k, it) for _ in range(m)]
        if p["type"] == "string":
            return text(f"mock {k}", p)
        return {"number": 0.5 if n == 1 else 0.1, "integer": 1, "boolean": True}[p["type"]]
    return {k: value(k, p) for k, p in schema.get("properties", {}).items()
            if not args.required_only or k in schema.get("required", [])}


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    wbufsize = -1                       # headers and body leave in one write, and at once:
    disable_nagle_algorithm = True      # a delayed ACK would cost 40 ms on an open connection

    def setup(self):
        super().setup()
        log("conn:")

    def log_message(self, *a):
        pass

    def reply(self, obj, status=200):
        b = json.dumps(obj).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        if args.close:
            self.send_header("Connection", "close")     # also ends the connection
        if args.chunked:
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            step = max(7, len(b) // 5)      # several chunks, odd sizes
            for i in range(0, len(b), step):
                part = b[i:i + step]
                self.wfile.write(b"%x;ext=1\r\n%s\r\n" % (len(part), part))
                self.wfile.flush()
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)
        self.wfile.flush()

    def stream(self, obj, error):
        """obj, a whole /api/chat reply, as the lines of a streamed one."""
        self.send_response(200)
        self.send_header("Content-Type", "application/x-ndjson")
        if args.close:
            self.send_header("Connection", "close")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()

        def line(o):
            b = json.dumps(o, ensure_ascii=False).encode() + b"\n"
            self.wfile.write(b"%x\r\n%s\r\n" % (len(b), b))
            self.wfile.flush()

        def part(**m):
            line({"model": obj["model"], "message": {"role": "assistant", "content": "", **m}, "done": False})
        message = obj["message"]
        for w in re.findall(r"\S*\s*", message.get("thinking", "")):
            if w:
                part(thinking=w)
        for i, w in enumerate(w for w in re.findall(r"\S*\s*", message["content"]) if w):
            if error and i == 2:
                line({"error": "mock stream failure"})
                break
            part(content=w)
        else:
            for c in message.get("tool_calls", []):
                part(tool_calls=[c])
            line({**obj, "message": {"role": "assistant", "content": ""}})
        self.wfile.write(b"0\r\n\r\n")
        self.wfile.flush()

    def do_GET(self):
        log(f"get: {self.path}")
        if self.path == "/api/version":
            self.reply({"version": "0.40.17-mock"})
        elif self.path == "/api/tags":
            self.reply({"models": TAGS})
        else:
            self.reply({"error": "not found"}, 404)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(n)
        req = json.loads(body or b"{}")
        model = norm(req.get("model", ""))
        if model not in {t["name"] for t in TAGS}:
            return self.reply({"error": f"model '{req.get('model')}' not found"}, 404)
        with lock:
            if fail_path == self.path and fails["left"] > 0:
                fails["left"] -= 1
                log(f"fail: {self.path}")
                return self.reply({"error": "mock transient failure"}, 500)
        log(f"mock: {self.path} {json.dumps(req)}")
        if args.raw:
            with lock, open(args.raw, "ab") as f:
                f.write(self.path.encode() + b" " + body + b"\n")
        if args.slow:
            time.sleep(args.slow)
        if self.path == "/api/embed":
            texts = req["input"] if isinstance(req["input"], list) else [req["input"]]

            def vec(t):  # same first word, same vector
                h = hashlib.sha256(t.lower().split()[0].encode()).digest()
                v = [b - 128 for b in h[:8]]
                n = math.sqrt(sum(x * x for x in v))
                return [x / n for x in v]
            self.reply({"model": req["model"], "embeddings": [vec(t) for t in texts],
                        "prompt_eval_count": 5 * len(texts)})
        elif self.path == "/api/chat":
            time.sleep(args.gen)  # stand-in for generation time
            fmt = req.get("format")
            tools = req.get("tools")
            msgs = req["messages"]
            if tools and msgs[-1]["role"] == "user":
                # the model calls every offered tool once, in order, with canned arguments
                with lock:
                    misfit = toolmis["left"] > 0
                    toolmis["left"] -= misfit
                    unknown = toolunk["left"] > 0
                    toolunk["left"] -= unknown
                calls = []
                for i, t in enumerate(tools):
                    f = t["function"]
                    name = "no_such_tool" if unknown and i == 0 else f["name"]
                    cargs = {} if misfit else fake(f["parameters"], 1)
                    calls.append({"type": "function",
                                  "function": {"name": name, "arguments": cargs, "index": i}})
                message = {"role": "assistant", "content": "",
                           "thinking": f"Mock thinking: calling {len(calls)} tools",
                           "tool_calls": calls}
            elif tools:
                # the results that follow the last assistant message, answered in one line
                res = []
                for m in reversed(msgs):
                    if m["role"] != "tool":
                        break
                    res.insert(0, f'{m["tool_name"]}={m["content"]}')
                message = {"role": "assistant", "content": "Mock answer from tools: " + "; ".join(res)}
            else:
                if isinstance(fmt, dict):
                    with lock:
                        fills["n"] += 1
                        k = fills["n"]
                        misfit = misfits["left"] > 0
                        misfits["left"] -= misfit
                    content = json.dumps(fake(fmt, k, misfit))
                else:
                    content = "Mock reply to: " + msgs[-1]["content"]
                message = {"role": "assistant", "content": content}
                if msgs[-1]["content"] == "[stream long]":
                    message = {"role": "assistant", "content": "x" * 1500, "thinking": "y" * 200,
                               "tool_calls": [{"function": {"name": "f", "arguments": {}}}] * 17}
            whole = {"model": req["model"], "message": message,
                     "done": True, "prompt_eval_count": 40, "eval_count": 12,
                     "total_duration": 5043500667}
            if req.get("stream") and msgs[-1]["content"] == "[stream long]":
                out, self.wfile = self.wfile, io.BytesIO()
                self.stream(whole, False)
                out.write(self.wfile.getvalue())
                self.wfile = out
            elif req.get("stream"):
                self.stream(whole, "[stream error]" in msgs[-1]["content"])
            else:
                self.reply(whole)
        elif self.path == "/v1/systemone":
            state = json.dumps(req["state"]).lower()
            ans = {}
            for name, q in req["questions"].items():
                if q["type"] == "choice":
                    opts = list(q["criteria"])
                    pick = ("bug" if "crash" in state and "bug" in opts else
                            "billing" if "refund" in state and "billing" in opts else opts[0])
                    rest = (1 - args.conf) / (len(opts) - 1)
                    ans[name] = {"type": "choice", "choice": pick, "confidence": args.conf,
                                 "probabilities": {o: (args.conf if o == pick else rest)
                                                   for o in opts}}
                elif q["type"] == "noul":
                    ans[name] = {"type": "noul", "noul": 0.9 if "refund" in state else 0.05}
                else:
                    # Shapes as returned by autotrust-jev: exactly 6 levels; score is the
                    # probability-weighted position 0..5; legend maps position -> label.
                    crit = list(q["criteria"])
                    if len(crit) != 6:
                        self.reply({"error": f'question "{name}": score criteria must '
                                             'contain exactly 6 levels'}, 400)
                        return
                    ans[name] = {"type": "score", "score": 1.6, "confidence": 0.7,
                                 "legend": {str(i): c for i, c in enumerate(crit)},
                                 "probabilities": {str(i): 1 / 6 for i in range(6)}}
            self.reply({"model": req["model"], "answers": ans,
                        "usage": {"input_tokens": 150, "output_tokens": 1}})
        else:
            self.reply({"error": "unknown endpoint"}, 404)




class Server(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 128  # Go's net/http has a deep backlog too

    def server_bind(self):
        # HTTPServer's own looks up the name of the host here, which nothing needs: 35 s on GitHub's macOS
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


Server(("127.0.0.1", args.port), H).serve_forever()
