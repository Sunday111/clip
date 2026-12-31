#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <stdexcept>

#include "clip/command.hpp"

namespace
{
void Check(bool success, const char* message)
{
    if (!success) throw std::runtime_error(message);
}

template <typename Error = clip::ParseError, typename F>
void Reject(F function, std::string_view expected)
{
    try
    {
        function();
    }
    catch (const Error& e)
    {
        if (std::string_view(e.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Expected error mentioning " + std::string(expected));
}

void TestCommands()
{
    clip::Command copy("copy", "Copy a file");
    copy.Positional("SOURCE").Positional("DEST", false).Flag("--force").Option("--jobs", "N", "Worker count");
    copy.OptionalValue("--log", "FILE");
    clip::Command tool("tool");
    tool.AddCommand(copy).AddCommand(clip::Command("list"));
    const auto parse = [&](std::initializer_list<std::string_view> args)
    {
        return tool.Parse(std::span{args.begin(), args.size()});
    };
    const auto result = parse({"copy", "in", "--jobs=3", "--force", "out"});
    Check(result.command == "copy" && result.help.empty(), "command selection");
    Check(result.Get("SOURCE") == "in" && result.Get("DEST") == "out", "positional order");
    Check(result.Get("--jobs") == "3" && result.Contains("--force"), "flag and joined option");
    Check(!result.Get("--log"), "omitted option gained a value");
    const auto bare = parse({"copy", "in", "--log", "--force"});
    Check(bare.Get("--log") == "" && bare.Contains("--force"), "optional value consumed another option");
    Check(parse({"copy", "in", "--log"}).Get("--log") == "", "bare trailing option");
    Check(parse({"copy", "in", "--log=out"}).Get("--log") == "out", "joined optional value");
    Check(parse({"copy", "in", "--log", "out"}).Get("--log") == "out", "separate optional value");
    Reject([&] { parse({"copy", "in", "--log="}); }, "--log");
    Reject([&] { parse({"copy", "in", "--log", "--log"}); }, "--log");
    const auto other = parse({"copy", "--jobs", "-4", "--", "--source"});
    Check(!other.Get("DEST") && !other.Contains("--force"), "state leaked between parses");
    Check(other.Get("SOURCE") == "--source" && other.Get("--jobs") == "-4", "option delimiter");
    Check(parse({"help"}).help.find("tool copy") != std::string::npos, "command listing");
    const auto help = parse({"help", "copy"}).help;
    Check(
        help == parse({"copy", "--help"}).help && help.find("SOURCE [DEST]") != std::string::npos &&
            help.find("--jobs N  Worker count") != std::string::npos,
        "contextual help");
    Check(help.find("--log [FILE]") != std::string::npos, "optional value missing from help");
    const char* argv[] = {"program", "src", "--force"};
    Check(copy.Parse(3, argv).Get("SOURCE") == "src", "argv handling");
    clip::Command root("root");
    root.AddCommand(tool);
    const std::string_view nested[] = {"help", "tool", "copy"};
    Check(root.Parse(nested).help.find("root tool copy") != std::string::npos, "nested help");
    Reject([&] { parse({}); }, "command");
    Reject([&] { parse({"missing"}); }, "missing");
    Reject([&] { parse({"help", "missing"}); }, "missing");
    Reject([&] { parse({"help", "copy", "extra"}); }, "help");
    Reject([&] { parse({"copy"}); }, "SOURCE");
    Reject([&] { parse({"list", "unexpected"}); }, "unexpected");
    Reject([&] { parse({"list", "--force"}); }, "--force");
    Reject([&] { parse({"copy", "a", "--force=1"}); }, "--force");
    Reject([&] { parse({"copy", "a", "--jobs", "--force"}); }, "--jobs");
    Reject([&] { parse({"copy", "a", "--jobs="}); }, "--jobs");
    Reject([&] { parse({"copy", "a", "--jobs", "1", "--jobs=2"}); }, "--jobs");
    Reject([&] { parse({"copy", "a", "--force", "--force"}); }, "--force");
    Reject<std::invalid_argument>([&] { copy.Flag("--jobs"); }, "--jobs");
    Reject<std::invalid_argument>([&] { copy.Positional("EXTRA"); }, "EXTRA");
    Reject<std::invalid_argument>([&] { tool.Flag("--verbose"); }, "subcommands");
    Reject<std::invalid_argument>([&] { tool.AddCommand(copy); }, "copy");
    Reject<std::invalid_argument>([] { (void)clip::Arguments(2, nullptr); }, "argument");
}

void TestValues()
{
    Check(clip::ParseNumber<int>("-3", "n") == -3, "signed number");
    Check(clip::ParseNumber<double>("1.5e2", "n") > 149.99, "exponent");
    Check(clip::ParseNumber<std::uint8_t>("10", "n", 0, 10) == 10, "inclusive range");
    for (auto value : {"", " 1", "1x", "-1", "256"})
        Reject([&] { (void)clip::ParseNumber<std::uint8_t>(value, "count"); }, "count");
    for (auto value : {"nan", "inf", "-inf", "1e9999", "3.1s"})
        Reject([&] { (void)clip::ParseNumber<double>(value, "rate"); }, "rate");
    Reject([] { (void)clip::ParseNumber<int>("0", "jobs", 1); }, "jobs");
    Reject([] { (void)clip::ParseNumber<int>("11", "level", 0, 10); }, "level");
    clip::Result result;
    {
        std::string temporary = "owned";
        const std::string_view args[] = {temporary};
        result = clip::Command("tool").Positional("FILE").Parse(args);
    }
    Check(result.Get("FILE") == "owned", "dangling argument");
}
}  // namespace
int main()
{
    TestCommands();
    TestValues();
    std::cout << "CLI tests passed\n";
}
