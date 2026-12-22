#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "MatchingEngine.h"

namespace
{
#define CHECK(cond, msg)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            std::cerr << "[FAIL] " << __func__ << ": " << (msg) << " (" << #cond << ")\n";        \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

void testBasicMatching()
{
    const std::string logPath = "test_basic.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        CHECK(engine.submitOrder(Order(1, Side::BUY, 105, 100)), "submit order 1");
        CHECK(engine.submitOrder(Order(2, Side::BUY, 104, 50)), "submit order 2");
        CHECK(engine.submitOrder(Order(3, Side::SELL, 103, 70)), "submit order 3");
        CHECK(engine.submitOrder(Order(4, Side::SELL, 106, 20)), "submit order 4");
        CHECK(engine.submitOrder(Order(5, Side::SELL, 105, 50)), "submit order 5");
        engine.waitUntilIdle();

        auto trades = engine.getTradeHistory();
        CHECK(trades.size() == 2, "expected exactly 2 trades");

        // Trade 1: resting BUY(1) at 105 matched with incoming SELL(3) at 103 -> executes at 105 qty 70
        CHECK(trades[0].buyOrderId == 1, "trade 0 buy id");
        CHECK(trades[0].sellOrderId == 3, "trade 0 sell id");
        CHECK(trades[0].price == 105, "trade 0 resting price");
        CHECK(trades[0].quantity == 70, "trade 0 qty");

        // Trade 2: resting BUY(1) at 105 (30 left) matched with incoming SELL(5) at 105 -> executes at 105 qty 30
        CHECK(trades[1].buyOrderId == 1, "trade 1 buy id");
        CHECK(trades[1].sellOrderId == 5, "trade 1 sell id");
        CHECK(trades[1].price == 105, "trade 1 resting price");
        CHECK(trades[1].quantity == 30, "trade 1 qty");

        // Remaining: BUY(2) 104x50, SELL(5) 105x20, SELL(4) 106x20
        CHECK(engine.getActiveOrderCount() == 3, "expected 3 active orders");
        CHECK(engine.getTotalRemainingQuantity() == 90, "expected 90 remaining qty");
        CHECK(!engine.hasOrder(1), "order 1 should be filled");
        CHECK(!engine.hasOrder(3), "order 3 should be filled");
        CHECK(engine.hasOrder(2), "order 2 should remain");
        CHECK(engine.hasOrder(4), "order 4 should remain");
        CHECK(engine.hasOrder(5), "order 5 should remain");
    }

    // Verify log file contents
    std::ifstream in(logPath);
    CHECK(in.is_open(), "log file should exist");
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty())
            lines.push_back(line);
    }
    in.close();
    CHECK(lines.size() == 2, "expected 2 trade lines in log");
    std::remove(logPath.c_str());
    std::cout << "[PASS] testBasicMatching\n";
}

void testPriceTimePriorityFIFO()
{
    const std::string logPath = "test_fifo.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        engine.submitOrder(Order(10, Side::BUY, 100, 40));
        engine.submitOrder(Order(11, Side::BUY, 100, 60));
        engine.submitOrder(Order(12, Side::SELL, 100, 50));
        engine.waitUntilIdle();

        auto trades = engine.getTradeHistory();
        CHECK(trades.size() == 2, "expected 2 FIFO trades");
        CHECK(trades[0].buyOrderId == 10 && trades[0].quantity == 40, "first BUY must fill first");
        CHECK(trades[1].buyOrderId == 11 && trades[1].quantity == 10, "second BUY fills remainder");
        CHECK(engine.getTotalRemainingQuantity() == 50, "remaining qty should be 50");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testPriceTimePriorityFIFO\n";
}

void testPartialFillsAndSweep()
{
    const std::string logPath = "test_sweep.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        engine.submitOrder(Order(1, Side::SELL, 100, 10));
        engine.submitOrder(Order(2, Side::SELL, 101, 20));
        engine.submitOrder(Order(3, Side::SELL, 102, 30));
        engine.submitOrder(Order(4, Side::BUY, 105, 45));
        engine.waitUntilIdle();

        auto trades = engine.getTradeHistory();
        CHECK(trades.size() == 3, "expected 3 sweep trades");
        CHECK(trades[0].sellOrderId == 1 && trades[0].price == 100 && trades[0].quantity == 10, "sweep level 1");
        CHECK(trades[1].sellOrderId == 2 && trades[1].price == 101 && trades[1].quantity == 20, "sweep level 2");
        CHECK(trades[2].sellOrderId == 3 && trades[2].price == 102 && trades[2].quantity == 15, "sweep level 3 partial");
        CHECK(engine.getActiveOrderCount() == 1, "only partial order 3 should remain");
        CHECK(engine.getTotalRemainingQuantity() == 15, "order 3 should have 15 left");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testPartialFillsAndSweep\n";
}

