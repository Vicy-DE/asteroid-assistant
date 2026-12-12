#!/usr/bin/env python3
# Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
# SPDX-License-Identifier: GPL-3.0-only
"""Mock provider for testing Ask without real accounts.

Serves, on one port:
  - the Claude Messages API (POST .../v1/messages, streaming),
  - the OpenAI Responses API (POST .../v1/responses) and /v1/models,
  - an OpenAI-compatible /v1/audio/transcriptions endpoint,
  - a Sign in with ChatGPT authorization server under /auth
    (authorize page, token endpoint with refresh rotation, JWKS, revoke).

The first path segment after /s/ picks a scenario, so the watch's config
selects it through its base URLs, for example
  anthropic base_url = http://127.0.0.1:18080/s/slow
  stt base_url       = http://127.0.0.1:18080/s/ok/v1
Scenarios: ok slow refusal maxtokens fallback overloaded ratelimit auth
notfound server break stall html errorevent usagelimit; for speech to text
also empty, hallucination and sttslow.

Every request is checked against the rules the app must follow (headers,
forbidden fields, ...) and logged as one JSON line to stdout.
"""

import argparse
import base64
import hashlib
import json
import os
import secrets
import struct
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

KEY = rsa.generate_private_key(public_exponent=65537, key_size=2048)
KID = "mock-1"
STATE = {"codes": {}, "refresh": {}, "access": set(), "uploads": 0}
LOCK = threading.Lock()
ARGS = None


