# Multi-Threaded Limit Order Book

A C++17 multi-threaded Limit Order Book and Matching Engine implementing strict price-time priority using a producer-consumer architecture, complete with a live zero-dependency HTTP/JSON server and dark-mode trading terminal web frontend.

## Features

- Multi-threaded producer-consumer architecture with graceful shutdown and full queue draining
- Thread-safe order queue (`ThreadSafeQueue`) and synchronized book/history/logger access
- Strict FIFO price-time priority matching using monotonic sequence numbers assigned on engine arrival
- Execution at the resting (maker) order's price
- Partial fills and multi-level book sweeps
- Thread-safe order cancellation (`cancelOrder`)
- Atomic order modification (`modifyOrder`): reducing quantity at the same price preserves FIFO priority; changing price or increasing quantity resets priority and re-matches immediately
- Invalid order and duplicate active ID rejection
- In-memory trade history and persistent append-only, mutex-protected trade logging (`trades.log`)
- **Live Web Frontend (`web/`)** served directly by the embedded C++17 HTTP server (`order_book_server`):
  - Real-time KPI strip (Best Bid, Best Ask, Spread, Mid Price, Last Trade, Active Orders, Trades, Volume)
  - Cumulative Market Depth chart (high-DPI HTML5 canvas with hover tooltips)
  - Interactive L2 Order Book ladder (click any price level to pre-fill order entry)
  - Place Limit Order form & Multi-Producer Burst simulator (`std::thread`)
  - Live Trade Tape & persistent `trades.log` viewer/exporter
  - Active Orders table with filtering, search, inline Modify modal, and one-click Cancel
- Interactive CLI mode (`--interactive` / `-i`) and automated demo mode
- Automated C++17 unit and concurrency stress test suite

## Technologies

- C++17
- STL (`std::map`, `std::deque`, `std::unordered_map`, `std::vector`, `std::queue`)
- `std::thread`, `std::mutex`, `std::condition_variable`, `std::atomic`
- Winsock2 / POSIX Sockets (embedded HTTP/JSON server, zero external dependencies)
- HTML5, CSS3, Vanilla JavaScript, Canvas API
- CMake (optional)

## Project Structure

```
Order.h                 Order model with timestamp and monotonic sequence ID
OrderLocation.h         Index entry mapping order ID to side and price
Trade.h                 Executed trade record
Logger.h/.cpp           Thread-safe persistent trade logger
ThreadSafeQueue.h       Blocking MPSC queue with clean shutdown/drain semantics
OrderBook.h/.cpp        Bid/ask price-level books and O(1) order lookup index
MatchingEngine.h/.cpp   Producer-consumer matching engine and order management
Server.h/.cpp           Zero-dependency HTTP/JSON API & static file server
JsonObject.h            Strict parser for the flat API request schema
server_main.cpp         Web server executable entrypoint
web/                    Trading terminal frontend (index.html, styles.css, app.js, favicon.svg)
main.cpp                Demo runner and interactive CLI (--interactive)
tests/test_engine.cpp   Unit and multi-producer concurrency test suite
tests/test_server.py    Black-box HTTP and concurrent API regression tests
CMakeLists.txt          CMake build and CTest configuration
build.ps1               Windows PowerShell build helper
run.ps1                 Windows background server start/stop/status helper
.github/workflows/ci.yml Linux, Windows and macOS build/test workflow
README.md
LICENSE
```

## REST API Endpoints

| Method | Endpoint | Description |
|--------|----------|-------------|
| `GET` | `/api/state` | Atomic snapshot of bids, asks, spread, mid, trades, active orders, metrics |
| `POST` | `/api/orders` | Submit a limit order (`{id, side, price, quantity}`) |
| `POST` | `/api/orders/cancel` | Cancel an active order (`{id}`) |
| `POST` | `/api/orders/modify` | Atomically modify an active order (`{id, price, quantity}`) |
| `POST` | `/api/simulate` | Run parallel `std::thread` producers (`{producers, ordersPerProducer, basePrice}`) |
| `POST` | `/api/demo` | Reset and load the seeded demo order book |
| `POST` | `/api/reset` | Clear the order book and trade history |
| `GET` | `/api/log` | Retrieve persistent `trades.log` contents |

