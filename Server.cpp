#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#endif

#include "Server.h"
#include "JsonObject.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <charconv>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <thread>
#include <vector>

namespace
{
#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;
void closeNativeSocket(NativeSocket s)
{
    closesocket(s);
}
#else
using NativeSocket = int;
constexpr NativeSocket kInvalidSocket = -1;
void closeNativeSocket(NativeSocket s)
{
    close(s);
}
#endif

std::string jsonEscape(const std::string& input)
{
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

std::string trim(const std::string& s)
{
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
        ++start;
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        --end;
    return s.substr(start, end - start);
}

std::string toUpper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string toLower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string getMimeType(const std::string& path)
{
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos)
        return "application/octet-stream";
    const std::string ext = toLower(path.substr(dot));
    if (ext == ".html" || ext == ".htm")
        return "text/html; charset=utf-8";
    if (ext == ".css")
        return "text/css; charset=utf-8";
    if (ext == ".js")
        return "application/javascript; charset=utf-8";
    if (ext == ".json")
        return "application/json; charset=utf-8";
    if (ext == ".svg")
        return "image/svg+xml";
    if (ext == ".png")
        return "image/png";
    if (ext == ".ico")
        return "image/x-icon";
    if (ext == ".txt" || ext == ".log")
        return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

std::string statusText(int code)
{
    switch (code)
    {
    case 200:
        return "OK";
    case 204:
        return "No Content";
    case 400:
        return "Bad Request";
    case 413:
        return "Payload Too Large";
    case 503:
        return "Service Unavailable";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 500:
        return "Internal Server Error";
    default:
        return "OK";
    }
}

void sendAll(NativeSocket sock, const std::string& data)
{
    std::size_t totalSent = 0;
    while (totalSent < data.size())
    {
#ifdef _WIN32
        int chunk = static_cast<int>(std::min<std::size_t>(data.size() - totalSent, 65536));
        int sent = send(sock, data.data() + totalSent, chunk, 0);
#else
        ssize_t sent = send(sock, data.data() + totalSent, data.size() - totalSent, MSG_NOSIGNAL);
#endif
        if (sent <= 0)
            break;
        totalSent += static_cast<std::size_t>(sent);
    }
}

std::string makeHttpResponse(int statusCode,
                             const std::string& contentType,
                             const std::string& body)
{
    std::ostringstream oss;
    oss << "HTTP/1.1 " << statusCode << ' ' << statusText(statusCode) << "\r\n"
        << "Content-Type: " << contentType << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Cache-Control: no-cache\r\n"
        << "Connection: close\r\n\r\n"
        << body;
    return oss.str();
}

void appendPriceLevelsJson(std::ostringstream& oss, const std::vector<PriceLevelSnapshot>& levels)
{
    oss << '[';
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        if (i > 0)
            oss << ',';
        const auto& lvl = levels[i];
        oss << "{\"price\":" << lvl.price
            << ",\"totalQuantity\":" << lvl.totalQuantity
            << ",\"orderCount\":" << lvl.orderCount
            << ",\"orderIds\":[";
        for (std::size_t j = 0; j < lvl.orders.size(); ++j)
        {
            if (j > 0)
                oss << ',';
            oss << lvl.orders[j].id;
        }
        oss << "]}";
    }
    oss << ']';
}
} // namespace

HttpServer::HttpServer(MatchingEngine& engine, int port, std::string webDir)
    : engine(engine), port(port), webDir(std::move(webDir))
{
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
}

HttpServer::~HttpServer()
{
    stop();
#ifdef _WIN32
    WSACleanup();
#endif
}

void HttpServer::seedDemoOrders()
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

