#include "Logger.h"

#include <iostream>

Logger::Logger(const std::string& filename)
    : filePath(filename), file(filename, std::ios::out | std::ios::trunc)
{
    if (!file.is_open())
    {
        std::cerr << "Warning: Failed to open log file: " << filePath << '\n';
    }
}

Logger::~Logger()
{
    std::lock_guard<std::mutex> lock(fileMutex);
    if (file.is_open())
    {
        file.flush();
        file.close();
    }
}

void Logger::log(const std::string& message)
{
    std::lock_guard<std::mutex> lock(fileMutex);
    if (file.is_open())
    {
        file << message << '\n';
        file.flush();
    }
}

bool Logger::isOpen() const
{
    std::lock_guard<std::mutex> lock(fileMutex);
    return file.is_open();
}

const std::string& Logger::getFilePath() const
{
    return filePath;
}