POST requests require `Content-Type: application/json` and a flat JSON object of strings and signed 32-bit integers. Nested values, fractional numbers, numeric strings, duplicate keys and trailing data are rejected. Send `{}` for demo/reset. Prices and quantities must be positive integers. Omit `id` or use `0` for automatic allocation; explicit IDs range from `1` to `2147483646`. Reset the book if IDs are exhausted. Simulation fields default to 4 producers, 25 orders per producer and base price 100, and are clamped to 1â€“16, 1â€“500 and 10â€“100000 respectively.

## Matching Logic

While the best buy price >= best sell price:

- Match the front (oldest) BUY order with the front (oldest) SELL order
- Execute at the resting (earlier sequence number) order's price
- Record the trade in `tradeHistory` and write it to `trades.log`
- Reduce both order quantities and remove completed orders / empty price levels

## Threading Model

```
Web UI / Producer Thread(s) -> ThreadSafeQueue -> Consumer Thread -> MatchingEngine (mutex-protected) -> OrderBook & Logger
```

The HTTP server uses eight joined workers and a bounded queue of 32 waiting connections. Complete API operations are serialized so automatic IDs, modifications, reset and demo loading stay consistent across clients. The simulator still submits through concurrent producer threads. Request bodies are limited to 64 KiB, headers to 16 KiB, with socket timeouts. The server binds to `127.0.0.1` for local use.

## Build

Requires C++17 (GCC 9+ / Clang / MSVC 2019+).

### Using CMake (recommended)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

Python 3 is optional and enables the HTTP integration suite in CTest. The server itself has no Python dependency. Visual Studio generators place executables in `build/Release/`. With MinGW on Windows, select a modern GCC toolchain explicitly if a legacy compiler is first on PATH, or use `build.ps1` to find one automatically.

### Using Windows PowerShell helper

```powershell
.\build.ps1
```

### Using g++ directly

```bash
# Linux / macOS
g++ -std=c++17 -O2 -Wall -Wextra -pthread Logger.cpp OrderBook.cpp MatchingEngine.cpp main.cpp -o order_book_engine
g++ -std=c++17 -O2 -Wall -Wextra -pthread Logger.cpp OrderBook.cpp MatchingEngine.cpp Server.cpp server_main.cpp -o order_book_server
g++ -std=c++17 -O2 -Wall -Wextra -pthread Logger.cpp OrderBook.cpp MatchingEngine.cpp tests/test_engine.cpp -o order_book_tests

# Windows (MinGW-w64): append -lws2_32 when linking order_book_server
```

## Run

On Windows, build and start the web terminal in the background:

```powershell
.\run.ps1                 # Builds and runs engine tests on first launch
.\run.ps1 -Action Status
.\run.ps1 -Action Stop
.\run.ps1 -Rebuild        # Rebuild after stopping the server
# Optional HTTP checks after build.ps1 (requires Python 3)
python tests/test_server.py --server build/order_book_server.exe --web web
```

Open **http://127.0.0.1:8080**. Use `-Port 8081` to select another port. Runtime logs and process metadata are stored in ignored `.local/`; start/stop works from any working directory when you invoke the script by its path.

```bash
# Launch the web frontend & matching engine server on http://127.0.0.1:8080
./build/order_book_server --port 8080 --web web

# Run the automated CLI demo
./build/order_book_engine

# Run in interactive CLI mode
./build/order_book_engine --interactive

# Run automated tests
./build/order_book_tests
```

Run the executable from the repository root, or pass absolute `--web` and `--log` paths. Use Ctrl+C to stop a foreground server. Orders and trade history live in memory; restarting seeds the demo by default (`--no-seed` starts empty). Reset clears the in-memory book/history and adds a marker to the log; the on-disk trade log survives resets and restarts and is not a recovery journal. CI runs the engine and HTTP suites on Linux, Windows and macOS.

## Author

Sudhansh Khandelwal