std::string HttpServer::buildStateJson() const
{
    const BookSnapshot snap = engine.getSnapshot();
    const bool hasSpread = (snap.bestBid > 0 && snap.bestAsk > 0);
    const int spread = hasSpread ? (snap.bestAsk - snap.bestBid) : 0;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{\"bestBid\":" << snap.bestBid
        << ",\"bestAsk\":" << snap.bestAsk
        << ",\"spread\":";
    if (hasSpread)
        oss << spread;
    else
        oss << "null";
    oss << ",\"midPrice\":";
    if (hasSpread)
        oss << (snap.bestBid / 2.0 + snap.bestAsk / 2.0);
    else
        oss << "null";

    oss << ",\"lastPrice\":" << snap.lastPrice
        << ",\"lastQty\":" << snap.lastQty
        << ",\"totalVolume\":" << snap.totalVolume
        << ",\"totalRemainingQty\":" << snap.totalRemainingQty
        << ",\"activeOrderCount\":" << snap.activeOrderCount
        << ",\"tradeCount\":" << snap.tradeCount
        << ",\"nextSuggestedOrderId\":" << snap.nextSuggestedOrderId
        << ",\"logFile\":\"" << jsonEscape(engine.getLogFilePath()) << "\"";

    oss << ",\"bids\":";
    appendPriceLevelsJson(oss, snap.bids);
    oss << ",\"asks\":";
    appendPriceLevelsJson(oss, snap.asks);

    oss << ",\"activeOrders\":[";
    for (std::size_t i = 0; i < snap.activeOrders.size(); ++i)
    {
        if (i > 0)
            oss << ',';
        const auto& o = snap.activeOrders[i];
        oss << "{\"id\":" << o.id
            << ",\"side\":\"" << (o.side == Side::BUY ? "BUY" : "SELL") << "\""
            << ",\"price\":" << o.price
            << ",\"quantity\":" << o.quantity
            << ",\"sequence\":" << o.sequence
            << ",\"timestamp\":" << o.timestamp << '}';
    }
    oss << ']';

    // Send newest trades first (cap at latest 250 for snappy UI updates).
    oss << ",\"trades\":[";
    const std::size_t maxTrades = 250;
    const std::size_t count = std::min(snap.trades.size(), maxTrades);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (i > 0)
            oss << ',';
        const auto& t = snap.trades[snap.trades.size() - 1 - i];
        oss << "{\"buyOrderId\":" << t.buyOrderId
            << ",\"sellOrderId\":" << t.sellOrderId
            << ",\"price\":" << t.price
            << ",\"quantity\":" << t.quantity
            << ",\"timestamp\":" << t.timestamp << '}';
    }
    oss << "]}";
    return oss.str();
}

