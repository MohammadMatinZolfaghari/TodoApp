#!/usr/bin/env python3
"""Black-box API tests for Todo App. Uses only Python standard library."""
import json
import unittest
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
    req = urllib.request.Request(BASE_URL + path, data=body, headers=headers, method=method)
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


def create_task(title="Test task", description="test description", priority=None):
    data = {"title": title, "description": description}
    if priority is not None:
        data["priority"] = priority
    status, payload = request("/api/tasks", "POST", data)
    if status != 201:
        raise AssertionError(f"Create task failed: HTTP {status}, {payload}")
    return payload["id"]


class TodoApiTests(unittest.TestCase):
    def test_01_create_valid_task_equivalence_partition(self):
        status, payload = request("/api/tasks", "POST", {"title": "خرید کتاب", "description": "توضیح آزمایشی"})
        self.assertEqual(status, 201)
        self.assertGreater(payload["id"], 0)

    def test_02_create_without_title_negative_partition(self):
        status, payload = request("/api/tasks", "POST", {"description": "بدون عنوان"})
        self.assertEqual(status, 400)
        self.assertIn("error", payload)

    def test_03_create_blank_title_negative_partition(self):
        status, payload = request("/api/tasks", "POST", {"title": "   "})
        self.assertEqual(status, 400)

    def test_04_title_exactly_100_characters_bva(self):
        status, payload = request("/api/tasks", "POST", {"title": "ا" * 100})
        self.assertEqual(status, 201)

    def test_05_title_101_characters_bva(self):
        status, payload = request("/api/tasks", "POST", {"title": "ا" * 101})
        self.assertEqual(status, 400)

    def test_06_description_exactly_500_characters_bva(self):
        status, payload = request("/api/tasks", "POST", {"title": "عنوان", "description": "ب" * 500})
        self.assertEqual(status, 201)

    def test_07_description_501_characters_bva(self):
        status, payload = request("/api/tasks", "POST", {"title": "عنوان", "description": "ب" * 501})
        self.assertEqual(status, 400)

    def test_08_view_task_list(self):
        task_id = create_task("List check", "visible item")
        status, tasks = request("/api/tasks")
        self.assertEqual(status, 200)
        self.assertTrue(any(task["id"] == task_id and task["title"] == "List check" for task in tasks))

    def test_09_edit_existing_task(self):
        task_id = create_task("Before", "old")
        status, payload = request(f"/api/tasks/{task_id}", "PUT", {"title": "After", "description": "new"})
        self.assertEqual(status, 200)
        _, tasks = request("/api/tasks")
        item = next(task for task in tasks if task["id"] == task_id)
        self.assertEqual((item["title"], item["description"]), ("After", "new"))

    def test_10_edit_nonexistent_task(self):
        status, payload = request("/api/tasks/2147483000", "PUT", {"title": "Missing", "description": ""})
        self.assertEqual(status, 404)

    def test_11_toggle_status_true_then_false(self):
        task_id = create_task("Status check")
        status, _ = request(f"/api/tasks/{task_id}/status", "PATCH", {"is_completed": "true"})
        self.assertEqual(status, 200)
        _, tasks = request("/api/tasks")
        self.assertTrue(next(t for t in tasks if t["id"] == task_id)["is_completed"])
        status, _ = request(f"/api/tasks/{task_id}/status", "PATCH", {"is_completed": "false"})
        self.assertEqual(status, 200)
        _, tasks = request("/api/tasks")
        self.assertFalse(next(t for t in tasks if t["id"] == task_id)["is_completed"])

    def test_12_invalid_status_value(self):
        task_id = create_task("Invalid status")
        status, payload = request(f"/api/tasks/{task_id}/status", "PATCH", {"is_completed": "maybe"})
        self.assertEqual(status, 400)

    def test_13_delete_existing_task(self):
        task_id = create_task("Delete me")
        status, payload = request(f"/api/tasks/{task_id}", "DELETE")
        self.assertEqual(status, 200)
        _, tasks = request("/api/tasks")
        self.assertFalse(any(task["id"] == task_id for task in tasks))

    def test_14_delete_nonexistent_task(self):
        status, payload = request("/api/tasks/2147483000", "DELETE")
        self.assertEqual(status, 404)

    def test_15_edit_blank_title_negative_partition(self):
        task_id = create_task("Keep title")
        status, payload = request(f"/api/tasks/{task_id}", "PUT", {"title": "\u00a0\u2003", "description": ""})
        self.assertEqual(status, 400)

    # --- Phase 3: Task Priority Tests ---
    def test_16_default_priority_is_medium(self):
        status, payload = request("/api/tasks", "POST", {"title": "Default priority task", "description": "no priority sent"})
        self.assertEqual(status, 201)
        task_id = payload["id"]
        list_status, tasks = request("/api/tasks")
        self.assertEqual(list_status, 200)
        item = next(task for task in tasks if task["id"] == task_id)
        self.assertEqual(item["priority"], "Medium")

    def test_17_edit_priority_medium_to_high(self):
        task_id = create_task("Priority edit task", "starts medium")
        status, _ = request(
            f"/api/tasks/{task_id}",
            "PUT",
            {"title": "Priority edit task", "description": "updated to high", "priority": "High"},
        )
        self.assertEqual(status, 200)
        list_status, tasks = request("/api/tasks")
        self.assertEqual(list_status, 200)
        item = next(task for task in tasks if task["id"] == task_id)
        self.assertEqual(item["priority"], "High")

    def test_18_invalid_priority_rejected(self):
        status, payload = request("/api/tasks", "POST", {"title": "Bad priority", "priority": "Urgent"})
        self.assertEqual(status, 400)
        self.assertIn("error", payload)


if __name__ == "__main__":
    print("Testing Todo App API at", BASE_URL)
    unittest.main(verbosity=2)