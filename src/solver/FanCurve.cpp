#include "solver/FanCurve.hpp"

#include "utils/Table.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <istream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("FanCurve: " + message);
}
}  // namespace

FanCurve FanCurve::read(std::istream& in)
{
    static constexpr std::array<std::string_view, 2> NAMES{"flow", "pressure"};
    Table::Columns columns;
    try
    {
        columns = Table::read(std::string{std::istreambuf_iterator<char>(in), {}}, NAMES);
    }
    catch (const std::invalid_argument& e)
    {
        require(false, e.what());
    }
    require(columns.size() == 2, "the first line must name the columns flow and pressure");
    const std::vector<double>&flow = columns.at("flow"), &pressure = columns.at("pressure");
    require(flow.size() >= 2, "at least 2 points are needed");
    FanCurve curve;
    for (std::size_t k = 0; k < flow.size(); ++k)
        curve.m_points.emplace_back(flow[k], pressure[k]);
    std::ranges::sort(curve.m_points);
    for (std::size_t k = 1; k < flow.size(); ++k)
        require(curve.m_points[k].first > curve.m_points[k - 1].first,
                "two points have the same flow");
    return curve;
}

FanCurve FanCurve::read(const std::filesystem::path& file)
{
    std::ifstream in(file);
    require(static_cast<bool>(in), "cannot open '" + file.string() + "'");
    return read(in);
}

double FanCurve::at(double flow) const
{
    if (flow <= m_points.front().first)
        return m_points.front().second;
    if (flow >= m_points.back().first)
        return m_points.back().second;
    const auto after  = std::ranges::upper_bound(m_points, flow, {}, &std::pair<double, double>::first);
    const auto before = std::prev(after);
    return std::lerp(before->second, after->second,
                     (flow - before->first) / (after->first - before->first));
}

double FanCurve::largest() const
{
    double most = 0.0;
    for (const auto& [flow, pressure] : m_points)
        most = std::max(most, std::abs(pressure));
    return most;
}