std::string HttpServer::handleApiRequest(const std::string& method,
                                         const std::string& path,
                                         const std::string& body,
                                         int& statusCode,
                                         std::string& contentType)
{
    // Serialize complete API operations, including check/submit, reset and demo seeding.
    std::lock_guard<std::mutex> lock(apiMutex);
    contentType = "application/json; charset=utf-8";
    JsonObject payload;
    if (method == "POST" && !payload.parse(body))
    {
        statusCode = 400;
        return R"({"ok":false,"error":"Expected a flat JSON object with strings and 32-bit integers"})";
    }

    if (method == "OPTIONS")
    {
        statusCode = 204;
        return "";
    }

    if (path == "/api/state" && method == "GET")
    {
        statusCode = 200;
        return buildStateJson();
    }

    if (path == "/api/log" && method == "GET")
    {
        statusCode = 200;
        contentType = "text/plain; charset=utf-8";
        return engine.readTradeLog();
    }

    if (path == "/api/orders" && method == "POST")
    {
        int id = 0;
        int price = 0;
        int quantity = 0;
        std::string sideStr;

        if (payload.contains("id") && (!payload.getInt("id", id) || id < 0))
        {
            statusCode = 400;
            return R"({"ok":false,"error":"Order ID must be a non-negative integer; 0 selects an automatic ID"})";
        }
        if (!payload.getString("side", sideStr) ||
            !payload.getInt("price", price) ||
            !payload.getInt("quantity", quantity))
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Required fields: side (BUY|SELL), price, quantity\"}";
        }

        sideStr = toUpper(trim(sideStr));
        Side side;
        if (sideStr == "BUY")
            side = Side::BUY;
        else if (sideStr == "SELL")
            side = Side::SELL;
        else
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Invalid side; expected BUY or SELL\"}";
        }

        if (price <= 0 || quantity <= 0)
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Price and quantity must be positive integers\"}";
        }

        if (id == 0)
            id = engine.getNextSuggestedOrderId();
        if (id == std::numeric_limits<int>::max())
        {
            statusCode = 400;
            return R"({"ok":false,"error":"Order ID range exhausted; reset the book"})";
        }

        engine.waitUntilIdle();
        if (engine.hasOrder(id))
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Order ID " + std::to_string(id) + " is already active\"}";
        }

        if (!engine.submitOrder(Order(id, side, price, quantity)))
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Order rejected by engine\"}";
        }

        engine.waitUntilIdle();
        statusCode = 200;
        return "{\"ok\":true,\"orderId\":" + std::to_string(id) + ",\"state\":" + buildStateJson() + "}";
    }

    if (path == "/api/orders/cancel" && method == "POST")
    {
        int id = 0;
        if (!payload.getInt("id", id) || id < 0)
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Required field: id\"}";
        }

        engine.waitUntilIdle();
        const bool ok = engine.cancelOrder(id);
        statusCode = ok ? 200 : 404;
        if (!ok)
            return "{\"ok\":false,\"error\":\"Active order not found\"}";
        return "{\"ok\":true,\"state\":" + buildStateJson() + "}";
    }

    if (path == "/api/orders/modify" && method == "POST")
    {
        int id = 0;
        int price = 0;
        int quantity = 0;
        if (!payload.getInt("id", id) ||
            !payload.getInt("price", price) ||
            !payload.getInt("quantity", quantity))
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Required fields: id, price, quantity\"}";
        }
        if (price <= 0 || quantity <= 0)
        {
            statusCode = 400;
            return "{\"ok\":false,\"error\":\"Price and quantity must be positive integers\"}";
        }

        engine.waitUntilIdle();
        const bool ok = engine.modifyOrder(id, price, quantity);
        statusCode = ok ? 200 : 404;
        if (!ok)
            return "{\"ok\":false,\"error\":\"Order not found or invalid parameters\"}";
        return "{\"ok\":true,\"state\":" + buildStateJson() + "}";
    }

    if (path == "/api/simulate" && method == "POST")
    {
        int producers = 4;
        int ordersPerProducer = 25;
        int basePrice = 100;
        if ((payload.contains("producers") && !payload.getInt("producers", producers)) ||
            (payload.contains("ordersPerProducer") && !payload.getInt("ordersPerProducer", ordersPerProducer)) ||
            (payload.contains("basePrice") && !payload.getInt("basePrice", basePrice)))
        {
            statusCode = 400;
            return R"({"ok":false,"error":"Simulation fields must be integers"})";
        }

        producers = std::max(1, std::min(16, producers));
        ordersPerProducer = std::max(1, std::min(500, ordersPerProducer));
        basePrice = std::max(10, std::min(100000, basePrice));

        const int startId = engine.getNextSuggestedOrderId();
        if (startId > std::numeric_limits<int>::max() - producers * ordersPerProducer)
        {
            statusCode = 400;
            return R"({"ok":false,"error":"Insufficient order IDs for this simulation; reset the book"})";
        }
        const auto t0 = std::chrono::steady_clock::now();

        std::vector<std::thread> threads;
        struct JoinThreads
        {
            std::vector<std::thread>& threads;
            ~JoinThreads() { for (auto& thread : threads) if (thread.joinable()) thread.join(); }
        } joinThreads{threads};
        threads.reserve(static_cast<std::size_t>(producers));
        for (int p = 0; p < producers; ++p)
        {
            threads.emplace_back([this, p, startId, ordersPerProducer, basePrice]() {
                std::mt19937 rng(static_cast<unsigned int>(
                    std::chrono::steady_clock::now().time_since_epoch().count()) +
                                 static_cast<unsigned int>(p * 7919));
                std::uniform_int_distribution<int> sideDist(0, 1);
                std::uniform_int_distribution<int> priceOffset(-6, 6);
                std::uniform_int_distribution<int> qtyDist(1, 10);

                for (int i = 0; i < ordersPerProducer; ++i)
                {
                    const int id = startId + p * ordersPerProducer + i;
                    const Side side = (sideDist(rng) == 0) ? Side::BUY : Side::SELL;
                    const int price = std::max(1, basePrice + priceOffset(rng));
                    const int qty = qtyDist(rng) * 5;
                    engine.submitOrder(Order(id, side, price, qty));
                }
            });
        }

        for (auto& t : threads)
            t.join();
        engine.waitUntilIdle();

        const auto t1 = std::chrono::steady_clock::now();
        const long long elapsedUs =
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        const int totalSubmitted = producers * ordersPerProducer;

        statusCode = 200;
        std::ostringstream oss;
        oss << "{\"ok\":true,\"producers\":" << producers
            << ",\"submitted\":" << totalSubmitted
            << ",\"elapsedUs\":" << elapsedUs
            << ",\"state\":" << buildStateJson() << '}';
        return oss.str();
    }

    if (path == "/api/demo" && method == "POST")
    {
        engine.reset();
        seedDemoOrders();
        statusCode = 200;
        return "{\"ok\":true,\"state\":" + buildStateJson() + "}";
    }

    if (path == "/api/reset" && method == "POST")
    {
        engine.reset();
        statusCode = 200;
        return "{\"ok\":true,\"state\":" + buildStateJson() + "}";
    }

    statusCode = 404;
    return "{\"ok\":false,\"error\":\"API endpoint not found\"}";
}

