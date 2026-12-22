#ifndef MATCHINGENGINE_H
#define MATCHINGENGINE_H

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Logger.h"
#include "OrderBook.h"
#include "ThreadSafeQueue.h"
#include "Trade.h"

struct PriceLevelSnapshot
{
    int price = 0;
    long long totalQuantity = 0;
    int orderCount = 0;
    std::vector<Order> orders;
};

struct BookSnapshot
{
    std::vector<PriceLevelSnapshot> bids;
    std::vector<PriceLevelSnapshot> asks;
    std::vector<Order> activeOrders;
    std::vector<Trade> trades;
    int bestBid = 0;
    int bestAsk = 0;
    int lastPrice = 0;
    int lastQty = 0;
    long long totalVolume = 0;
    long long totalRemainingQty = 0;
    std::size_t activeOrderCount = 0;
    std::size_t tradeCount = 0;
    int nextSuggestedOrderId = 1;
};

class MatchingEngine
{
private:
    OrderBook orderBook;
    ThreadSafeQueue<Order> orderQueue;
    std::thread consumerThread;
    std::atomic<bool> running{false};
    std::atomic<int> highestOrderId{0};

    mutable std::mutex bookMutex;
    std::vector<Trade> tradeHistory;
    Logger logger;
    bool verbose = true;

    std::mutex stateMutex;
    std::condition_variable idleCv;
    std::size_t pendingOrders = 0;

    void consumer();
    void matchOrdersLocked();
    void processOrder(const Order& order);
    void trackOrderId(int orderId);

public:
    explicit MatchingEngine(const std::string& logFile = "trades.log", bool verbose = true);
    ~MatchingEngine();

    MatchingEngine(const MatchingEngine&) = delete;
    MatchingEngine& operator=(const MatchingEngine&) = delete;
    MatchingEngine(MatchingEngine&&) = delete;
    MatchingEngine& operator=(MatchingEngine&&) = delete;

    // Thread-safe producer entry point. Returns false for invalid orders or after shutdown.
    bool submitOrder(const Order& order);

    // Blocks until all currently submitted orders have been processed by the consumer thread.
    void waitUntilIdle();

    // Stops accepting new orders, drains queued orders, and joins the consumer thread.
    void stop();

    // Thread-safe order management operations on the live order book.
    // Call waitUntilIdle() first if modifying/cancelling an order that was just submitted.
    bool cancelOrder(int orderId);
    bool modifyOrder(int orderId, int newPrice, int newQty);

    void setVerbose(bool enabled);
    void printOrderBook() const;
    void printTradeHistory() const;

    std::vector<Trade> getTradeHistory() const;
    BookSnapshot getSnapshot() const;
    void reset();
    int getNextSuggestedOrderId() const;
    std::size_t getActiveOrderCount() const;
    std::size_t getTradeCount() const;
    long long getTotalRemainingQuantity() const;
    bool hasOrder(int orderId) const;
    std::string getLogFilePath() const;
    std::string readTradeLog() const;
};

#endif
