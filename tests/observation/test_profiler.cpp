#include "LegionProfiler.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>
std::vector<std::string> logs;
void profileTestLog(const char *format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    logs.emplace_back(text);
}
int main()
{
    Time::now = 5000;
    {
        legion::ProfileScope scope(legion::ProfileStage::Crypto);
        Time::now += 1;
    }
    Time::now = 59999;
    legion::profilePoll();
    assert(logs.empty());
    Time::now = 60000;
    legion::profilePoll();
    assert(logs.size() == 1 && logs[0].find("crypto n:1 mean:1000 max:1000 us") != std::string::npos);
    legion::profileRecord(legion::ProfileStage::Api, uint64_t(UINT32_MAX) + 1);
    legion::profileRecord(legion::ProfileStage::Api, 10);
    Time::now = 120000;
    legion::profilePoll();
    assert(logs.size() == 3 && logs[1].find("api n:2") != std::string::npos && logs[1].find("capped") != std::string::npos);
    std::cout << "Developer profiler: scope, units, cadence and saturation passed\n";
}
