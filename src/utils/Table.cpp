#include "utils/Table.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace
{
void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument(message);
}
}  // namespace

double Table::number(const std::string& word)
{
    std::istringstream in(word);
    double             value = 0.0;
    require(static_cast<bool>(in >> value) && in.eof() && std::isfinite(value),
            "'" + word + "' is not a number");
    return value;
}

Table::Columns Table::read(const std::string& text, std::span<const std::string_view> names)
{
    std::string known;
    for (const std::string_view name : names)
        known += (known.empty() ? "" : ", ") + std::string(name);
    std::istringstream       in(text);
    std::string              line;
    std::vector<std::string> order;
    Columns                  columns;
    while (std::getline(in, line))
    {
        line = line.substr(0, line.find('#'));
        std::ranges::replace(line, ',', ' ');
        std::istringstream             words(line);
        const std::vector<std::string> row{std::istream_iterator<std::string>(words), {}};
        if (row.empty())
            continue;
        if (order.empty())
        {
            for (const std::string& name : row)
            {
                require(std::ranges::find(names, name) != names.end(),
                        "the first line must name the columns, out of: " + known + " (got '" + name
                            + "')");
                require(columns.emplace(name, std::vector<double>()).second,
                        "two columns are called '" + name + "'");
            }
            order = row;
            continue;
        }
        require(row.size() == order.size(), "every line needs " + std::to_string(order.size())
                                                + " numbers (got '" + line + "')");
        for (std::size_t c = 0; c < row.size(); ++c)
            columns[order[c]].push_back(number(row[c]));
    }
    return columns;
}