void testCancelOrder()
{
    const std::string logPath = "test_cancel.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        engine.submitOrder(Order(1, Side::BUY, 100, 50));
        engine.waitUntilIdle();

        CHECK(engine.cancelOrder(1), "cancel existing order");
        CHECK(!engine.cancelOrder(1), "double cancel fails");
        CHECK(!engine.cancelOrder(999), "cancel nonexistent fails");
        CHECK(engine.getActiveOrderCount() == 0, "book should be empty");

        engine.submitOrder(Order(2, Side::SELL, 95, 50));
        engine.waitUntilIdle();
        CHECK(engine.getTradeCount() == 0, "cancelled order must not match");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testCancelOrder\n";
}

void testModifyOrder()
{
    const std::string logPath = "test_modify.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        engine.submitOrder(Order(1, Side::BUY, 100, 50));
        engine.submitOrder(Order(2, Side::BUY, 100, 50));
        engine.waitUntilIdle();

        // Reduce qty at same price -> should keep priority over order 2
        CHECK(engine.modifyOrder(1, 100, 30), "modify qty reduction");
        engine.submitOrder(Order(3, Side::SELL, 100, 30));
        engine.waitUntilIdle();

        auto trades = engine.getTradeHistory();
        CHECK(trades.size() == 1 && trades[0].buyOrderId == 1 && trades[0].quantity == 30,
              "qty reduction must preserve time priority");

        // Invalid modify must fail without deleting order 2
        CHECK(!engine.modifyOrder(2, 0, 50), "reject zero price modify");
        CHECK(!engine.modifyOrder(2, 100, -5), "reject negative qty modify");
        CHECK(engine.hasOrder(2), "order 2 must still exist after rejected modify");

        // Crossing modify should execute immediately
        engine.submitOrder(Order(4, Side::SELL, 105, 25));
        engine.waitUntilIdle();
        CHECK(engine.modifyOrder(4, 100, 25), "crossing modify succeeds");
        trades = engine.getTradeHistory();
        CHECK(trades.size() == 2 && trades[1].buyOrderId == 2 && trades[1].sellOrderId == 4,
              "crossing modify must match immediately");
        CHECK(engine.getTotalRemainingQuantity() == 25, "order 2 should have 25 left");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testModifyOrder\n";
}

void testInvalidAndDuplicateOrders()
{
    const std::string logPath = "test_invalid.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        CHECK(!engine.submitOrder(Order(-1, Side::BUY, 100, 10)), "negative id rejected");
        CHECK(!engine.submitOrder(Order(1, Side::BUY, 0, 10)), "zero price rejected");
        CHECK(!engine.submitOrder(Order(1, Side::BUY, 100, 0)), "zero qty rejected");
        CHECK(!engine.submitOrder(Order(1, Side::SELL, -10, 5)), "negative price rejected");
        CHECK(!engine.submitOrder(Order(1, Side::SELL, 100, -5)), "negative qty rejected");

        CHECK(engine.submitOrder(Order(42, Side::BUY, 100, 10)), "valid order accepted");
        CHECK(engine.submitOrder(Order(42, Side::SELL, 110, 10)), "queued duplicate accepted by queue");
        engine.waitUntilIdle();
        CHECK(engine.getActiveOrderCount() == 1, "duplicate active id must be rejected by book");
        CHECK(engine.getTotalRemainingQuantity() == 10, "only original order qty remains");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testInvalidAndDuplicateOrders\n";
}

