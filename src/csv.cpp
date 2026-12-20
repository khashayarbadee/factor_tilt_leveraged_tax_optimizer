#include "talsopt/csv.hpp"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace talsopt {
static Row split(const std::string& line) {
    if (line.find('"') != std::string::npos)
        throw std::runtime_error("Quoted CSV fields are unsupported");
    Row row;
    std::size_t begin = 0;
    while (true) {
        auto end = line.find(',', begin);
        row.push_back(line.substr(begin, end - begin));
        if (end == std::string::npos)
            break;
        begin = end + 1;
    }
    return row;
}
CsvTable read_csv(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file)
        throw std::runtime_error("Cannot open " + path.filename().string());
    CsvTable t;
    std::string line;
    int lineno = 0;
    while (std::getline(file, line)) {
        ++lineno;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (lineno == 1 && line.starts_with("\xef\xbb\xbf"))
            line.erase(0, 3);
        auto row = split(line);
        if (lineno == 1)
            t.header = std::move(row);
        else {
            if (row.size() != t.header.size())
                throw std::runtime_error(path.filename().string() + ": ragged row " +
                                         std::to_string(lineno));
            t.rows.push_back(std::move(row));
        }
    }
    if (t.header.empty())
        throw std::runtime_error("Empty CSV");
    return t;
}
void write_csv(const std::filesystem::path& path, const CsvTable& t) {
    std::ofstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot create " + path.filename().string());
    auto write = [&file](const Row& row) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i)
                file << ',';
            file << row[i];
        }
        file << '\n';
    };
    write(t.header);
    for (const auto& row : t.rows)
        write(row);
    if (!file)
        throw std::runtime_error("CSV write failed");
}
double parse_double(const std::string& value) {
    std::size_t used = 0;
    double result = std::stod(value, &used);
    if (used != value.size() || !std::isfinite(result))
        throw std::runtime_error("Invalid number in CSV: " + value);
    return result;
}
int parse_int(const std::string& value) {
    double x = parse_double(value);
    if (std::trunc(x) != x || x < std::numeric_limits<int>::min() ||
        x > std::numeric_limits<int>::max())
        throw std::runtime_error("Invalid integer");
    return static_cast<int>(x);
}
std::string num(double value, int significant) {
    if (!std::isfinite(value))
        return "";
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << std::setprecision(significant) << value;
    return s.str();
}
} // namespace talsopt
