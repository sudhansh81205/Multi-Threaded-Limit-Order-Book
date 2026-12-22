"""Black-box HTTP regression tests. Standard library only; starts its own server."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import http.client
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import tempfile
import time
import unittest


class ServerTests(unittest.TestCase):
    def request(self, method, path, payload=None, raw=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=15)
        try:
            body = raw if raw is not None else json.dumps(payload) if payload is not None else None
            conn.request(method, path, body, {"Content-Type": "application/json"} if body is not None else {})
            response = conn.getresponse()
            data = response.read().decode()
            return response.status, json.loads(data) if "application/json" in response.getheader("Content-Type", "") else data
        finally:
            conn.close()

    def post(self, path, payload, status=200):
        code, data = self.request("POST", path, payload)
        self.assertEqual(code, status, data)
        return data

    def setUp(self):
        self.post("/api/reset", {})

    def test_assets_and_demo(self):
        for path in ("/", "/app.js", "/styles.css", "/favicon.svg"):
            self.assertEqual(self.request("GET", path)[0], 200, path)
        state = self.post("/api/demo", {})["state"]
        self.assertEqual((state["bestBid"], state["bestAsk"], state["tradeCount"]), (104, 105, 2))
        self.assertIn("BUY_ID=1", self.request("GET", "/api/log")[1])
        self.assertEqual(self.request("GET", "/api/unknown")[0], 404)

    def test_order_lifecycle(self):
        self.post("/api/orders", dict(id=10, side="SELL", price=100, quantity=20))
        state = self.post("/api/orders", dict(side="BUY", price=105, quantity=7))["state"]
        self.assertEqual((state["lastPrice"], state["lastQty"], state["totalRemainingQty"]), (100, 7, 13))
        self.post("/api/orders", dict(id=10, side="SELL", price=100, quantity=2), 400)
        self.post("/api/orders/modify", dict(id=10, price=101, quantity=8))
        self.assertEqual(self.post("/api/orders/cancel", dict(id=10))["state"]["activeOrderCount"], 0)
        self.post("/api/orders/cancel", dict(id=10), 404)
        self.post("/api/orders/modify", dict(id=10, price=100, quantity=1), 404)

    def test_invalid_json_never_creates_an_order(self):
        bodies = [
            '{"side":"BUY","price":100.5,"quantity":1}',
            '{"side":"BUY","price":1e2,"quantity":1}',
            '{"side":"BUY","price":"100","quantity":1}',
            '{"side":"BUY","price":100,"quantity":1}garbage',
            '{"side":"BUY","price":100,"price":101,"quantity":1}',
            '{"side":"BUY","price":100,"quantity":1,}',
            '{"side":"BUY","price":0100,"quantity":1}',
            '{"side":"BUY","price":2147483648,"quantity":1}',
            '{"nested":{"side":"BUY","price":100,"quantity":1}}',
            '{"side":"BUY","price":100,"quantity":1,"id":null}',
            '{"side":"BUY","price":100,"quantity":1,"id":-1}',
        ]
        for body in bodies:
            self.assertEqual(self.request("POST", "/api/orders", raw=body)[0], 400, body)
        self.post("/api/simulate", {"producers": "4"}, 400)
        self.assertEqual(self.request("GET", "/api/state")[1]["activeOrderCount"], 0)

    def test_concurrent_auto_ids_and_simulation(self):
        def submit(_):
            return self.post("/api/orders", dict(side="BUY", price=90, quantity=10))["orderId"]
        with ThreadPoolExecutor(max_workers=16) as pool:
            ids = list(pool.map(submit, range(64)))
        self.assertEqual(len(set(ids)), 64)
        self.assertEqual(self.request("GET", "/api/state")[1]["activeOrderCount"], 64)
        result = self.post("/api/simulate", dict(producers=4, ordersPerProducer=25, basePrice=100))
        self.assertEqual(result["submitted"], 100)
        state = result["state"]
        self.assertTrue(state["bestBid"] == 0 or state["bestAsk"] == 0 or state["bestBid"] < state["bestAsk"])

    def test_integer_boundaries(self):
        for i in (1, 2):
            self.post("/api/orders", dict(id=i, side="BUY", price=2147483645, quantity=2147483647))
        state = self.post("/api/orders", dict(id=3, side="SELL", price=2147483647, quantity=1))["state"]
        self.assertEqual(state["bids"][0]["totalQuantity"], 4294967294)
        self.assertEqual(state["midPrice"], 2147483646)
        self.post("/api/orders", dict(id=2147483647, side="BUY", price=1, quantity=1), 400)
        self.post("/api/orders", dict(id=2147483646, side="BUY", price=1, quantity=1))
        self.post("/api/orders", dict(side="BUY", price=1, quantity=1), 400)
        self.post("/api/simulate", {}, 400)

    def test_http_framing_and_traversal(self):
        for headers, body, expected in (
            ("Content-Length: -1\r\n", "{}", 400),
            ("Content-Length: 99999999\r\n", "", 413),
            ("Content-Length: 20\r\n", "{}", 400),
            ("Content-Length: 2\r\nContent-Length: 2\r\n", "{}", 400),
            ("Transfer-Encoding: chunked\r\n", "", 400),
        ):
            with socket.create_connection(("127.0.0.1", self.port), timeout=10) as sock:
                sock.sendall(("POST /api/reset HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n" + headers + "\r\n" + body).encode())
                sock.shutdown(socket.SHUT_WR)
                response = sock.recv(4096).decode()
                self.assertIn(f"HTTP/1.1 {expected}", response)
        self.assertEqual(self.request("GET", "/../outside.txt")[0], 400)
        self.assertEqual(self.request("GET", "/api/state")[0], 200)

    def test_static_symlink_cannot_escape_web_root(self):
        link = self.web / "escape.txt"
        try:
            link.symlink_to(self.web.parent / "outside.txt")
        except OSError:
            self.skipTest("symlink creation is unavailable")
        try:
            self.assertEqual(self.request("GET", "/escape.txt")[0], 404)
        finally:
            link.unlink()

    def test_command_line_validation(self):
        for options in (("--port", "0"), ("--port", "65536"), ("--port", "8080oops"),
                        ("--port",), ("--unknown",), ("--web", "does-not-exist")):
            result = subprocess.run([str(self.server_path), *options], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 1, result.stderr)
            self.assertIn("Error:", result.stderr)
        self.assertEqual(subprocess.run([str(self.server_path), "--help"], capture_output=True, timeout=5).returncode, 0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True, type=Path)
    parser.add_argument("--web", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="lob-tests-") as directory:
        root = Path(directory)
        web = root / "web"
        shutil.copytree(args.web, web)
        (root / "outside.txt").write_text("private test fixture")
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]
        with (root / "server.log").open("w+") as output:
            server = subprocess.Popen([str(args.server.resolve()), "--port", str(port), "--web", str(web), "--no-seed"], cwd=root, stdout=output, stderr=output)
            try:
                deadline = time.monotonic() + 20
                while True:
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=1):
                            break
                    except OSError:
                        if server.poll() is not None or time.monotonic() > deadline:
                            output.seek(0)
                            raise RuntimeError("Server did not start: " + output.read())
                        time.sleep(0.05)
                ServerTests.port = port
                ServerTests.web = web
                ServerTests.server_path = args.server.resolve()
                result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ServerTests))
            finally:
                server.send_signal(signal.SIGTERM)
                try:
                    server.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait()
                    raise AssertionError("Server shutdown timed out")
            if os.name != "nt" and server.returncode != 0:
                raise AssertionError(f"Server did not shut down cleanly: {server.returncode}")
            return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
