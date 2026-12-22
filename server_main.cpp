#include <csignal>
#include <iostream>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "MatchingEngine.h"
#include "Server.h"

namespace
{
HttpServer* gServer = nullptr;

void signalHandler(int)
{
    if (gServer != nullptr)
        gServer->requestStop();
}
} // namespace

int main(int argc, char* argv[])
{
    int port = 8080;
    std::string webDir = "web";
    std::string logFile = "trades.log";
    bool seed = true;

    try
    {
        for (int i = 1; i < argc; ++i)
        {
            std::string arg = argv[i];
            if (arg == "--port" && i + 1 < argc)
            {
                const std::string value = argv[++i];
                std::size_t used = 0;
                port = std::stoi(value, &used);
                if (used != value.size() || port < 1 || port > 65535)
                    throw std::invalid_argument("port must be between 1 and 65535");
            }
            else if (arg == "--web" && i + 1 < argc)
            {
                webDir = argv[++i];
            }
            else if (arg == "--log" && i + 1 < argc)
            {
                logFile = argv[++i];
            }
            else if (arg == "--no-seed")
            {
                seed = false;
            }
            else if (arg == "--help" || arg == "-h")
            {
                std::cout << "Usage: " << argv[0]
                          << " [--port <port>] [--web <dir>] [--log <file>] [--no-seed]\n";
                return 0;
            }
            else
            {
                throw std::invalid_argument("unknown option or missing value: " + arg);
            }
        }
        if (!std::filesystem::is_regular_file(std::filesystem::path(webDir) / "index.html"))
            throw std::invalid_argument("web directory must contain index.html: " + webDir);

        MatchingEngine engine(logFile, false);
        if (seed)
        {
            engine.submitOrder(Order(1, Side::BUY, 105, 100));
            engine.submitOrder(Order(2, Side::BUY, 104, 50));
            engine.submitOrder(Order(3, Side::SELL, 103, 70));
            engine.submitOrder(Order(4, Side::SELL, 106, 20));
            engine.submitOrder(Order(5, Side::SELL, 105, 50));
            engine.submitOrder(Order(6, Side::BUY, 103, 80));
            engine.submitOrder(Order(7, Side::BUY, 102, 120));
            engine.submitOrder(Order(8, Side::BUY, 101, 60));
            engine.submitOrder(Order(9, Side::SELL, 107, 45));
            engine.submitOrder(Order(10, Side::SELL, 108, 90));
            engine.submitOrder(Order(11, Side::SELL, 109, 110));
            engine.waitUntilIdle();
        }

        HttpServer server(engine, port, webDir);
        gServer = &server;
        std::signal(SIGINT, signalHandler);
        std::signal(SIGTERM, signalHandler);

        const bool ok = server.start();
        gServer = nullptr;
        return ok ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
