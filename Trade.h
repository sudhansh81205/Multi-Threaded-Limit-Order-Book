#ifndef TRADE_H
#define TRADE_H

#include <chrono>

class Trade
{
public:
    int buyOrderId;
    int sellOrderId;
    int price;
    int quantity;
    long long timestamp;

    Trade(int buyId, int sellId, int p, int q)
        : buyOrderId(buyId),
          sellOrderId(sellId),
          price(p),
          quantity(q),
          timestamp(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count())
    {
    }
};

#endif
