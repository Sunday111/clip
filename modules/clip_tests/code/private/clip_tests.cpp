#include <array>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <limits>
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
    const std::array argv = {"program", "src", "--force"};
    Check(copy.Parse(3, argv.data()).Get("SOURCE") == "src", "argv handling");
    clip::Command root("root");
    root.AddCommand(tool);
    const std::array<std::string_view, 3> nested{"help", "tool", "copy"};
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

void TestRoutes()
{
    clip::Result result;
    {
        clip::Command app("tool");
        app.AddCommand(clip::Command("scene").AddCommand(clip::Command("inspect")))
            .AddCommand(clip::Command("asset").AddCommand(clip::Command("inspect")));
        std::string parent = "scene";
        const std::array<std::string_view, 2> args{parent, "inspect"};
        result = app.Parse(args);
        const std::array<std::string_view, 3> other{"asset", "inspect", "--help"};
        const auto help = app.Parse(other);
        Check(help.command == "inspect" && help.path == std::vector<std::string>{"asset", "inspect"}, "help route");
    }
    Check(result.command == "inspect" && result.path == std::vector<std::string>{"scene", "inspect"}, "owned route");
}

void TestNamespaces()
{
    clip::Command app("tool");
    clip::Command engine("--engine");
    engine.AddCommand(clip::Command("run", "Render frames").Option("--size", "WIDTHxHEIGHT"));
    app.Option("--size", "COUNT")
        .Positional("FILE", false)
        .AddNamespace(engine)
        .AddNamespace(clip::Command("--log").Flag("--verbose"));
    const auto parse = [&](std::initializer_list<std::string_view> args)
    {
        return app.Parse(std::span{args.begin(), args.size()});
    };
    const auto help = parse({"--help"}).help;
    for (auto text : {"tool", "--size COUNT", "--engine run", "Render frames", "--log", "--verbose"})
    {
        Check(help.find(text) != std::string::npos, "incomplete combined help");
    }
    const auto scoped = parse({"--engine", "run", "--help"}).help;
    Check(
        scoped.find("--size WIDTHxHEIGHT") != std::string::npos && scoped.find("COUNT") == std::string::npos,
        "namespace help leaked application options");
    Check(scoped == parse({"--engine", "help", "run"}).help, "namespace help forms disagree");
    const auto result = parse({"--size=4", "--log", "--verbose", "--engine", "run", "--size", "6x8"});
    Check(
        result.Get("--size") == "4" && result.namespaces.at("--engine").Get("--size") == "6x8" &&
            result.namespaces.at("--log").Contains("--verbose"),
        "namespace values crossed boundaries");
    Check(parse({}).namespaces.empty(), "absent namespace created a result");
    Check(parse({"--", "--engine"}).Get("FILE") == "--engine", "literal namespace not preserved");
    Reject([&] { parse({"--engine"}); }, "command");
    Reject([&] { parse({"--log", "--log"}); }, "--log");
    Reject([&] { parse({"--size", "--engine", "run"}); }, "--size");
    Reject([&] { parse({"--log", "--size=1"}); }, "--size");
    Reject<std::invalid_argument>([&] { app.AddNamespace(engine); }, "--engine");
    Reject<std::invalid_argument>([&] { app.Flag("--engine"); }, "--engine");
    Reject<std::invalid_argument>([&] { app.AddNamespace(clip::Command("--size")); }, "--size");
    Reject<std::invalid_argument>([&] { app.AddNamespace(clip::Command("--help")); }, "--help");
}

void TestScopedHelp()
{
    clip::Command app("tool");
    app.Positional("FILE")
        .Option("--jobs", "N")
        .AddNamespace(clip::Command("--engine").AddCommand(clip::Command("run").Positional("CONFIG")))
        .AddNamespace(clip::Command("--log").Positional("OUTPUT"));
    const auto parse = [&](std::initializer_list<std::string_view> args)
    {
        return app.Parse(std::span{args.begin(), args.size()});
    };
    const auto help = parse({"--engine", "help", "run"});
    Check(help.help.find("--engine run CONFIG") != std::string::npos, "required arguments blocked scoped help");
    Check(help.help == parse({"--engine", "run", "--help"}).help, "scoped help forms differ");
    Check(
        help.path.empty() && help.namespaces.at("--engine").path == std::vector<std::string>{"run"},
        "namespace route");
    Check(!parse({"--log", "--engine", "--help"}).help.empty(), "another namespace blocked help");
    Check(parse({"--", "--help"}).Get("FILE") == "--help", "literal help was interpreted");
    Reject([&] { parse({"--engine", "run", "cfg"}); }, "requires FILE");
    Reject([&] { parse({"file", "--engine", "run"}); }, "requires CONFIG");
    Reject([&] { parse({"--jobs", "--engine", "--help"}); }, "requires a value");
    Reject([&] { parse({"--bad", "--engine", "--help"}); }, "--bad");
    Reject([&] { parse({"--engine", "--help", "--engine", "run"}); }, "more than once");
}

void TestDeclarations()
{
    Reject<std::invalid_argument>([] { clip::Command("bad\vname"); }, "Invalid name");
    Reject<std::invalid_argument>([] { clip::Command("tool").Flag(std::string("--a\0b", 5)); }, "Invalid name");
    Reject<std::invalid_argument>(
        [] { clip::Command("tool").AddNamespace(clip::Command("--log").Flag("--log")); },
        "--log");
    const auto engine = clip::Command("--engine").AddCommand(clip::Command("run").Option("--log", "FILE"));
    const clip::Command log("--log");
    Reject<std::invalid_argument>([&] { clip::Command("tool").AddNamespace(engine).AddNamespace(log); }, "--log");
    Reject<std::invalid_argument>([&] { clip::Command("tool").AddNamespace(log).AddNamespace(engine); }, "--log");
}

void TestValues()
{
    static_assert(clip::Number<std::uint8_t> && clip::Number<double>);
    static_assert(!clip::Number<bool> && !clip::Number<wchar_t> && !clip::Number<char16_t> && !clip::Number<const int>);
    Reject<std::invalid_argument>(
        [] { (void)clip::ParseNumber<double>("1", "rate", std::numeric_limits<double>::quiet_NaN()); },
        "bounds");
    Check(clip::ParseNumber<int>("-3", "n") == -3, "signed number");
    Check(clip::ParseNumber<double>("1.5e2", "n") > 149.99, "exponent");
    Check(clip::ParseNumber<std::uint8_t>("10", "n", 0, 10) == 10, "inclusive range");
    for (auto value : {"", " 1", "1x", "-1", "256"})
    {
        Reject([&] { (void)clip::ParseNumber<std::uint8_t>(value, "count"); }, "count");
    }
    for (auto value : {"nan", "inf", "-inf", "1e9999", "3.1s"})
    {
        Reject([&] { (void)clip::ParseNumber<double>(value, "rate"); }, "rate");
    }
    Reject([] { (void)clip::ParseNumber<int>("0", "jobs", 1); }, "jobs");
    Reject([] { (void)clip::ParseNumber<int>("11", "level", 0, 10); }, "level");
    clip::Result result;
    {
        std::string temporary = "owned";
        const std::array<std::string_view, 1> args{temporary};
        result = clip::Command("tool").Positional("FILE").Parse(args);
    }
    Check(result.Get("FILE") == "owned", "dangling argument");
}
}  // namespace
int main()
{
    TestCommands();
    TestRoutes();
    TestNamespaces();
    TestScopedHelp();
    TestDeclarations();
    TestValues();
    std::cout << "CLI tests passed\n";
}
