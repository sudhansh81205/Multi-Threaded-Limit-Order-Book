#ifndef ORDERBOOK_H
#define ORDERBOOK_H

#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <unordered_map>

#include "Order.h"
#include "OrderLocation.h"

class OrderBook
{
public:
    std::map<int, std::deque<Order>, std::greater<int>> buyBook;
    std::map<int, std::deque<Order>> sellBook;
    std::unordered_map<int, OrderLocation> orderIndex;

    bool addOrder(const Order& order);
    void printOrderBook() const;
    bool cancelOrder(int orderId);
    bool hasOrder(int orderId) const;
    std::size_t activeOrderCount() const;
    long long totalRemainingQuantity() const;
    bool getOrderLocation(int orderId, OrderLocation& loc) const;
};

#endif
