#pragma once
#include <string>
#include <vector>
namespace talsopt {
int days_from_civil(int y, unsigned m, unsigned d);
std::string iso_from_days(int day);
int days_from_iso(const std::string& value);
int weekday(int day);
std::vector<int> weekday_dates(int start, int count);
} // namespace talsopt