def b64url(data):
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def jwks():
    nums = KEY.public_key().public_numbers()
    n = nums.n.to_bytes((nums.n.bit_length() + 7) // 8, "big")
    e = nums.e.to_bytes((nums.e.bit_length() + 7) // 8, "big")
    return {"keys": [{"kty": "RSA", "kid": KID, "alg": "RS256", "use": "sig", "n": b64url(n), "e": b64url(e)}]}


def sign_jwt(claims):
    header = {"alg": "RS256", "typ": "JWT", "kid": KID}
    signing_input = (b64url(json.dumps(header).encode()) + "." + b64url(json.dumps(claims).encode())).encode()
    sig = KEY.sign(signing_input, padding.PKCS1v15(), hashes.SHA256())
    return signing_input.decode() + "." + b64url(sig)


def log(**entry):
    entry["t"] = time.strftime("%H:%M:%S")
    print(json.dumps(entry, ensure_ascii=False), flush=True)


def last_user_text(body, kind):
    try:
        if kind == "anthropic":
            msg = body["messages"][-1]["content"]
            return msg if isinstance(msg, str) else " ".join(b.get("text", "") for b in msg)
        item = body["input"][-1]
        content = item.get("content")
        if isinstance(content, str):
            return content
        return " ".join(p.get("text", "") for p in content)
    except (KeyError, IndexError, TypeError):
        return ""


def answer_text(question, turns):
    q = question.split("\n", 1)[-1].strip()
    return (f"Mock-Antwort auf „{q}“ (Runde {turns}). Der Feldberg ist mit 1493 m der höchste "
            "Berg im Schwarzwald. Diese Antwort kommt vom Testserver auf dem PC und wird Stück für "
            "Stück gestreamt, damit man das Scrollen sieht.")


def chunks_of(text, n=3):
    words = text.split(" ")
    for i in range(0, len(words), n):
        yield " ".join(words[i:i + n]) + (" " if i + n < len(words) else "")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "MockProvider/1.0"

    def log_message(self, fmt, *args):
        pass

    # ------------------------------------------------------------ helpers
    def scenario(self):
        parts = self.path.split("/")
        if len(parts) > 2 and parts[1] == "s":
            return parts[2], "/" + "/".join(parts[3:])
        return "ok", self.path

    def body(self):
        n = int(self.headers.get("content-length") or 0)
        return self.rfile.read(n) if n else b""

    def send_json(self, status, obj, headers=None):
        data = json.dumps(obj).encode()
        self.send_response(status)
        self.send_header("content-type", "application/json")
        self.send_header("content-length", str(len(data)))
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def start_sse(self):
        self.send_response(200)
        self.send_header("content-type", "text/event-stream")
        self.send_header("cache-control", "no-cache")
        self.send_header("connection", "close")
        self.end_headers()
        self.close_connection = True

    def event(self, name, obj, delay=0.0):
        if delay:
            time.sleep(delay)
        self.wfile.write(f"event: {name}\ndata: {json.dumps(obj, ensure_ascii=False)}\n\n".encode())
        self.wfile.flush()

    def common_errors(self, scen, kind):
        if scen == "overloaded":
            if kind == "anthropic":
                self.send_json(529, {"type": "error", "error": {"type": "overloaded_error", "message": "Overloaded"}})
            else:
                self.send_json(503, {"error": {"message": "overloaded", "type": "server_error", "code": "server_is_overloaded", "param": None}})
            return True
        if scen == "ratelimit":
            if kind == "anthropic":
                self.send_json(429, {"type": "error", "error": {"type": "rate_limit_error", "message": "slow down"}}, {"retry-after": "3"})
            else:
                self.send_json(429, {"error": {"message": "slow down", "type": "requests", "code": "rate_limit_exceeded", "param": None}}, {"retry-after": "3"})
            return True
        if scen == "auth":
            self.send_json(401, {"type": "error", "error": {"type": "authentication_error", "message": "invalid key"}})
            return True
        if scen == "notfound":
            self.send_json(404, {"type": "error", "error": {"type": "not_found_error", "message": "model not found"}})
            return True
        if scen == "server":
            self.send_json(500, {"type": "error", "error": {"type": "api_error", "message": "internal"}})
            return True
        if scen == "usagelimit" and kind == "chatgpt":
            self.send_json(429, {"error": {"message": "Usage limit reached", "type": "usage", "code": "subscription_sharing_usage_limit_exceeded", "param": None}})
            return True
        if scen == "html":
            data = b"<html><body>captive portal</body></html>"
            self.send_response(200)
            self.send_header("content-type", "text/html")
            self.send_header("content-length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return True
        return False

    # ------------------------------------------------------------ routing
    def do_GET(self):
        scen, path = self.scenario()
        url = urllib.parse.urlparse(path)
        if url.path == "/auth/.well-known/jwks.json":
            self.send_json(200, jwks())
        elif url.path == "/auth/.well-known/openid-configuration":
            base = ARGS.public + "/auth"
            self.send_json(200, {"issuer": base, "jwks_uri": base + "/.well-known/jwks.json",
                                 "authorization_endpoint": base + "/api/accounts/authorize",
                                 "token_endpoint": base + "/api/accounts/oauth/token",
                                 "revocation_endpoint": base + "/api/accounts/oauth/revoke"})
        elif url.path == "/auth/api/accounts/authorize":
            self.authorize_page(urllib.parse.parse_qs(url.query))
        elif url.path == "/v1/models":
            auth = self.headers.get("authorization", "")
            ok = auth.startswith("Bearer ") and auth[7:] in STATE["access"]
            log(api="models", ok=ok)
            if not ok:
                self.send_json(401, {"detail": "not signed in"})
                return
            self.send_json(200, {"models": [{"slug": "gpt-6.1-sol", "display_name": "GPT-6.1 Sol", "visibility": "list"},
                                            {"slug": "gpt-6.2-sol", "display_name": "GPT-6.2 Sol", "visibility": "list"},
                                            {"slug": "internal", "display_name": "x", "visibility": "hide"}]})
        else:
            self.send_json(404, {"error": "not found"})

    def do_POST(self):
        scen, path = self.scenario()
        url = urllib.parse.urlparse(path)
        raw = self.body()
        if url.path.endswith("/v1/messages"):
            self.anthropic(scen, raw)
        elif url.path.endswith("/v1/responses"):
            self.openai(scen, raw)
        elif url.path.endswith("/audio/transcriptions"):
            self.transcribe(scen, raw)
        elif url.path == "/auth/api/accounts/authorize":
            form = urllib.parse.parse_qs(raw.decode())
            self.authorize_redirect({k: v for k, v in form.items()})
        elif url.path == "/auth/api/accounts/oauth/token":
            self.token(urllib.parse.parse_qs(raw.decode()))
        elif url.path == "/auth/api/accounts/oauth/revoke":
            form = urllib.parse.parse_qs(raw.decode())
            tok = form.get("token", [""])[0]
            with LOCK:
                found = STATE["refresh"].pop(tok, None) is not None
            log(api="revoke", found=found, hint=form.get("token_type_hint", [""])[0])
            self.send_response(200)
            self.send_header("content-length", "0")
            self.end_headers()
        else:
            self.send_json(404, {"error": "not found"})

    # ------------------------------------------------------------ Claude
    def anthropic(self, scen, raw):
        body = json.loads(raw or b"{}")
        problems = []
        if self.headers.get("anthropic-version") != "2026-10-21":
            problems.append("anthropic-version")
        if not self.headers.get("x-api-key"):
            problems.append("x-api-key missing")
        for f in ("temperature", "top_p", "top_k", "thinking"):
            if f in body:
                problems.append(f + " sent")
        if body.get("fallbacks") == "default" and "server-side-fallback-2026-07-01" not in (self.headers.get("anthropic-beta") or ""):
            problems.append("fallbacks without beta header")
        if not body.get("stream"):
            problems.append("not streaming")
        msgs = body.get("messages", [])
        for i, m in enumerate(msgs):
            if m["role"] != ("user" if i % 2 == 0 else "assistant"):
                problems.append("roles do not alternate")
        log(api="anthropic", scenario=scen, model=body.get("model"), effort=body.get("output_config", {}).get("effort"),
            fallbacks=body.get("fallbacks"), turns=len(msgs), problems=problems, question=last_user_text(body, "anthropic")[-80:])
        if problems:
            self.send_json(400, {"type": "error", "error": {"type": "invalid_request_error", "message": "; ".join(problems)}})
            return
        if self.common_errors(scen, "anthropic"):
            return
        text = answer_text(last_user_text(body, "anthropic"), len(msgs) // 2 + 1)
        delay = 1.0 if scen == "slow" else 0.05
        self.start_sse()
        self.event("message_start", {"type": "message_start", "message": {"id": "msg_mock", "type": "message", "role": "assistant",
                                     "model": body.get("model"), "content": [], "stop_reason": None,
                                     "usage": {"input_tokens": len(raw) // 4, "output_tokens": 1}}})
        self.event("content_block_start", {"type": "content_block_start", "index": 0,
                                           "content_block": {"type": "thinking", "thinking": "", "signature": ""}}, delay)
        self.event("content_block_delta", {"type": "content_block_delta", "index": 0,
                                           "delta": {"type": "signature_delta", "signature": b64url(secrets.token_bytes(48))}})
        self.event("content_block_stop", {"type": "content_block_stop", "index": 0})
        index = 1
        if scen == "fallback":
            self.event("content_block_start", {"type": "content_block_start", "index": 1, "content_block": {"type": "text", "text": ""}})
            self.event("content_block_delta", {"type": "content_block_delta", "index": 1, "delta": {"type": "text_delta", "text": "Teilantwort, die "}}, delay)
            self.event("content_block_stop", {"type": "content_block_stop", "index": 1})
            self.event("content_block_start", {"type": "content_block_start", "index": 2, "content_block":
                                               {"type": "fallback", "from": {"model": body.get("model")}, "to": {"model": "claude-opus-4-8"}}}, delay)
            self.event("content_block_stop", {"type": "content_block_stop", "index": 2})
            index = 3
        self.event("content_block_start", {"type": "content_block_start", "index": index, "content_block": {"type": "text", "text": ""}})
        sent = 0
        for n, piece in enumerate(chunks_of(text)):
            if scen == "errorevent" and n == 4:
                self.event("error", {"type": "error", "error": {"type": "overloaded_error", "message": "Overloaded"}})
                return
            if scen == "break" and n == 5:
                self.wfile.flush()
                return
            if scen == "stall" and n == 5:
                time.sleep(45)
                return
            if scen == "refusal" and n == 2:
                break
            if scen == "maxtokens" and n == 6:
                break
            if n % 5 == 0:
                self.event("ping", {"type": "ping"})
            self.event("content_block_delta", {"type": "content_block_delta", "index": index,
                                               "delta": {"type": "text_delta", "text": piece}}, delay)
            sent += 1
        self.event("content_block_stop", {"type": "content_block_stop", "index": index})
        stop = {"refusal": "refusal", "maxtokens": "max_tokens"}.get(scen, "end_turn")
        delta = {"stop_reason": stop, "stop_sequence": None}
        if stop == "refusal":
            delta["stop_details"] = {"type": "refusal", "category": "cyber"}
        self.event("message_delta", {"type": "message_delta", "delta": delta, "usage": {"output_tokens": 8 * sent}})
        self.event("message_stop", {"type": "message_stop"})

    # ------------------------------------------------------------ OpenAI
    def openai(self, scen, raw):
        body = json.loads(raw or b"{}")
        auth = self.headers.get("authorization", "")
        token = auth[7:] if auth.startswith("Bearer ") else ""
        chatgpt = token in STATE["access"]
        kind = "chatgpt" if chatgpt else "openai"
        problems = []
        if not token:
            problems.append("no bearer")
        if body.get("store") is not False:
            problems.append("store not false")
        if body.get("stream") is not True:
            problems.append("stream not true")
        if not isinstance(body.get("input"), list):
            problems.append("input not an array")
        for item in body.get("input", []):
            if item.get("role") == "system":
                problems.append("system role item")
        forbidden = ["temperature", "top_p", "previous_response_id"]
        if chatgpt:
            forbidden += ["max_output_tokens", "metadata", "user", "truncation", "background", "conversation", "prompt", "safety_identifier"]
        for f in forbidden:
            if f in body:
                problems.append(f + " sent")
        if token.startswith("expired-"):
            log(api="responses", kind=kind, scenario=scen, result="401 expired token")
            self.send_json(401, {"detail": "token expired"})
            return
        log(api="responses", kind=kind, scenario=scen, model=body.get("model"), reasoning=body.get("reasoning"),
            text=body.get("text"), max_output_tokens=body.get("max_output_tokens"), items=len(body.get("input", [])),
            problems=problems, question=last_user_text(body, "openai")[-80:])
        if problems:
            code = "subscription_sharing_unsupported_capability" if chatgpt else "invalid_request_error"
            self.send_json(400, {"error": {"message": "; ".join(problems), "type": "invalid_request_error", "code": code, "param": None}})
            return
        if self.common_errors(scen, kind):
            return
        turns = sum(1 for i in body["input"] if i.get("role") == "user")
        text = answer_text(last_user_text(body, "openai"), turns)
        delay = 1.0 if scen == "slow" else 0.05
        rid = "resp_" + secrets.token_hex(6)
        model = body.get("model")
        seq = [0]

        def ev(name, obj, d=0.0):
            obj["type"] = name
            obj["sequence_number"] = seq[0]
            seq[0] += 1
            self.event(name, obj, d)

        self.start_sse()
        ev("response.created", {"response": {"id": rid, "status": "in_progress", "model": model, "output": [], "usage": None}})
        reasoning = {"id": "rs_" + secrets.token_hex(4), "type": "reasoning", "summary": [], "encrypted_content": b64url(secrets.token_bytes(40))}
        ev("response.output_item.added", {"output_index": 0, "item": {"id": reasoning["id"], "type": "reasoning", "summary": []}}, delay)
        ev("response.output_item.done", {"output_index": 0, "item": reasoning})
        mid = "msg_" + secrets.token_hex(4)
        ev("response.output_item.added", {"output_index": 1, "item": {"id": mid, "type": "message", "status": "in_progress", "role": "assistant", "content": []}})
        if scen == "refusal":
            ev("response.refusal.delta", {"item_id": mid, "output_index": 1, "content_index": 0, "delta": "I can't help with that."})
            msg = {"id": mid, "type": "message", "status": "completed", "role": "assistant", "content": [{"type": "refusal", "refusal": "I can't help with that."}]}
            ev("response.completed", {"response": {"id": rid, "status": "completed", "model": model, "output": [reasoning, msg], "usage": {"input_tokens": 9, "output_tokens": 5}}})
            return
        out = ""
        for n, piece in enumerate(chunks_of(text)):
            if scen == "errorevent" and n == 4:
                ev("error", {"code": "server_error", "message": "boom", "param": None})
                return
            if scen == "usagelimit" and n == 3:
                ev("response.failed", {"response": {"id": rid, "status": "failed", "model": model,
                                                    "error": {"code": "subscription_sharing_usage_limit_exceeded", "message": "Usage limit", "param": None}}})
                return
            if scen == "break" and n == 5:
                return
            if scen == "stall" and n == 5:
                time.sleep(45)
                return
            if scen == "maxtokens" and n == 6:
                break
            ev("response.output_text.delta", {"item_id": mid, "output_index": 1, "content_index": 0, "delta": piece}, delay)
            out += piece
        msg = {"id": mid, "type": "message", "status": "completed", "role": "assistant", "phase": "final_answer",
               "content": [{"type": "output_text", "text": out, "annotations": []}]}
        ev("response.output_item.done", {"output_index": 1, "item": msg})
        usage = {"input_tokens": len(raw) // 4, "output_tokens": len(out) // 4, "total_tokens": (len(raw) + len(out)) // 4}
        if scen == "maxtokens":
            ev("response.incomplete", {"response": {"id": rid, "status": "incomplete", "model": model, "incomplete_details": {"reason": "max_output_tokens"},
                                                    "output": [reasoning, msg], "usage": usage}})
        else:
            ev("response.completed", {"response": {"id": rid, "status": "completed", "model": model, "output": [reasoning, msg], "usage": usage}})

    # ------------------------------------------------------------ speech to text
    def transcribe(self, scen, raw):
        ctype = self.headers.get("content-type", "")
        boundary = ctype.split("boundary=")[-1].strip('"').encode() if "boundary=" in ctype else b""
        fields, filename, audio = {}, "", b""
        for part in raw.split(b"--" + boundary)[1:]:
            if part.startswith(b"--"):
                break
            head, _, data = part.partition(b"\r\n\r\n")
            data = data[:-2] if data.endswith(b"\r\n") else data
            disp = head.decode(errors="replace")
            name = disp.split('name="', 1)[1].split('"', 1)[0] if 'name="' in disp else ""
            if 'filename="' in disp:
                filename = disp.split('filename="', 1)[1].split('"', 1)[0]
                audio = data
            else:
                fields.setdefault(name, []).append(data.decode())
        info = {}
        if audio[:4] == b"fLaC" and len(audio) >= 42:
            # STREAMINFO: sample rate (20 bits), channels (3), bits (5), total samples (36)
            b = audio[18:26]
            v = int.from_bytes(b, "big")
            rate = v >> 44
            channels = ((v >> 41) & 0x7) + 1
            bits = ((v >> 36) & 0x1F) + 1
            total = v & 0xFFFFFFFFF
            info = {"format": "flac", "rate": rate, "channels": channels, "bits": bits, "seconds": round(total / rate, 2) if rate else 0}
        elif audio[:4] == b"RIFF":
            info = {"format": "wav", "seconds": round((len(audio) - 44) / 32000, 2)}
        with LOCK:
            STATE["uploads"] += 1
            n = STATE["uploads"]
        path = os.path.join(ARGS.upload_dir, f"upload-{n}" + (".flac" if info.get("format") == "flac" else ".bin"))
        with open(path, "wb") as f:
            f.write(audio)
        auth = self.headers.get("authorization", "")
        log(api="transcriptions", scenario=scen, file=filename, bytes=len(audio), audio=info, saved=path,
            fields={k: v for k, v in fields.items()}, bearer=bool(auth))
        if scen == "auth":
            self.send_json(401, {"error": {"message": "Incorrect API key provided", "type": "invalid_request_error", "code": "invalid_api_key", "param": None}})
            return
        if scen == "sttslow":
            time.sleep(3)
        if scen == "empty":
            text = ""
        elif scen == "hallucination":
            text = "Untertitel im Auftrag des ZDF, 2021"
        else:
            text = ARGS.transcript
        self.send_json(200, {"text": text, "languages": [{"code": "de"}], "usage": {"type": "tokens", "input_tokens": 20, "output_tokens": 8}})

    # ------------------------------------------------------------ Sign in with ChatGPT
    def authorize_page(self, q):
        get = lambda k: q.get(k, [""])[0]
        problems = []
        for k in ("response_type", "client_id", "redirect_uri", "scope", "state", "nonce", "code_challenge", "code_challenge_method", "resource", "ext_agent_host_id"):
            if not get(k):
                problems.append("missing " + k)
        if get("code_challenge_method") != "S256":
            problems.append("PKCE method")
        if not get("redirect_uri").startswith("http://127.0.0.1:") or not get("redirect_uri").endswith("/auth/callback"):
            problems.append("redirect_uri")
        if get("client_id") == "dynamic_agent_client" and not get("agent_name_hint"):
            problems.append("agent_name_hint missing")
        if "chatgpt.tokens.use.direct" not in get("scope").split():
            problems.append("scope")
        log(api="authorize", client_id=get("client_id"), agent_name_hint=get("agent_name_hint"), host=get("ext_agent_host_id"),
            redirect=get("redirect_uri"), id_token_hint=bool(get("id_token_hint")), problems=problems)
        if problems:
            self.send_json(400, {"error": "invalid_request", "problems": problems})
            return
        if ARGS.auto_approve:
            self.authorize_redirect(q)
            return
        hidden = "".join(f'<input type="hidden" name="{k}" value="{urllib.parse.quote(v[0], safe="")}">' for k, v in q.items())
        page = f"""<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mock sign-in</title></head><body style="font-family:sans-serif">
<h3>Mock ChatGPT sign-in</h3><p>Test server, not OpenAI.</p>
<form method="post" action="{ARGS.public}/auth/api/accounts/authorize">
<label>Email<br><input name="email" type="email" value=""></label><br>
<label>Password<br><input name="password" type="password"></label><br>{hidden}
<button type="submit">Continue</button></form></body></html>""".encode()
        self.send_response(200)
        self.send_header("content-type", "text/html; charset=utf-8")
        self.send_header("content-length", str(len(page)))
        self.end_headers()
        self.wfile.write(page)

    def authorize_redirect(self, q):
        get = lambda k: urllib.parse.unquote(q.get(k, [""])[0])
        code = secrets.token_urlsafe(24)
        client = get("client_id")
        issued = "oaiapp_mock" + hashlib.sha256(get("ext_agent_host_id").encode()).hexdigest()[:8] if client == "dynamic_agent_client" else client
        with LOCK:
            STATE["codes"][code] = {"client": issued, "challenge": get("code_challenge"), "redirect": get("redirect_uri"),
                                    "nonce": get("nonce"), "email": get("email") or "tester@example.com"}
        params = {"code": code, "state": get("state"), "scope": get("scope")}
        if client == "dynamic_agent_client":
            params["client_id"] = issued
        target = get("redirect_uri") + "?" + urllib.parse.urlencode(params)
        log(api="authorize-redirect", client_id=issued, to=get("redirect_uri"))
        self.send_response(302)
        self.send_header("location", target)
        self.send_header("content-length", "0")
        self.end_headers()

    def token(self, form):
        get = lambda k: form.get(k, [""])[0]
        grant = get("grant_type")
        base = ARGS.public + "/auth"
        if grant == "authorization_code":
            with LOCK:
                c = STATE["codes"].pop(get("code"), None)
            problems = []
            if not c:
                problems.append("unknown code")
            else:
                if b64url(hashlib.sha256(get("code_verifier").encode()).digest()) != c["challenge"]:
                    problems.append("PKCE verifier")
                if get("redirect_uri") != c["redirect"]:
                    problems.append("redirect_uri mismatch")
                if get("client_id") != c["client"]:
                    problems.append("client_id mismatch")
                if get("resource") != "https://api.openai.com/v1":
                    problems.append("resource")
            log(api="token", grant=grant, problems=problems)
            if problems:
                self.send_json(400, {"error": "invalid_grant", "error_description": "; ".join(problems)})
                return
            now = int(time.time())
            id_token = sign_jwt({"iss": base, "aud": c["client"], "sub": "mock-user-1", "email": c["email"], "nonce": c["nonce"],
                                 "iat": now, "exp": now + 3600})
            self.issue(c["client"], id_token)
        elif grant == "refresh_token":
            rt = get("refresh_token")
            with LOCK:
                client = STATE["refresh"].pop(rt, None)
            ok = client is not None and client == get("client_id") and get("resource") == "https://api.openai.com/v1"
            log(api="token", grant=grant, ok=ok)
            if not ok:
                self.send_json(400, {"error": "invalid_grant", "error_description": "refresh token not valid"})
                return
            self.issue(client, None)
        else:
            self.send_json(400, {"error": "unsupported_grant_type"})

    def issue(self, client, id_token):
        access = ("expired-" if ARGS.short_tokens else "") + secrets.token_urlsafe(24)
        refresh = secrets.token_urlsafe(24)
        with LOCK:
            STATE["access"].add(access)
            STATE["refresh"][refresh] = client
        out = {"access_token": access, "refresh_token": refresh, "token_type": "Bearer",
               "expires_in": 60 if ARGS.short_tokens else 3600,
               "scope": "chatgpt.tokens.use.direct email offline_access openid profile resource.invoke"}
        if id_token:
            out["id_token"] = id_token
        self.send_json(200, out)


def main():
    global ARGS
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", type=int, default=18080)
    p.add_argument("--public", default=None, help="base URL as seen from the watch (default http://127.0.0.1:PORT)")
    p.add_argument("--transcript", default="Wie hoch ist der Feldberg?")
    p.add_argument("--upload-dir", default="/tmp")
    p.add_argument("--auto-approve", action="store_true", help="authorize without showing the login form")
    p.add_argument("--short-tokens", action="store_true", help="issue access tokens that the API rejects as expired")
    ARGS = p.parse_args()
    ARGS.public = ARGS.public or f"http://127.0.0.1:{ARGS.port}"
    os.makedirs(ARGS.upload_dir, exist_ok=True)
    server = ThreadingHTTPServer(("127.0.0.1", ARGS.port), Handler)
    log(api="listening", port=ARGS.port, public=ARGS.public)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
