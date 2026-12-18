#ifndef ORDER_H
#define ORDER_H

#include <atomic>
#include <chrono>
#include <cstdint>

enum class Side
{
    BUY,
    SELL
};

class Order
{
public:
    int id = 0;
    Side side = Side::BUY;
    int price = 0;
    int quantity = 0;
    long long timestamp = 0;
    uint64_t sequence = 0;

    Order() = default;

    Order(int id, Side s, int p, int q)
        : id(id),
          side(s),
          price(p),
          quantity(q),
          timestamp(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count()),
          sequence(nextSequence.fetch_add(1, std::memory_order_relaxed))
    {
    }

private:
    inline static std::atomic<uint64_t> nextSequence{1};
};

#endif