std::string HttpServer::handleStaticRequest(const std::string& path,
                                            int& statusCode,
                                            std::string& contentType) const
{
    std::string relPath = (path == "/") ? "/index.html" : path;

    // Strip query string if present.
    const auto qPos = relPath.find('?');
    if (qPos != std::string::npos)
        relPath = relPath.substr(0, qPos);

    // Block path traversal attempts.
    if (relPath.find("..") != std::string::npos || relPath.find('\\') != std::string::npos)
    {
        statusCode = 400;
        contentType = "text/plain; charset=utf-8";
        return "Bad Request";
    }

    if (relPath.empty() || relPath[0] != '/')
        relPath = "/" + relPath;

    // Resolve symlinks too: a link inside web/ must not expose files outside it.
    std::error_code ec;
    const auto root = std::filesystem::canonical(webDir, ec);
    if (ec) { statusCode = 404; return "Not Found"; }
    const auto target = std::filesystem::canonical(root / relPath.substr(1), ec);
    const auto relative = target.lexically_relative(root);
    if (ec || relative.empty() || *relative.begin() == ".." ||
        !std::filesystem::is_regular_file(target, ec))
    {
        statusCode = 404;
        return "Not Found";
    }
    const std::string fullPath = target.string();
    std::ifstream file(fullPath, std::ios::binary);
    if (!file.is_open())
    {
        statusCode = 404;
        contentType = "text/plain; charset=utf-8";
        return "Not Found";
    }

    std::ostringstream oss;
    oss << file.rdbuf();
    statusCode = 200;
    contentType = getMimeType(fullPath);
    return oss.str();
}

