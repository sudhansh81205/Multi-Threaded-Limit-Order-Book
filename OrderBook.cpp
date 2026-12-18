#include "OrderBook.h"

#include <iostream>

void OrderBook::printOrderBook() const
{
    std::cout << "\n===== ORDER BOOK =====\n";

    std::cout << "\nSELL ORDERS (asks, best lowest first)\n";
    if (sellBook.empty())
    {
        std::cout << "  (empty)\n";
    }
    else
    {
        for (const auto& level : sellBook)
        {
            std::cout << "  Price: " << level.first << " -> ";
            for (const auto& order : level.second)
            {
                std::cout << "[ID:" << order.id << " Qty:" << order.quantity << "] ";
            }
            std::cout << '\n';
        }
    }

    std::cout << "\nBUY ORDERS (bids, best highest first)\n";
    if (buyBook.empty())
    {
        std::cout << "  (empty)\n";
    }
    else
    {
        for (const auto& level : buyBook)
        {
            std::cout << "  Price: " << level.first << " -> ";
            for (const auto& order : level.second)
            {
                std::cout << "[ID:" << order.id << " Qty:" << order.quantity << "] ";
            }
            std::cout << '\n';
        }
    }

    std::cout << "======================\n";
}

bool OrderBook::addOrder(const Order& order)
{
    if (order.price <= 0 || order.quantity <= 0)
        return false;

    if (orderIndex.find(order.id) != orderIndex.end())
        return false;

    if (order.side == Side::BUY)
        buyBook[order.price].push_back(order);
    else
        sellBook[order.price].push_back(order);

    orderIndex[order.id] = {order.side, order.price};
    return true;
}

bool OrderBook::cancelOrder(int orderId)
{
    auto it = orderIndex.find(orderId);
    if (it == orderIndex.end())
        return false;

    OrderLocation location = it->second;

    if (location.side == Side::BUY)
    {
        auto levelIt = buyBook.find(location.price);
        if (levelIt == buyBook.end())
        {
            orderIndex.erase(it);
            return false;
        }

        auto& orders = levelIt->second;
        for (auto itr = orders.begin(); itr != orders.end(); ++itr)
        {
            if (itr->id == orderId)
            {
                orders.erase(itr);
                if (orders.empty())
                    buyBook.erase(levelIt);
                orderIndex.erase(it);
                return true;
            }
        }
    }
    else
    {
        auto levelIt = sellBook.find(location.price);
        if (levelIt == sellBook.end())
        {
            orderIndex.erase(it);
            return false;
        }

        auto& orders = levelIt->second;
        for (auto itr = orders.begin(); itr != orders.end(); ++itr)
        {
            if (itr->id == orderId)
            {
                orders.erase(itr);
                if (orders.empty())
                    sellBook.erase(levelIt);
                orderIndex.erase(it);
                return true;
            }
        }
    }

    orderIndex.erase(it);
    return false;
}

bool OrderBook::hasOrder(int orderId) const
{
    return orderIndex.find(orderId) != orderIndex.end();
}

std::size_t OrderBook::activeOrderCount() const
{
    return orderIndex.size();
}

long long OrderBook::totalRemainingQuantity() const
{
    long long total = 0;
    for (const auto& level : buyBook)
    {
        for (const auto& order : level.second)
            total += order.quantity;
    }
    for (const auto& level : sellBook)
    {
        for (const auto& order : level.second)
            total += order.quantity;
    }
    return total;
}

bool OrderBook::getOrderLocation(int orderId, OrderLocation& loc) const
{
    auto it = orderIndex.find(orderId);
    if (it == orderIndex.end())
        return false;
    loc = it->second;
    return true;
}
