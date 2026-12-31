#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace clip
{
class ParseError : public std::invalid_argument
{
public:
    using std::invalid_argument::invalid_argument;
};

template <typename T>
concept Number = (std::same_as<T, char> || std::same_as<T, signed char> || std::same_as<T, unsigned char> ||
                  std::same_as<T, short> || std::same_as<T, unsigned short> || std::same_as<T, int> ||
                  std::same_as<T, unsigned int> || std::same_as<T, long> || std::same_as<T, unsigned long> ||
                  std::same_as<T, long long> || std::same_as<T, unsigned long long> || std::same_as<T, float> ||
                  std::same_as<T, double> || std::same_as<T, long double>) &&
                 requires(const char* p, T& value) { std::from_chars(p, p, value); };

template <Number T>
[[nodiscard]] T ParseNumber(
    std::string_view text,
    std::string_view name,
    T minimum = std::numeric_limits<T>::lowest(),
    T maximum = std::numeric_limits<T>::max())
{
    if (!(minimum <= maximum)) throw std::invalid_argument("Invalid numeric bounds for " + std::string(name));
    T value{};
    if (!text.empty())
    {
        const auto end = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(text.data(), end, value);
        if (ec == std::errc{} && ptr == end && std::isfinite(value) && value >= minimum && value <= maximum)
            return value;
    }
    throw ParseError("Invalid value '" + std::string(text) + "' for " + std::string(name));
}

[[nodiscard]] inline std::vector<std::string_view> Arguments(int argc, const char* const* argv)
{
    if (argc < 0 || (argc != 0 && !argv)) throw std::invalid_argument("Invalid argument list");
    std::vector<std::string_view> result;
    for (int i = 1; i < argc; ++i)
    {
        if (!argv[i]) throw std::invalid_argument("Null argument at index " + std::to_string(i));
        result.emplace_back(argv[i]);
    }
    return result;
}

class Result
{
public:
    std::string command;
    std::vector<std::string> path;
    std::string help;
    std::map<std::string, Result, std::less<>> namespaces;

    [[nodiscard]] bool Contains(std::string_view name) const { return values_.contains(name); }

    [[nodiscard]] std::optional<std::string_view> Get(std::string_view name) const
    {
        const auto it = values_.find(name);
        if (it == values_.end()) return std::nullopt;
        return it->second;
    }

private:
    friend class Command;
    std::map<std::string, std::string, std::less<>> values_;
};

class Command
{
    struct Parameter
    {
        std::string name;
        std::string label;
        std::string description;
        bool required = false;
    };

public:
    explicit Command(std::string name, std::string description = {})
        : name_(std::move(name)),
          description_(std::move(description))
    {
        CheckName(name_);
    }

    Command& Option(std::string name, std::string label, std::string description = {})
    {
        if (label.empty()) throw std::invalid_argument("Missing value label for " + name);
        return AddOption(std::move(name), std::move(label), std::move(description), true);
    }

    Command& OptionalValue(std::string name, std::string label, std::string description = {})
    {
        if (label.empty()) throw std::invalid_argument("Missing value label for " + name);
        return AddOption(std::move(name), std::move(label), std::move(description), false);
    }

    Command& Flag(std::string name, std::string description = {})
    {
        return AddOption(std::move(name), {}, std::move(description), false);
    }

    Command& Positional(std::string name, bool required = true)
    {
        CheckLeaf();
        CheckName(name);
        if (name.starts_with("-") || Find(positionals_, name))
            throw std::invalid_argument("Invalid or duplicate positional argument " + name);
        if (required && !positionals_.empty() && !positionals_.back().required)
            throw std::invalid_argument("Required argument follows an optional one: " + name);
        positionals_.push_back({std::move(name), {}, {}, required});
        return *this;
    }

    Command& AddCommand(Command child)
    {
        if (!options_.empty() || !positionals_.empty() || !namespaces_.empty() || !child.namespaces_.empty())
            throw std::invalid_argument("Cannot mix parameters and subcommands on " + name_);
        if (child.name_ == "help" || child.name_.starts_with("-") || FindCommand(child.name_))
            throw std::invalid_argument("Reserved or duplicate command " + child.name_);
        commands_.push_back(std::move(child));
        return *this;
    }

    Command& AddNamespace(Command group)
    {
        CheckLeaf();
        if (!group.name_.starts_with("--") || group.name_.size() == 2 || group.name_ == "--help" ||
            Find(options_, group.name_) || FindNamespace(group.name_) || !group.namespaces_.empty())
            throw std::invalid_argument("Invalid or duplicate namespace " + group.name_);
        group.CheckMarker(group.name_);
        for (const auto& existing : namespaces_)
        {
            existing.CheckMarker(group.name_);
            group.CheckMarker(existing.name_);
        }
        namespaces_.push_back(std::move(group));
        return *this;
    }

    [[nodiscard]] Result Parse(int argc, const char* const* argv) const { return Parse(Arguments(argc, argv)); }

    [[nodiscard]] Result Parse(std::span<const std::string_view> args) const
    {
        std::string missing;
        const auto boundary = [&](std::span<const std::string_view> tokens)
        {
            for (std::size_t i = 0; i < tokens.size(); ++i)
            {
                if (tokens[i] == "--") break;
                if (FindNamespace(tokens[i])) return i;
            }
            return tokens.size();
        };
        const auto count = namespaces_.empty() ? args.size() : boundary(args);
        auto result = ParseCommand(args.first(count), missing);
        args = args.subspan(count);
        while (!args.empty())
        {
            const auto& group = *FindNamespace(args.front());
            if (result.namespaces.contains(group.name_))
                throw ParseError(group.name_ + " was specified more than once");
            args = args.subspan(1);
            const auto size = boundary(args);
            auto section = group.ParseCommand(args.first(size), missing);
            if (!section.help.empty()) result.help += section.help;
            result.namespaces.emplace(group.name_, std::move(section));
            args = args.subspan(size);
        }
        if (result.help.empty() && !missing.empty()) throw ParseError(missing);
        return result;
    }

private:
    void CheckMarker(std::string_view marker) const
    {
        if (Find(options_, marker))
            throw std::invalid_argument("Option conflicts with namespace " + std::string(marker));
        for (const auto& child : commands_) child.CheckMarker(marker);
    }

    [[nodiscard]] Result ParseCommand(std::span<const std::string_view> args, std::string& missing) const
    {
        Result result;
        const Command* selected = this;
        std::string path = name_;
        bool help = false;
        while (!selected->commands_.empty())
        {
            if (args.empty())
            {
                if (help) break;
                throw ParseError(path + " requires a command. Try " + path + " help");
            }
            const auto token = args.front();
            args = args.subspan(1);
            if (!help && token == "help")
            {
                help = true;
                continue;
            }
            if (!help && token == "--help" && args.empty())
            {
                help = true;
                break;
            }
            selected = selected->FindCommand(token);
            if (!selected) throw ParseError("Unknown command '" + std::string(token) + "'. Try " + path + " help");
            result.path.push_back(selected->name_);
            path += " ";
            path += token;
        }
        result.command = selected->name_;
        if (help || (args.size() == 1 && args.front() == "--help"))
        {
            if (help && !args.empty()) throw ParseError("Unexpected argument after help for " + path);
            result.help = selected->Help(path);
            return result;
        }
        const auto count = selected->ParseParameters(args, result, path);
        const auto& positionals = selected->positionals_;
        if (missing.empty() && count < positionals.size() && positionals[count].required)
            missing = path + " requires " + positionals[count].name;
        return result;
    }

    static void CheckName(std::string_view name)
    {
        if (name.empty() || name.find_first_of(" \t\r\n\v\f=") != name.npos || name.find('\0') != name.npos)
            throw std::invalid_argument("Invalid name '" + std::string(name) + "'");
    }

    void CheckLeaf() const
    {
        if (!commands_.empty()) throw std::invalid_argument("Cannot mix parameters and subcommands on " + name_);
    }

    Command& AddOption(std::string name, std::string label, std::string description, bool required)
    {
        CheckLeaf();
        CheckName(name);
        if (!name.starts_with("--") || name.size() == 2 || name == "--help" || FindNamespace(name) ||
            Find(options_, name))
            throw std::invalid_argument("Invalid or duplicate option " + name);
        options_.push_back({std::move(name), std::move(label), std::move(description), required});
        return *this;
    }

    static const Parameter* Find(const std::vector<Parameter>& parameters, std::string_view name)
    {
        const auto it = std::ranges::find(parameters, name, &Parameter::name);
        return it == parameters.end() ? nullptr : &*it;
    }

    [[nodiscard]] const Command* FindNamespace(std::string_view name) const
    {
        const auto it = std::ranges::find(namespaces_, name, &Command::name_);
        return it == namespaces_.end() ? nullptr : &*it;
    }

    [[nodiscard]] const Command* FindCommand(std::string_view name) const
    {
        const auto it = std::ranges::find(commands_, name, &Command::name_);
        return it == commands_.end() ? nullptr : &*it;
    }

    [[nodiscard]] std::size_t
    ParseParameters(std::span<const std::string_view> args, Result& result, const std::string& path) const
    {
        std::size_t position = 0;
        bool positional_only = false;
        while (!args.empty())
        {
            const auto token = args.front();
            args = args.subspan(1);
            if (!positional_only && token == "--")
            {
                positional_only = true;
                continue;
            }
            if (positional_only || !token.starts_with("--"))
            {
                if (position == positionals_.size() || token.empty())
                    throw ParseError("Unexpected argument '" + std::string(token) + "' for " + path);
                result.values_.emplace(positionals_[position++].name, token);
                continue;
            }
            const auto split = token.find('=');
            const auto name = token.substr(0, split);
            const auto* option = Find(options_, name);
            if (!option) throw ParseError("Unknown option '" + std::string(name) + "'. Try " + path + " --help");
            if (result.Contains(name)) throw ParseError(option->name + " was specified more than once");
            std::string_view value;
            if (option->label.empty())
            {
                if (split != token.npos) throw ParseError(option->name + " does not take a value");
            }
            else if (split == token.npos && (args.empty() || args.front().starts_with("--")))
            {
                if (option->required) throw ParseError(option->name + " requires a value");
            }
            else
            {
                if (split != token.npos)
                    value = token.substr(split + 1);
                else
                {
                    value = args.front();
                    args = args.subspan(1);
                }
                if (value.empty() || value.starts_with("--")) throw ParseError(option->name + " requires a value");
            }
            result.values_.emplace(option->name, value);
        }
        return position;
    }

    [[nodiscard]] std::string Help(const std::string& path) const
    {
        std::string text = "Usage: " + path;
        if (!commands_.empty()) text += " COMMAND";
        for (const auto& p : positionals_) text += p.required ? " " + p.name : " [" + p.name + "]";
        if (!options_.empty()) text += " [options]";
        for (const auto& group : namespaces_) text += " [" + group.name_ + " ...]";
        text += "\n";
        if (!description_.empty()) text += description_ + "\n";
        for (const auto& child : commands_) text += "  " + path + " " + child.name_ + "  " + child.description_ + "\n";
        if (!commands_.empty()) text += "  " + path + " help [COMMAND]  Show command options\n";
        for (const auto& option : options_)
        {
            text += "  " + option.name;
            if (!option.label.empty()) text += option.required ? " " + option.label : " [" + option.label + "]";
            if (!option.description.empty()) text += "  " + option.description;
            text += "\n";
        }
        for (const auto& group : namespaces_) text += "\n" + group.Help(group.name_);
        return text;
    }

    std::string name_;
    std::string description_;
    std::vector<Parameter> positionals_;
    std::vector<Parameter> options_;
    std::vector<Command> commands_;
    std::vector<Command> namespaces_;
};
}  // namespace clip
