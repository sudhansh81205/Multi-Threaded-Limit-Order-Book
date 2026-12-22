#include "MatchingEngine.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

MatchingEngine::MatchingEngine(const std::string& logFile, bool verbose)
    : running(true), logger(logFile), verbose(verbose)
{
    consumerThread = std::thread(&MatchingEngine::consumer, this);
}

MatchingEngine::~MatchingEngine()
{
    stop();
}

void MatchingEngine::stop()
{
    bool expected = true;
    if (running.compare_exchange_strong(expected, false))
    {
        orderQueue.shutdown();
    }

    if (consumerThread.joinable())
    {
        consumerThread.join();
    }
}

void MatchingEngine::trackOrderId(int orderId)
{
    int prev = highestOrderId.load(std::memory_order_relaxed);
    while (orderId > prev &&
           !highestOrderId.compare_exchange_weak(prev, orderId, std::memory_order_relaxed))
    {
    }
}

bool MatchingEngine::submitOrder(const Order& order)
{
    if (order.id < 0 || order.id == std::numeric_limits<int>::max() ||
        (order.side != Side::BUY && order.side != Side::SELL) ||
        order.price <= 0 || order.quantity <= 0)
        return false;

    if (!running.load(std::memory_order_acquire))
        return false;

    trackOrderId(order.id);

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        ++pendingOrders;
    }

    if (!orderQueue.push(order))
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (pendingOrders > 0)
            --pendingOrders;
        if (pendingOrders == 0)
            idleCv.notify_all();
        return false;
    }

    return true;
}

void MatchingEngine::waitUntilIdle()
{
    std::unique_lock<std::mutex> lock(stateMutex);
    idleCv.wait(lock, [this] { return pendingOrders == 0; });
}

void MatchingEngine::consumer()
{
    Order order;
    while (orderQueue.pop(order))
    {
        processOrder(order);

        std::lock_guard<std::mutex> lock(stateMutex);
        if (pendingOrders > 0)
            --pendingOrders;
        if (pendingOrders == 0)
            idleCv.notify_all();
    }
}

void MatchingEngine::processOrder(const Order& order)
{
    std::lock_guard<std::mutex> lock(bookMutex);

    // Assign priority in consumer arrival order, never from caller construction time.
    const Order accepted(order.id, order.side, order.price, order.quantity);
    if (!orderBook.addOrder(accepted))
    {
        if (verbose)
        {
            std::cout << "[REJECTED] Order ID:" << order.id
                      << " (duplicate active ID or invalid parameters)\n";
        }
        return;
    }

    matchOrdersLocked();

    if (verbose)
    {
        orderBook.printOrderBook();
    }
}

void MatchingEngine::matchOrdersLocked()
{
    while (!orderBook.buyBook.empty() && !orderBook.sellBook.empty())
    {
        auto buyIt = orderBook.buyBook.begin();
        auto sellIt = orderBook.sellBook.begin();

        Order& buyOrder = buyIt->second.front();
        Order& sellOrder = sellIt->second.front();

        // No trade possible when best bid < best ask.
        if (buyOrder.price < sellOrder.price)
            break;

        const int tradeQty = std::min(buyOrder.quantity, sellOrder.quantity);

        // Price-time priority: trade executes at the resting (earlier) order's price.
        const bool buyIsResting = (buyOrder.sequence < sellOrder.sequence);
        const int tradePrice = buyIsResting ? buyOrder.price : sellOrder.price;

        tradeHistory.emplace_back(buyOrder.id, sellOrder.id, tradePrice, tradeQty);

        logger.log(
            "BUY_ID=" + std::to_string(buyOrder.id) +
            " SELL_ID=" + std::to_string(sellOrder.id) +
            " PRICE=" + std::to_string(tradePrice) +
            " QTY=" + std::to_string(tradeQty));

        if (verbose)
        {
            std::cout << "\n[TRADE EXECUTED] BuyID:" << buyOrder.id
                      << " SellID:" << sellOrder.id
                      << " Price:" << tradePrice
                      << " Qty:" << tradeQty << '\n';
        }

        buyOrder.quantity -= tradeQty;
        sellOrder.quantity -= tradeQty;

        if (buyOrder.quantity == 0)
        {
            const int completedId = buyOrder.id;
            buyIt->second.pop_front();
            orderBook.orderIndex.erase(completedId);
            if (buyIt->second.empty())
                orderBook.buyBook.erase(buyIt);
        }

        if (sellOrder.quantity == 0)
        {
            const int completedId = sellOrder.id;
            sellIt->second.pop_front();
            orderBook.orderIndex.erase(completedId);
            if (sellIt->second.empty())
                orderBook.sellBook.erase(sellIt);
        }
    }
}

void MatchingEngine::printOrderBook() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    orderBook.printOrderBook();
}

void MatchingEngine::printTradeHistory() const
{
    std::lock_guard<std::mutex> lock(bookMutex);

    std::cout << "\n========== TRADE HISTORY (" << tradeHistory.size() << ") ==========\n";
    if (tradeHistory.empty())
    {
        std::cout << "  (no trades executed)\n";
    }
    else
    {
        for (const auto& trade : tradeHistory)
        {
            std::cout << "  Buy Order ID : " << trade.buyOrderId << '\n'
                      << "  Sell Order ID: " << trade.sellOrderId << '\n'
                      << "  Price        : " << trade.price << '\n'
                      << "  Quantity     : " << trade.quantity << '\n'
                      << "  -----------------------------\n";
        }
    }
    std::cout << "=======================================\n";
}

