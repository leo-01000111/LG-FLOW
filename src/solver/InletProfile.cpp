#include "solver/InletProfile.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <istream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
using Columns = std::map<std::string, std::vector<double>>;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("InletProfile: " + message);
}

double number(const std::string& word)
{
    std::istringstream in(word);
    double             value = 0.0;
    require(static_cast<bool>(in >> value) && in.eof() && std::isfinite(value),
            "'" + word + "' is not a number");
    return value;
}

/// ((name line n) (field v v v …) (field …) …)
Columns readFluent(std::string text)
{
    static const std::map<std::string, std::string> NAMES{
        {"velocity-magnitude", "speed"}, {"x-velocity", "u"},       {"axial-velocity", "u"},
        {"y-velocity", "v"},             {"radial-velocity", "v"},  {"turb-kinetic-energy", "k"},
        {"turb-diss-rate", "epsilon"},   {"x", "x"},                {"y", "y"}};
    std::string spaced;
    for (const char c : text)
        if (c == '(' || c == ')')
            spaced += std::string(" ") + c + " ";
        else
            spaced += c;
    std::istringstream in(spaced);
    std::string        word;
    Columns            columns;
    require((in >> word) && word == "(" && (in >> word) && word == "(", "the file has no profile");
    while (in >> word && word != ")")  // its name and size
        ;
    while (in >> word && word == "(")
    {
        std::string name;
        in >> name;
        std::vector<double> values;
        while (in >> word && word != ")")
            values.push_back(number(word));
        require(word == ")", "the file ends within '" + name + "'");
        if (const auto known = NAMES.find(name); known != NAMES.end())
            columns[known->second] = std::move(values);
    }
    require(!(in >> word), "the file has more than one profile");
    return columns;
}

Columns readTable(const std::string& text)
{
    std::istringstream       in(text);
    std::string              line;
    std::vector<std::string> names;
    Columns                  columns;
    while (std::getline(in, line))
    {
        line = line.substr(0, line.find('#'));
        std::ranges::replace(line, ',', ' ');
        std::istringstream             words(line);
        const std::vector<std::string> row{std::istream_iterator<std::string>(words), {}};
        if (row.empty())
            continue;
        if (names.empty())
        {
            for (const std::string& name : row)
            {
                require(name == "x" || name == "y" || name == "speed" || name == "u" || name == "v"
                            || name == "k" || name == "epsilon",
                        "the first line must name the columns: x or y, speed or u and v, k, "
                        "epsilon (got '" + name + "')");
                require(columns.emplace(name, std::vector<double>()).second,
                        "two columns are called '" + name + "'");
            }
            names = row;
            continue;
        }
        require(row.size() == names.size(),
                "every line needs " + std::to_string(names.size()) + " numbers (got '" + line + "')");
        for (std::size_t c = 0; c < row.size(); ++c)
            columns[names[c]].push_back(number(row[c]));
    }
    return columns;
}

double span(const Columns& columns, const char* name)
{
    const auto column = columns.find(name);
    if (column == columns.end() || column->second.empty())
        return -1.0;
    const auto [low, high] = std::ranges::minmax_element(column->second);
    return *high - *low;
}
}  // namespace

InletProfile InletProfile::read(std::istream& in)
{
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const std::size_t start = text.find_first_not_of(" \t\r\n");
    const Columns     columns =
        start != std::string::npos && text[start] == '(' ? readFluent(text) : readTable(text);

    InletProfile profile;
    profile.m_alongY = span(columns, "y") >= span(columns, "x");
    const auto place = columns.find(profile.m_alongY ? "y" : "x");
    require(place != columns.end(), "a column x or y must say where the points are");
    const std::size_t count = place->second.size();
    require(count >= 2, "at least 2 points are needed");
    for (const auto& [name, values] : columns)
        require(values.size() == count, "'" + name + "' has another number of points");

    const auto has     = [&](const char* name) { return columns.contains(name); };
    const auto valueOf = [&](const char* name, std::size_t row) {
        const auto column = columns.find(name);
        return column == columns.end() ? 0.0 : column->second[row];
    };
    profile.m_hasSpeed      = has("speed");
    profile.m_hasTurbulence = has("k");
    require(has("speed") || has("u") || has("v"), "a column speed, u or v is needed");
    require(!has("speed") || (!has("u") && !has("v")), "give either speed, or u and v");
    require(has("k") == has("epsilon"), "k and epsilon only work together");
    for (std::size_t row = 0; row < count; ++row)
    {
        Point point;
        point.place   = place->second[row];
        point.speed   = valueOf("speed", row);
        point.u       = valueOf("u", row);
        point.v       = valueOf("v", row);
        point.k       = valueOf("k", row);
        point.epsilon = valueOf("epsilon", row);
        require(!profile.m_hasTurbulence || (point.k > 0.0 && point.epsilon > 0.0),
                "k and epsilon must be more than 0");
        profile.m_points.push_back(point);
    }
    std::ranges::sort(profile.m_points, {}, &Point::place);
    for (std::size_t row = 1; row < count; ++row)
        require(profile.m_points[row].place > profile.m_points[row - 1].place,
                "two points lie at the same place");
    return profile;
}

InletProfile InletProfile::read(const std::filesystem::path& file)
{
    std::ifstream in(file);
    require(static_cast<bool>(in), "cannot open '" + file.string() + "'");
    return read(in);
}

InletProfile::Values InletProfile::at(const Eigen::Vector2d& place,
                                      const Eigen::Vector2d& inward) const
{
    const double s     = m_alongY ? place.y() : place.x();
    const auto   after = std::ranges::upper_bound(m_points, s, {}, &Point::place);
    const Point& b     = after == m_points.end() ? m_points.back() : *after;
    const Point& a     = after == m_points.begin() ? b : *std::prev(after);
    const double part  = b.place > a.place ? std::clamp((s - a.place) / (b.place - a.place), 0.0, 1.0)
                                           : 0.0;
    const auto   mix   = [part](double from, double to) { return from + part * (to - from); };

    Values values;
    values.velocity = m_hasSpeed ? Eigen::Vector2d(mix(a.speed, b.speed) * inward)
                                 : Eigen::Vector2d(mix(a.u, b.u), mix(a.v, b.v));
    if (m_hasTurbulence)
    {
        values.k       = mix(a.k, b.k);
        values.epsilon = mix(a.epsilon, b.epsilon);
    }
    return values;
}

double InletProfile::largestSpeed() const
{
    double largest = 0.0;
    for (const Point& p : m_points)
        largest = std::max({largest, std::abs(p.speed), std::hypot(p.u, p.v)});
    return largest;
}
