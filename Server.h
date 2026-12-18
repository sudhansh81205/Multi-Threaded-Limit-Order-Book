#ifndef SERVER_H
#define SERVER_H

#include <atomic>
#include <cstdint>
#include <string>

#include "MatchingEngine.h"

class HttpServer
{
private:
    MatchingEngine& engine;
    int port;
    std::string webDir;
    std::atomic<bool> running{false};
    std::intptr_t listenSocketHandle = -1;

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
};

#endif
