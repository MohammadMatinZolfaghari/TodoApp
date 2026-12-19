#!/usr/bin/env python3
"""Normal GET regression test for BUG-02 after the SQLite error-handling fix."""
import json
import urllib.error
import urllib.request

BASE_URL = "http://127.0.0.1:8090"


def get_tasks():
    req = urllib.request.Request(BASE_URL + "/api/tasks", method="GET")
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
    print("Testing normal GET /api/tasks at", BASE_URL)
    status, payload = get_tasks()

    print("HTTP status:", status)
    print("Response type:", type(payload).__name__)

    assert status == 200, f"Expected HTTP 200, received {status}"
    assert isinstance(payload, list), (
        f"Expected a JSON list of tasks, received {type(payload).__name__}"
    )

    print("Number of tasks:", len(payload))
    print("GET NORMAL TEST: PASS")


if __name__ == "__main__":
    main()