bool MatchingEngine::cancelOrder(int orderId)
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return orderBook.cancelOrder(orderId);
}

bool MatchingEngine::modifyOrder(int orderId, int newPrice, int newQty)
{
    if (newPrice <= 0 || newQty <= 0)
        return false;

    std::lock_guard<std::mutex> lock(bookMutex);

    auto idxIt = orderBook.orderIndex.find(orderId);
    if (idxIt == orderBook.orderIndex.end())
        return false;

    const OrderLocation loc = idxIt->second;
    std::deque<Order>* orders = nullptr;

    if (loc.side == Side::BUY)
    {
        auto levelIt = orderBook.buyBook.find(loc.price);
        if (levelIt == orderBook.buyBook.end())
            return false;
        orders = &levelIt->second;
    }
    else
    {
        auto levelIt = orderBook.sellBook.find(loc.price);
        if (levelIt == orderBook.sellBook.end())
            return false;
        orders = &levelIt->second;
    }

    for (auto& order : *orders)
    {
        if (order.id == orderId)
        {
            // Reducing quantity at the same price preserves FIFO time priority.
            if (newPrice == order.price && newQty <= order.quantity)
            {
                order.quantity = newQty;
                return true;
            }

            // Price change or quantity increase resets time priority atomically.
            const Side side = order.side;
            orderBook.cancelOrder(orderId);
            orderBook.addOrder(Order(orderId, side, newPrice, newQty));
            matchOrdersLocked();
            return true;
        }
    }

    return false;
}

void MatchingEngine::setVerbose(bool enabled)
{
    std::lock_guard<std::mutex> lock(bookMutex);
    verbose = enabled;
}

std::vector<Trade> MatchingEngine::getTradeHistory() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return tradeHistory;
}

BookSnapshot MatchingEngine::getSnapshot() const
{
    std::lock_guard<std::mutex> lock(bookMutex);

    BookSnapshot snap;

    for (const auto& level : orderBook.buyBook)
    {
        PriceLevelSnapshot pls;
        pls.price = level.first;
        pls.orderCount = static_cast<int>(level.second.size());
        for (const auto& order : level.second)
        {
            pls.totalQuantity += order.quantity;
            pls.orders.push_back(order);
            snap.activeOrders.push_back(order);
            snap.totalRemainingQty += order.quantity;
        }
        snap.bids.push_back(std::move(pls));
    }

    for (const auto& level : orderBook.sellBook)
    {
        PriceLevelSnapshot pls;
        pls.price = level.first;
        pls.orderCount = static_cast<int>(level.second.size());
        for (const auto& order : level.second)
        {
            pls.totalQuantity += order.quantity;
            pls.orders.push_back(order);
            snap.activeOrders.push_back(order);
            snap.totalRemainingQty += order.quantity;
        }
        snap.asks.push_back(std::move(pls));
    }

    if (!snap.bids.empty())
        snap.bestBid = snap.bids.front().price;
    if (!snap.asks.empty())
        snap.bestAsk = snap.asks.front().price;

    std::sort(snap.activeOrders.begin(), snap.activeOrders.end(),
              [](const Order& a, const Order& b) { return a.sequence < b.sequence; });

    snap.trades = tradeHistory;
    snap.tradeCount = tradeHistory.size();
    snap.activeOrderCount = orderBook.activeOrderCount();
    snap.nextSuggestedOrderId = highestOrderId.load(std::memory_order_relaxed) + 1;

    for (const auto& trade : tradeHistory)
    {
        snap.totalVolume += trade.quantity;
    }

    if (!tradeHistory.empty())
    {
        snap.lastPrice = tradeHistory.back().price;
        snap.lastQty = tradeHistory.back().quantity;
    }

    return snap;
}

void MatchingEngine::reset()
{
    waitUntilIdle();
    std::lock_guard<std::mutex> lock(bookMutex);
    orderBook.buyBook.clear();
    orderBook.sellBook.clear();
    orderBook.orderIndex.clear();
    tradeHistory.clear();
    highestOrderId.store(0, std::memory_order_relaxed);
    logger.log("--- ENGINE RESET ---");
}

int MatchingEngine::getNextSuggestedOrderId() const
{
    return highestOrderId.load(std::memory_order_relaxed) + 1;
}

std::string MatchingEngine::readTradeLog() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    std::ifstream in(logger.getFilePath(), std::ios::in);
    if (!in.is_open())
        return "";

    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

std::size_t MatchingEngine::getActiveOrderCount() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return orderBook.activeOrderCount();
}

std::size_t MatchingEngine::getTradeCount() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return tradeHistory.size();
}

long long MatchingEngine::getTotalRemainingQuantity() const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return orderBook.totalRemainingQuantity();
}

bool MatchingEngine::hasOrder(int orderId) const
{
    std::lock_guard<std::mutex> lock(bookMutex);
    return orderBook.hasOrder(orderId);
}

std::string MatchingEngine::getLogFilePath() const
{
    return logger.getFilePath();
}
