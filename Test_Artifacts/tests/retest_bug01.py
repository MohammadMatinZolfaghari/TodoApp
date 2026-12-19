#!/usr/bin/env python3
"""Independent regression test for BUG-01: Unicode whitespace validation."""
import json
import urllib.error
import urllib.parse
import urllib.request

BASE_URL = "http://127.0.0.1:8090"


def request(path, method="GET", data=None):
    body = None
    headers = {}
    if data is not None:
        body = urllib.parse.urlencode(data).encode("utf-8")
        headers["Content-Type"] = "application/x-www-form-urlencoded"

    req = urllib.request.Request(
        BASE_URL + path, data=body, headers=headers, method=method
    )
    try:
        with urllib.request.urlopen(req, timeout=5) as response:
            raw = response.read().decode("utf-8")
            try:
                payload = json.loads(raw) if raw else None
            except json.JSONDecodeError:
                payload = raw
            return response.status, payload
    except urllib.error.HTTPError as error:
        raw = error.read().decode("utf-8")
        try:
            payload = json.loads(raw) if raw else None
        except json.JSONDecodeError:
            payload = raw
        return error.code, payload


def main():
    print("===== BUG-01 RETEST =====")

    status, payload = request(
        "/api/tasks", "POST",
        {"title": "BUG-01 valid seed task", "description": "regression test"}
    )
    if status != 201:
        raise SystemExit(f"Could not create seed task: HTTP {status}, {payload}")

    task_id = payload["id"]
    unicode_whitespace = "\u00a0\u2003"

    post_status, post_payload = request(
        "/api/tasks", "POST",
        {"title": unicode_whitespace, "description": "should be rejected"}
    )
    print("POST status:", post_status, post_payload)
    assert post_status == 400, "POST should reject Unicode-whitespace-only title"
    print("POST: PASS")

    put_status, put_payload = request(
        f"/api/tasks/{task_id}", "PUT",
        {"title": unicode_whitespace, "description": "should be rejected"}
    )
    print("PUT status:", put_status, put_payload)
    assert put_status == 400, "PUT should reject Unicode-whitespace-only title"
    print("PUT: PASS")

    print("BUG-01 RETEST: PASSED")


if __name__ == "__main__":
    main()
