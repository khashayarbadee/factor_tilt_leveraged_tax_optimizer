#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace talsopt {
using Row = std::vector<std::string>;
struct CsvTable {
    Row header;
    std::vector<Row> rows;
};
CsvTable read_csv(const std::filesystem::path& path);
void write_csv(const std::filesystem::path& path, const CsvTable& table);
double parse_double(const std::string& value);
int parse_int(const std::string& value);
std::string num(double value, int significant = 12);
} // namespace talsopt
