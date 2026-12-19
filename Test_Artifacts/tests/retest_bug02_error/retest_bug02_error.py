#!/usr/bin/env python3
"""
Independent regression test for BUG-02: SQLite read-error handling in GET.

IMPORTANT:
This test expects the temporary, controlled test hook to be enabled in the
GET /api/tasks route. The hook used during the recorded test accepted the
query parameter test_sqlite_error=1 and caused SQLite to interrupt the query.

Do not leave this test hook in the final production/source version.
Run this script only against the temporary test build with that hook enabled.
"""
import json
import urllib.error
import urllib.request

BASE_URL = "http://127.0.0.1:8090"


def get(path):
    req = urllib.request.Request(BASE_URL + path, method="GET")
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
    print("===== BUG-02 RETEST =====")

    error_status, error_payload = get("/api/tasks?test_sqlite_error=1")
    print("Injected-error HTTP status:", error_status)
    print("Injected-error response:", error_payload)

    assert error_status == 500, (
        f"Expected HTTP 500 for controlled SQLite error, got {error_status}"
    )
    assert isinstance(error_payload, dict), "Expected JSON error response"
    assert error_payload.get("error") == "Database query failed", (
        f"Unexpected error payload: {error_payload}"
    )
    print("ERROR INJECTION TEST: PASS")

    normal_status, normal_payload = get("/api/tasks")
    print("Normal GET HTTP status:", normal_status)
    print("Normal GET response type:", type(normal_payload).__name__)

    assert normal_status == 200, (
        f"Expected normal GET HTTP 200, got {normal_status}"
    )
    assert isinstance(normal_payload, list), (
        f"Expected task list, got {type(normal_payload).__name__}"
    )
    print("Number of tasks:", len(normal_payload))
    print("NORMAL GET AFTER ERROR: PASS")
    print("BUG-02 RETEST: PASSED")


if __name__ == "__main__":
    main()
