#ifndef LOGGER_H
#define LOGGER_H

#include <fstream>
#include <mutex>
#include <string>

class Logger
{
private:
    std::string filePath;
    std::ofstream file;
    mutable std::mutex fileMutex;

public:
    explicit Logger(const std::string& filename = "trades.log");
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;

    void log(const std::string& message);
    bool isOpen() const;
    const std::string& getFilePath() const;
};

#endif
