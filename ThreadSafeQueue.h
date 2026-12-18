#ifndef THREADSAFEQUEUE_H
#define THREADSAFEQUEUE_H

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <queue>
#include <utility>

template <typename T>
class ThreadSafeQueue
{
private:
    std::queue<T> q;
    mutable std::mutex mtx;
    std::condition_variable cv;
    bool closed = false;

public:
    bool push(const T& item)
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            if (closed)
                return false;
            q.push(item);
        }
        cv.notify_one();
        return true;
    }

    bool push(T&& item)
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            if (closed)
                return false;
            q.push(std::move(item));
        }
        cv.notify_one();
        return true;
    }

    // Blocks until an item is available or the queue is shut down and drained.
    // Returns false only when the queue is closed and empty.
    bool pop(T& item)
    {
        std::unique_lock<std::mutex> lock(mtx);
        cv.wait(lock, [this] { return !q.empty() || closed; });

        if (q.empty())
            return false;

        item = std::move(q.front());
        q.pop();
        return true;
    }

    void shutdown()
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            closed = true;
        }
        cv.notify_all();
    }

    bool empty() const
    {
        std::lock_guard<std::mutex> lock(mtx);
        return q.empty();
    }

    std::size_t size() const
    {
        std::lock_guard<std::mutex> lock(mtx);
        return q.size();
    }
};

#endif
