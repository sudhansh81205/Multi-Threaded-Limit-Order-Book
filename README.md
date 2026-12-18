# Multi-Threaded Limit Order Book

A C++17 multi-threaded Limit Order Book and Matching Engine implementing strict price-time priority using a producer-consumer architecture, complete with a live zero-dependency HTTP/JSON server and dark-mode trading terminal web frontend.

## Features

- Multi-threaded producer-consumer architecture with graceful shutdown and full queue draining
- Thread-safe order queue (`ThreadSafeQueue`) and synchronized book/history/logger access
- Strict FIFO price-time priority matching using monotonic sequence numbers
- Execution at the resting (maker) order's price
- Partial fills and multi-level book sweeps
- Thread-safe order cancellation (`cancelOrder`)
- Atomic order modification (`modifyOrder`): reducing quantity at the same price preserves FIFO priority; changing price or increasing quantity resets priority and re-matches immediately
- Invalid order and duplicate active ID rejection
- Trade history and persistent mutex-protected trade logging (`trades.log`)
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
server_main.cpp         Web server executable entrypoint
web/                    Trading terminal frontend (index.html, styles.css, app.js, favicon.svg)
main.cpp                Demo runner and interactive CLI (--interactive)
tests/test_engine.cpp   Unit and multi-producer concurrency test suite
CMakeLists.txt          CMake build and CTest configuration
build.ps1               Windows PowerShell build helper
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

## Build

Requires C++17 (GCC 9+ / Clang / MSVC 2019+).

### Using CMake (recommended)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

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

## Author

Sudhansh Khandelwal
