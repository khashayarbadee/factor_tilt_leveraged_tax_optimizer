#include "talsopt/dates.hpp"
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace talsopt {
int days_from_civil(int y, unsigned m, unsigned d) {
    using namespace std::chrono;
    const year_month_day date{year{y}, month{m}, day{d}};
    if (!date.ok())
        throw std::runtime_error("Invalid civil date");
    return static_cast<int>(sys_days{date}.time_since_epoch().count());
}
std::string iso_from_days(int value) {
    using namespace std::chrono;
    const year_month_day date{sys_days{days{value}}};
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u", int(date.year()),
                  unsigned(date.month()), unsigned(date.day()));
    return buffer;
}
int days_from_iso(const std::string& value) {
    if (value.size() != 10 || value[4] != '-' || value[7] != '-')
        throw std::runtime_error("Invalid ISO date");
    auto result = days_from_civil(std::stoi(value.substr(0, 4)), std::stoul(value.substr(5, 2)),
                                  std::stoul(value.substr(8, 2)));
    if (iso_from_days(result) != value)
        throw std::runtime_error("Invalid ISO date");
    return result;
}
int weekday(int day) {
    return ((day + 3) % 7 + 7) % 7;
}
std::vector<int> weekday_dates(int start, int count) {
    std::vector<int> result;
    for (int day = start; static_cast<int>(result.size()) < count; ++day)
        if (weekday(day) < 5)
            result.push_back(day);
    return result;
}
} // namespace talsopt