void HttpServer::handleClient(std::intptr_t clientSocketHandle)
{
    const NativeSocket clientSock = static_cast<NativeSocket>(clientSocketHandle);
#ifdef _WIN32
    DWORD timeoutMs = 5000;
    setsockopt(clientSock, SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
    setsockopt(clientSock, SOL_SOCKET, SO_SNDTIMEO,
               reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#else
    struct timeval tv{5, 0};
    setsockopt(clientSock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(clientSock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    int noSigPipe = 1;
    setsockopt(clientSock, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe));
#endif
#endif
    // The caller owns/always closes the socket, including exception paths.
    const auto fail = [&](int status) {
        sendAll(clientSock, makeHttpResponse(status, "application/json",
            R"({"ok":false,"error":"Invalid or incomplete HTTP request"})"));
    };
    constexpr std::size_t maxHeader = 16 * 1024;
    constexpr std::size_t maxBody = 64 * 1024;
    std::string request;
    char buffer[4096];
    std::size_t headerEnd = std::string::npos;
    std::size_t contentLength = 0;
    std::map<std::string, std::string> headers;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (true)
    {
        const auto bytesRead = recv(clientSock, buffer, sizeof(buffer), 0);
        if (bytesRead <= 0 || std::chrono::steady_clock::now() > deadline)
        { fail(400); return; }
        request.append(buffer, static_cast<std::size_t>(bytesRead));
        if (headerEnd == std::string::npos)
        {
            headerEnd = request.find("\r\n\r\n");
            if ((headerEnd == std::string::npos && request.size() > maxHeader) ||
                (headerEnd != std::string::npos && headerEnd > maxHeader))
            { fail(413); return; }
            if (headerEnd != std::string::npos)
            {
                std::size_t pos = request.find("\r\n") + 2;
                while (pos < headerEnd)
                {
                    const auto end = request.find("\r\n", pos);
                    const auto colon = request.find(':', pos);
                    if (colon == std::string::npos || colon >= end)
                    { fail(400); return; }
                    const auto name = toLower(trim(request.substr(pos, colon - pos)));
                    const auto value = trim(request.substr(colon + 1, end - colon - 1));
                    if (name.empty() || !headers.emplace(name, value).second)
                    { fail(400); return; }
                    pos = end + 2;
                }
                if (headers.count("transfer-encoding")) { fail(400); return; }
                const auto cl = headers.find("content-length");
                if (cl != headers.end())
                {
                    const auto& value = cl->second;
                    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), contentLength);
                    if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
                    { fail(400); return; }
                    if (contentLength > maxBody) { fail(413); return; }
                }
            }
        }
        if (headerEnd != std::string::npos && request.size() >= headerEnd + 4 + contentLength)
            break;
    }
    std::istringstream iss(request.substr(0, request.find("\r\n")));
    std::string method, target, version, extra;
    if (!(iss >> method >> target >> version) || (iss >> extra) ||
        (version != "HTTP/1.1" && version != "HTTP/1.0") || target.empty() || target[0] != '/')
    { fail(400); return; }
    std::string path = target.substr(0, target.find('?'));
    if (method == "POST")
    {
        const auto ct = headers.find("content-type");
        if (ct == headers.end() || toLower(trim(ct->second.substr(0, ct->second.find(';')))) != "application/json")
        { fail(400); return; }
    }
    const std::string body = request.substr(headerEnd + 4, contentLength);
    int statusCode = 200;
    std::string contentType = "text/plain; charset=utf-8";
    std::string responseBody;
    if (path.rfind("/api/", 0) == 0)
        responseBody = handleApiRequest(method, path, body, statusCode, contentType);
    else if (method == "GET")
        responseBody = handleStaticRequest(path, statusCode, contentType);
    else
    {
        statusCode = 405;
        responseBody = "Method Not Allowed";
    }
    sendAll(clientSock, makeHttpResponse(statusCode, contentType, responseBody));
}

bool HttpServer::start()
{
    NativeSocket listenSock = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSock == kInvalidSocket)
    {
        std::cerr << "Failed to create server socket.\n";
        return false;
    }

    int opt = 1;
#ifdef _WIN32
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
#else
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
    {
        std::cerr << "Failed to bind to 127.0.0.1:" << port << '\n';
        closeNativeSocket(listenSock);
        return false;
    }

    if (listen(listenSock, 32) != 0)
    {
        std::cerr << "Failed to listen on port " << port << '\n';
        closeNativeSocket(listenSock);
        return false;
    }

    running.store(true);
    stopRequested = 0;
    std::vector<std::thread> workers;
    bool ok = true;
    try
    {
        for (int i = 0; i < 8; ++i)
        {
            workers.emplace_back([this] {
                while (true)
                {
                    std::intptr_t handle;
                    {
                        std::unique_lock<std::mutex> lock(clientsMutex);
                        clientsCv.wait(lock, [this] { return !running.load() || !clients.empty(); });
                        if (clients.empty()) return;
                        handle = clients.front();
                        clients.pop_front();
                    }
                    try { handleClient(handle); }
                    catch (const std::exception& e) { std::cerr << "Request failed: " << e.what() << '\n'; }
                    catch (...) { std::cerr << "Request failed.\n"; }
                    closeNativeSocket(static_cast<NativeSocket>(handle));
                }
            });
        }
        std::cout << "Limit Order Book Web Server listening on http://127.0.0.1:" << port << '\n'
                  << "Serving static frontend from: " << webDir << '\n'
                  << "Logging trades to: " << engine.getLogFilePath() << std::endl;
        while (running.load() && !stopRequested)
        {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(listenSock, &readSet);
            struct timeval timeout{0, 200000};
            const int ready = select(static_cast<int>(listenSock + 1), &readSet, nullptr, nullptr, &timeout);
            if (ready <= 0) continue;
            NativeSocket clientSock = accept(listenSock, nullptr, nullptr);
            if (clientSock == kInvalidSocket) continue;
            {
                std::lock_guard<std::mutex> lock(clientsMutex);
                if (clients.size() >= 32)
                {
                    // Bound both queued sockets and worker threads under load.
                    closeNativeSocket(clientSock);
                    continue;
                }
                clients.push_back(static_cast<std::intptr_t>(clientSock));
            }
            clientsCv.notify_one();
        }
    }
    catch (const std::exception& e)
    {
        std::cerr << "Server failed: " << e.what() << '\n';
        ok = false;
    }
    // Close queued sockets and join active workers before engine/server destruction.
    stop();
    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        for (const auto handle : clients) closeNativeSocket(static_cast<NativeSocket>(handle));
        clients.clear();
    }
    for (auto& worker : workers) worker.join();
    closeNativeSocket(listenSock);
    return ok;
}

void HttpServer::stop()
{
    {
        std::lock_guard<std::mutex> lock(clientsMutex);
        running.store(false);
    }
    clientsCv.notify_all();
}
