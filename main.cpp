#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "MatchingEngine.h"

namespace
{
void printHelp()
{
    std::cout << "\nCommands:\n"
              << "  buy <id> <price> <qty>       Submit a BUY limit order\n"
              << "  sell <id> <price> <qty>      Submit a SELL limit order\n"
              << "  cancel <id>                  Cancel an active order\n"
              << "  modify <id> <price> <qty>    Modify an active order\n"
              << "  book                         Print the current order book\n"
              << "  trades                       Print executed trade history\n"
              << "  help                         Show this help message\n"
              << "  quit                         Exit interactive mode\n\n";
}

void runInteractive(MatchingEngine& engine)
{
    std::cout << "Multi-Threaded Limit Order Book (Interactive Mode)\n"
              << "Logging trades to: " << engine.getLogFilePath() << '\n';
    printHelp();

    std::string line;
    while (true)
    {
        std::cout << "lob> " << std::flush;
        if (!std::getline(std::cin, line))
            break;

        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd))
            continue;

        if (cmd == "quit" || cmd == "exit")
        {
            break;
        }
        else if (cmd == "help")
        {
            printHelp();
        }
        else if (cmd == "book")
        {
            engine.waitUntilIdle();
            engine.printOrderBook();
        }
        else if (cmd == "trades")
        {
            engine.waitUntilIdle();
            engine.printTradeHistory();
        }
        else if (cmd == "buy" || cmd == "sell")
        {
            int id = 0;
            int price = 0;
            int qty = 0;
            if (!(iss >> id >> price >> qty))
            {
                std::cout << "Usage: " << cmd << " <id> <price> <qty>\n";
                continue;
            }
            Side side = (cmd == "buy") ? Side::BUY : Side::SELL;
            if (engine.submitOrder(Order(id, side, price, qty)))
            {
                engine.waitUntilIdle();
            }
            else
            {
                std::cout << "Rejected invalid order (id>=0, price>0, qty>0).\n";
            }
        }
        else if (cmd == "cancel")
        {
            int id = 0;
            if (!(iss >> id))
            {
                std::cout << "Usage: cancel <id>\n";
                continue;
            }
            engine.waitUntilIdle();
            std::cout << (engine.cancelOrder(id) ? "Order cancelled.\n" : "Order not found.\n");
        }
        else if (cmd == "modify")
        {
            int id = 0;
            int newPrice = 0;
            int newQty = 0;
            if (!(iss >> id >> newPrice >> newQty))
            {
                std::cout << "Usage: modify <id> <price> <qty>\n";
                continue;
            }
            engine.waitUntilIdle();
            std::cout << (engine.modifyOrder(id, newPrice, newQty)
                              ? "Order modified.\n"
                              : "Order not found or invalid parameters.\n");
        }
        else
        {
            std::cout << "Unknown command '" << cmd << "'. Type 'help' for commands.\n";
        }
    }

    engine.waitUntilIdle();
    engine.printTradeHistory();
}

void runDemo(MatchingEngine& engine)
{
    std::cout << "=== Multi-Threaded Limit Order Book Demo ===\n";
    std::cout << "Trade log file: " << engine.getLogFilePath() << "\n\n";

    std::cout << "--- Phase 1: Initial Limit Orders & Matching ---\n";
    engine.submitOrder(Order(1, Side::BUY, 105, 100));
    engine.submitOrder(Order(2, Side::BUY, 104, 50));
    engine.submitOrder(Order(3, Side::SELL, 103, 70));
    engine.submitOrder(Order(4, Side::SELL, 106, 20));
    engine.submitOrder(Order(5, Side::SELL, 105, 50));
    engine.waitUntilIdle();

    std::cout << "\n--- Phase 2: Order Modification & Cancellation ---\n";
    // Order 4 is resting SELL at 106 qty 20; modify to cross BUY order 2 at 104.
    std::cout << "Modifying Order 4 to Price:104 Qty:20 -> "
              << (engine.modifyOrder(4, 104, 20) ? "OK" : "FAILED") << '\n';
    // Cancel remaining BUY order 2 at 104.
    std::cout << "Cancelling Order 2 -> "
              << (engine.cancelOrder(2) ? "OK" : "FAILED") << '\n';

    std::cout << "\n--- Phase 3: Multi-Producer Concurrent Submissions ---\n";
    engine.setVerbose(false);
    std::vector<std::thread> producers;
    const int numProducers = 4;
    const int ordersPerProducer = 25;

    for (int p = 0; p < numProducers; ++p)
    {
        producers.emplace_back([&engine, p, ordersPerProducer]() {
            const int baseId = 1000 + p * 100;
            for (int i = 0; i < ordersPerProducer; ++i)
            {
                Side side = ((p + i) % 2 == 0) ? Side::BUY : Side::SELL;
                int price = 100 + ((p * 3 + i) % 10);
                int qty = 5 + (i % 6) * 5;
                engine.submitOrder(Order(baseId + i, side, price, qty));
            }
        });
    }

    for (auto& t : producers)
        t.join();

    engine.waitUntilIdle();
    engine.printOrderBook();
    engine.printTradeHistory();

    std::cout << "\nSummary:\n"
              << "  Active orders remaining : " << engine.getActiveOrderCount() << '\n'
              << "  Total remaining quantity: " << engine.getTotalRemainingQuantity() << '\n'
              << "  Total trades executed   : " << engine.getTradeCount() << '\n'
              << "  Log written to          : " << engine.getLogFilePath() << '\n';
    std::cout << "\nTip: Run with --interactive (or -i) for live CLI order entry.\n";
}
} // namespace

int main(int argc, char* argv[])
{
    bool interactive = false;
    std::string logFile = "trades.log";

    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--interactive" || arg == "-i")
        {
            interactive = true;
        }
        else if (arg == "--log" && i + 1 < argc)
        {
            logFile = argv[++i];
        }
        else if (arg == "--help" || arg == "-h")
        {
            std::cout << "Usage: " << argv[0] << " [--interactive|-i] [--log <file>]\n";
            return 0;
        }
    }

    MatchingEngine engine(logFile, true);
    if (interactive)
        runInteractive(engine);
    else
        runDemo(engine);

    return 0;
}
