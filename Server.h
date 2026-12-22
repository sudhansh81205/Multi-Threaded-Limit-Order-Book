#ifndef SERVER_H
#define SERVER_H

#include <atomic>
#include <cstdint>
#include <csignal>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>

#include "MatchingEngine.h"

class HttpServer
{
private:
    MatchingEngine& engine;
    int port;
    std::string webDir;
    std::atomic<bool> running{false};
    volatile std::sig_atomic_t stopRequested = 0;
    std::mutex apiMutex;
    std::mutex clientsMutex;
    std::condition_variable clientsCv;
    std::deque<std::intptr_t> clients;

    void handleClient(std::intptr_t clientSocket);
    std::string buildStateJson() const;
    std::string handleApiRequest(const std::string& method,
                                 const std::string& path,
                                 const std::string& body,
                                 int& statusCode,
                                 std::string& contentType);
    std::string handleStaticRequest(const std::string& path,
                                    int& statusCode,
                                    std::string& contentType) const;
    void seedDemoOrders();

public:
    HttpServer(MatchingEngine& engine, int port, std::string webDir);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    // Blocks until stop() is called. Returns false if binding/listening fails.
    bool start();
    void stop();
    // Signal handlers may only set this flag; the accept loop polls it.
    void requestStop() noexcept { stopRequested = 1; }
};

#endif