void testMultiProducerConcurrencyAndConservation()
{
    const std::string logPath = "test_concurrent.log";
    std::remove(logPath.c_str());
    const int numProducers = 8;
    const int ordersPerProducer = 200;
    long long totalSubmittedQty = 0;

    {
        MatchingEngine engine(logPath, false);
        std::vector<std::thread> threads;
        std::vector<long long> threadQty(numProducers, 0);

        for (int p = 0; p < numProducers; ++p)
        {
            threads.emplace_back([&engine, &threadQty, p, ordersPerProducer]() {
                int baseId = 1 + p * ordersPerProducer;
                long long localSum = 0;
                for (int i = 0; i < ordersPerProducer; ++i)
                {
                    Side side = ((p + i) % 2 == 0) ? Side::BUY : Side::SELL;
                    int price = 95 + ((p * 7 + i * 3) % 15);
                    int qty = 1 + (i % 20);
                    localSum += qty;
                    engine.submitOrder(Order(baseId + i, side, price, qty));
                }
                threadQty[p] = localSum;
            });
        }

        for (auto& t : threads)
            t.join();

        engine.waitUntilIdle();

        for (long long q : threadQty)
            totalSubmittedQty += q;

        long long tradedQty = 0;
        for (const auto& trade : engine.getTradeHistory())
        {
            CHECK(trade.quantity > 0, "trade quantity must be positive");
            CHECK(trade.price > 0, "trade price must be positive");
            tradedQty += trade.quantity;
        }

        const long long remainingQty = engine.getTotalRemainingQuantity();
        // Conservation invariant: every unit traded removes 1 unit from BUY side and 1 from SELL side.
        CHECK(totalSubmittedQty == remainingQty + 2 * tradedQty,
              "quantity conservation invariant violated");
        CHECK(tradedQty > 0, "expected trades in concurrent stress test");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testMultiProducerConcurrencyAndConservation\n";
}

void testGracefulShutdownDrainsQueue()
{
    const std::string logPath = "test_drain.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        for (int i = 0; i < 50; ++i)
        {
            engine.submitOrder(Order(i * 2 + 1, Side::BUY, 100, 10));
            engine.submitOrder(Order(i * 2 + 2, Side::SELL, 100, 10));
        }
        // Immediately destroy without calling waitUntilIdle()
    }

    std::ifstream in(logPath);
    CHECK(in.is_open(), "drain log file should exist");
    int lineCount = 0;
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty())
            ++lineCount;
    }
    in.close();
    CHECK(lineCount == 50, "destructor must drain all 50 matched pairs");
    std::remove(logPath.c_str());
    std::cout << "[PASS] testGracefulShutdownDrainsQueue\n";
}
void testArrivalOrderAndLargeSnapshots()
{
    const std::string logPath = "test_arrival.log";
    std::remove(logPath.c_str());
    {
        MatchingEngine engine(logPath, false);
        // Construct taker first, submit it after the maker: execution is at 110.
        const Order delayed(1, Side::BUY, 120, 1);
        engine.submitOrder(Order(2, Side::SELL, 110, 1));
        engine.waitUntilIdle();
        engine.submitOrder(delayed);
        engine.waitUntilIdle();
        CHECK(engine.getTradeHistory().front().price == 110, "maker is determined by arrival");
        const Order later(3, Side::BUY, 100, 10);
        engine.submitOrder(Order(4, Side::BUY, 100, 10));
        engine.submitOrder(later);
        engine.submitOrder(Order(5, Side::SELL, 100, 10));
        engine.waitUntilIdle();
        CHECK(engine.getTradeHistory().back().buyOrderId == 4, "FIFO follows queue arrival");
        CHECK(engine.modifyOrder(3, 100, 20), "quantity increase resets priority");
        engine.submitOrder(Order(6, Side::BUY, 100, 5));
        engine.waitUntilIdle();
        CHECK(engine.modifyOrder(3, 100, 21), "second increase resets priority");
        engine.submitOrder(Order(7, Side::SELL, 100, 5));
        engine.waitUntilIdle();
        CHECK(engine.getTradeHistory().back().buyOrderId == 6, "increased order loses FIFO priority");
        const int max = std::numeric_limits<int>::max();
        engine.submitOrder(Order(8, Side::BUY, 99, max));
        engine.submitOrder(Order(9, Side::BUY, 99, max));
        engine.waitUntilIdle();
        CHECK(engine.getSnapshot().bids.back().totalQuantity == 2LL * max, "level sums use 64 bits");
        CHECK(!engine.submitOrder(Order(max, Side::BUY, 99, 1)), "reserved ID avoids overflow");
        CHECK(!engine.submitOrder(Order(10, static_cast<Side>(99), 99, 1)), "invalid side rejected");
        engine.stop();
        CHECK(!engine.submitOrder(Order(11, Side::BUY, 99, 1)), "submissions after stop rejected");
    }
    std::remove(logPath.c_str());
    std::cout << "[PASS] testArrivalOrderAndLargeSnapshots\n";
}

void testPersistentLogging()
{
    const std::string logPath = "test_persistent.log";
    std::remove(logPath.c_str());
    for (int i = 0; i < 2; ++i)
    {
        MatchingEngine engine(logPath, false);
        engine.submitOrder(Order(1, Side::BUY, 100, 1));
        engine.submitOrder(Order(2, Side::SELL, 100, 1));
        engine.waitUntilIdle();
    }
    std::ifstream in(logPath);
    std::string line;
    int count = 0;
    while (std::getline(in, line)) ++count;
    CHECK(count == 2, "restarting preserves earlier trades");
    in.close();
    std::remove(logPath.c_str());
    std::cout << "[PASS] testPersistentLogging\n";
}
} // namespace

int main()
{
    testBasicMatching();
    testPriceTimePriorityFIFO();
    testPartialFillsAndSweep();
    testCancelOrder();
    testModifyOrder();
    testInvalidAndDuplicateOrders();
    testMultiProducerConcurrencyAndConservation();
    testGracefulShutdownDrainsQueue();
    testArrivalOrderAndLargeSnapshots();
    testPersistentLogging();

    std::cout << "\nALL 10 TEST SUITES PASSED!\n";
    return 0;
}
