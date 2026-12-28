#include "sketch/Expression.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <numbers>
#include <sstream>
#include <stdexcept>

namespace
{
constexpr double RADIANS   = std::numbers::pi / 180.0;
constexpr int    MAX_DEPTH = 100;  ///< Of brackets, so that no input can overflow the stack.

bool startsName(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_'; }
bool inName(char c) { return startsName(c) || std::isdigit(static_cast<unsigned char>(c)) != 0; }

/// Recursive descent: sum, product, sign, power, value.
class Parser
{
public:
    Parser(std::string_view text, const NameLookup& lookup) : m_text(text), m_lookup(lookup) {}

    double all()
    {
        const double value = sum();
        skip();
        if (m_at < m_text.size())
            fail("'" + std::string(m_text.substr(m_at, 1)) + "' does not belong there");
        if (!std::isfinite(value))
            fail("the result is not a number");
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& why) const
    {
        throw std::invalid_argument("'" + std::string(m_text) + "': " + why);
    }

    void skip()
    {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at])))
            ++m_at;
    }

    bool take(char c)
    {
        skip();
        if (m_at >= m_text.size() || m_text[m_at] != c)
            return false;
        ++m_at;
        return true;
    }

    double sum()
    {
        double value = product();
        while (true)
        {
            if (take('+'))
                value += product();
            else if (take('-'))
                value -= product();
            else
                return value;
        }
    }

    double product()
    {
        double value = sign();
        while (true)
        {
            if (take('*'))
                value *= sign();
            else if (take('/'))
                value /= sign();
            else
                return value;
        }
    }

    double sign()
    {
        if (++m_depth > MAX_DEPTH)
            fail("this is nested too deeply");
        const double value = take('-') ? -sign() : take('+') ? sign() : power();
        --m_depth;
        return value;
    }

    double power()
    {
        const double base = value();
        return take('^') ? std::pow(base, sign()) : base;
    }

    double value()
    {
        if (take('('))
        {
            const double inner = sum();
            if (!take(')'))
                fail("a bracket is not closed");
            return inner;
        }
        skip();
        if (m_at >= m_text.size())
            fail("something is missing at the end");
        if (startsName(m_text[m_at]))
            return word();
        std::size_t  length = 0;
        const double number = leadingNumber(m_text.substr(m_at), length);
        if (length == 0)
            fail("a number or a name is missing");
        m_at += length;
        return number;
    }

    double word()
    {
        const std::size_t begin = m_at;
        while (m_at < m_text.size() && inName(m_text[m_at]))
            ++m_at;
        const std::string name(m_text.substr(begin, m_at - begin));
        if (!take('('))
            return name == "pi" ? std::numbers::pi : m_lookup(name);
        const double inner = sum();
        if (!take(')'))
            fail("a bracket is not closed");
        if (name == "sqrt")
            return std::sqrt(inner);
        if (name == "abs")
            return std::abs(inner);
        if (name == "sin")
            return std::sin(RADIANS * inner);
        if (name == "cos")
            return std::cos(RADIANS * inner);
        if (name == "tan")
            return std::tan(RADIANS * inner);
        fail("there is no function '" + name + "'");
    }

    std::string_view  m_text;
    const NameLookup& m_lookup;
    std::size_t       m_at{0};
    int               m_depth{0};
};
}  // namespace

double evaluate(std::string_view text, const NameLookup& lookup)
{
    return Parser(text, lookup).all();
}

double leadingNumber(std::string_view text, std::size_t& length)
{
    // By hand, because not every standard library has std::from_chars for these.
    const auto digits = [&](std::size_t from) {
        while (from < text.size() && std::isdigit(static_cast<unsigned char>(text[from])))
            ++from;
        return from;
    };
    length                  = digits(0);
    const bool        whole = length > 0;
    const std::size_t after = length < text.size() && text[length] == '.' ? digits(length + 1) : 0;
    if (after > (whole ? 0U : 1U))
        length = after;
    if (length == 0)
        return 0.0;
    if (length < text.size() && (text[length] == 'e' || text[length] == 'E'))
    {
        std::size_t power = length + 1;
        if (power < text.size() && (text[power] == '+' || text[power] == '-'))
            ++power;
        if (const std::size_t end = digits(power); end > power)
            length = end;
    }
    std::istringstream in{std::string(text.substr(0, length))};
    in.imbue(std::locale::classic());
    double value = 0.0;
    in >> value;
    return value;
}

bool isName(std::string_view text)
{
    return !text.empty() && startsName(text.front()) && std::ranges::all_of(text, inName);
}

std::string renamed(std::string_view text, std::string_view from, std::string_view to)
{
    std::string result;
    for (std::size_t k = 0; k < text.size();)
    {
        std::size_t end = k + 1;
        if (startsName(text[k]))
            while (end < text.size() && inName(text[end]))
                ++end;
        else if (std::isdigit(static_cast<unsigned char>(text[k])))
            // The e of 1e5 is part of the number.
            while (end < text.size() && (inName(text[end]) || text[end] == '.'))
                ++end;
        const std::string_view piece = text.substr(k, end - k);
        result += piece == from ? to : piece;
        k = end;
    }
    return result;
}
