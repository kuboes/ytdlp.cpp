#!/usr/bin/env python3
"""Deploy the ytdlp.cpp/wasm demo (cpp/web/) to Cloudflare Pages.
Static-only Direct Upload API flow (adapted from kuboes-ninja/deploy.py).
Usage: python3 deploy.py   (run from cpp/web/)
Project: ytdlp-wasm  ->  https://ytdlp-wasm.pages.dev
Auth via the custom.cloudflare connector surrogate (token value never read).
"""
import base64
import json
import mimetypes
import os
import sys
import urllib.error
import urllib.request
import uuid

sys.path.insert(0, "/opt/muse/skills/custom-connector-setup/bin")
from dynamic_credentials import add_surrogate_to_request, read_json_response

import blake3

API = "https://api.cloudflare.com/client/v4"
ACCOUNT = "4889c4c246af8d41417b335cf43bf35b"
PROJECT = "ytdlp-wasm"
BASE = os.path.dirname(os.path.abspath(__file__))


def cf_call(method, path, data=None, content_type=None):
    req = urllib.request.Request(API + path, data=data, method=method)
    req.add_header("accept", "application/json")
    if content_type:
        req.add_header("content-type", content_type)
    add_surrogate_to_request(req, "custom.cloudflare", allowed_hosts=["api.cloudflare.com"])
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            return r.status, read_json_response(r)
    except urllib.error.HTTPError as e:
        body = e.read().decode("utf-8", "replace")
        try:
            return e.code, json.loads(body)
        except json.JSONDecodeError:
            return e.code, {"error": body}


def jwt_call(method, path, jwt, data=None):
    req = urllib.request.Request(API + path, data=data, method=method)
    req.add_header("accept", "application/json")
    req.add_header("authorization", f"Bearer {jwt}")
    if data is not None:
        req.add_header("content-type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            return r.status, read_json_response(r)
    except urllib.error.HTTPError as e:
        body = e.read().decode("utf-8", "replace")
        try:
            return e.code, json.loads(body)
        except json.JSONDecodeError:
            return e.code, {"error": body}


def file_hash(path):
    data = open(path, "rb").read()
    ext = os.path.splitext(path)[1].lstrip(".")
    h = blake3.blake3(base64.b64encode(data) + ext.encode()).hexdigest()[:32]
    return h, data


def main():
    # 0. project must exist (create once)
    status, res = cf_call("GET", f"/accounts/{ACCOUNT}/pages/projects/{PROJECT}")
    if status == 404:
        status, res = cf_call("POST", f"/accounts/{ACCOUNT}/pages/projects",
                              json.dumps({"name": PROJECT, "production_branch": "main"}).encode(),
                              "application/json")
        print("create project:", status, json.dumps(res)[:400])
        if status != 200:
            return 1
    elif status != 200:
        print("project lookup failed", status, res)
        return 1

    # 1. manifest over web/ (skip deploy.py itself)
    manifest, files = {}, {}
    for name in sorted(os.listdir(BASE)):
        if name == "deploy.py" or name.startswith("."):
            continue
        p = os.path.join(BASE, name)
        if not os.path.isfile(p):
            continue
        rel = "/" + name
        h, data = file_hash(p)
        manifest[rel] = h
        ct = mimetypes.guess_type(p)[0] or "application/octet-stream"
        if name.endswith(".wasm"):
            ct = "application/wasm"
        files[h] = (rel, data, ct)
    print("files:", sorted(manifest))

    # 2. upload-token (JWT)
    status, res = cf_call("GET", f"/accounts/{ACCOUNT}/pages/projects/{PROJECT}/upload-token")
    if status != 200:
        print("upload-token failed", status, res)
        return 1
    upload_jwt = res["result"]["jwt"]

    # 3. upload missing assets only
    hashes = list(files)
    status, res = jwt_call("POST", "/pages/assets/check-missing", upload_jwt,
                           json.dumps({"hashes": hashes}).encode())
    if status != 200:
        print("check-missing failed", status, res)
        return 1
    missing = res["result"] if isinstance(res.get("result"), list) else []
    print(f"{len(files)} files, {len(missing)} missing")
    for h in missing:
        rel, data, ct = files[h]
        payload = json.dumps([{"key": h, "value": base64.b64encode(data).decode(),
                               "metadata": {"contentType": ct}, "base64": True}]).encode()
        status, res = jwt_call("POST", "/pages/assets/upload", upload_jwt, payload)
        if status != 200:
            print("upload failed", rel, status, res)
            return 1
    status, res = jwt_call("POST", "/pages/assets/upsert-hashes", upload_jwt,
                           json.dumps({"hashes": hashes}).encode())
    if status != 200:
        print("upsert-hashes failed", status, res)
        return 1

    # 4. deployment (manifest only; static site, no Functions worker)
    boundary = "----ytdlpdeploy" + uuid.uuid4().hex
    parts = []

    def field(name, value, ctype="text/plain", filename=None):
        disp = f'Content-Disposition: form-data; name="{name}"'
        if filename:
            disp += f'; filename="{filename}"'
        parts.append(f"--{boundary}\r\n{disp}\r\nContent-Type: {ctype}\r\n\r\n".encode()
                     + (value if isinstance(value, bytes) else value.encode()) + b"\r\n")

    field("manifest", json.dumps(manifest), "application/json")
    body_bytes = b"".join(parts) + f"--{boundary}--\r\n".encode()

    status, res = cf_call("POST", f"/accounts/{ACCOUNT}/pages/projects/{PROJECT}/deployments",
                          body_bytes, f"multipart/form-data; boundary={boundary}")
    print("deployment:", status, json.dumps(res)[:600])
    if status != 200:
        return 1
    print("url:", res["result"]["url"], "id:", res["result"]["id"])
    return 0


sys.exit(main())
