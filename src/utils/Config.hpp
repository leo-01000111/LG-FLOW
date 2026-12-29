#pragma once

#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * @brief Parses and stores key=value configuration files.
 *
 * Supports a simple line-oriented format:
 *   - Lines starting with '#' are comments.
 *   - Blank lines are ignored.
 *   - All other lines must have the form: key = value
 *
 * Example:
 * @code
 *   Config cfg;
 *   cfg.load("case.cfg");
 *   double dt = cfg.get<double>("solver.dt");
 *   int nx    = cfg.get<int>("mesh.Nx", 64);   // default 64
 * @endcode
 */
class Config
{
public:
    Config() = default;

    /**
     * @brief Loads key=value pairs from a file on disk.
     *
     * @param filepath Path to the configuration file.
     * @throws std::runtime_error if the file cannot be opened or a line is malformed.
     */
    void load(const std::string& filepath);

    /**
     * @brief Returns the value for a key, converting it to type T.
     *
     * @tparam T Target type (must be parseable from a string via std::istringstream).
     * @param key The configuration key to look up.
     * @return The parsed value.
     * @throws std::runtime_error if the key does not exist or the value as a
     *         whole is not a T (only a '#' comment may follow it).
     */
    template <typename T>
    [[nodiscard]] T get(const std::string& key) const;

    /**
     * @brief Returns the value for a key, or a default if the key is absent.
     *
     * @tparam T Target type.
     * @param key          The configuration key to look up.
     * @param defaultValue Value returned when the key is missing.
     * @return The parsed value, or defaultValue.
     */
    template <typename T>
    [[nodiscard]] T get(const std::string& key, const T& defaultValue) const;

    /**
     * @brief Checks whether a key exists in the loaded configuration.
     * @param key The key to query.
     * @return true if the key is present.
     */
    [[nodiscard]] bool has(const std::string& key) const;

    /** @brief All keys, in no particular order. */
    [[nodiscard]] std::vector<std::string> keys() const;

    /**
     * @brief Inserts or overwrites a key with the string representation of value.
     * @tparam T Any type streamable to std::ostringstream.
     */
    template <typename T>
    void set(const std::string& key, const T& value);

private:
    std::unordered_map<std::string, std::string> m_entries;
};

// ── Template implementations ─────────────────────────────────────────────────

template <typename T>
T Config::get(const std::string& key) const
{
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        throw std::runtime_error("Config: missing required key '" + key + "'");

    std::istringstream ss(it->second);
    T value{};
    if (!(ss >> value))
        throw std::runtime_error("Config: cannot parse value for key '" + key + "'");

    // The whole value must be used: as an int, "1e5" would otherwise read as 1.
    // A comment after the value is allowed.
    char rest{};
    if (ss >> rest && rest != '#')
        throw std::runtime_error("Config: cannot parse value for key '" + key + "' (got '"
                                 + it->second + "')");

    return value;
}

/// Strings are returned whole (spaces included), not just the first token.
template <>
inline std::string Config::get<std::string>(const std::string& key) const
{
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        throw std::runtime_error("Config: missing required key '" + key + "'");
    return it->second;
}

template <typename T>
T Config::get(const std::string& key, const T& defaultValue) const
{
    if (!has(key))
        return defaultValue;

    return get<T>(key);
}

template <typename T>
void Config::set(const std::string& key, const T& value)
{
    std::ostringstream ss;
    ss << value;
    m_entries[key] = ss.str();
}
