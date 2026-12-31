# clip

A header-only C++20 command-line parser. Include `clip/command.hpp` from
`modules/clip/code/public`. The header uses only the standard library.

## Example

Save this as `main.cpp` and compile from the checkout root.

```cpp
#include <clip/command.hpp>
#include <iostream>

int main(int argc, char** argv)
{
    clip::Command copy("copy", "Copy a file");
    copy.Positional("SOURCE").Positional("DEST", false)
        .Option("--jobs", "N", "Number of workers")
        .Flag("--force", "Replace existing files");

    clip::Command tool("tool");
    tool.AddCommand(copy).AddCommand(clip::Command("list", "List files"));

    try
    {
        const auto args = tool.Parse(argc, argv);
        if (!args.help.empty())
        {
            std::cout << args.help;
            return 0;
        }
        if (args.command == "copy")
        {
            const auto jobs = clip::ParseNumber<int>(args.Get("--jobs").value_or("1"), "--jobs", 1);
            std::cout << *args.Get("SOURCE") << " -> " << args.Get("DEST").value_or(".")
                      << " jobs=" << jobs << " force=" << args.Contains("--force") << '\n';
        }
    }
    catch (const clip::ParseError& error)
    {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
```

```sh
c++ -std=c++20 -Imodules/clip/code/public main.cpp -o tool
./tool help copy
./tool copy input.txt output.txt --jobs=4 --force
```

## Arguments and results

- A command accepts either subcommands or parameters. Parse a single command
  directly for a tool without subcommands. Subcommands can themselves have children.
- `Parse(argc, argv)` skips the executable. `Parse(std::span<const std::string_view>)`
  takes only the tokens to parse. `clip::Arguments(argc, argv)` provides views into
  the original argument strings for applications that split their command line.
- Positional arguments are required unless declared with `false`. Optional
  positionals follow required ones. Use `--` to treat subsequent tokens as positional.
- Long options take a non-empty value as `--name value` or `--name=value`.
  Values beginning with `--` are reserved. Flags take no value. Each option or flag
  can occur once. The value label is displayed in help.
- `OptionalValue("--log", "FILE")` accepts a bare `--log` as well as `--log FILE`
  and `--log=FILE`. A bare option returns an empty view from `Get`. An absent
  option returns `std::nullopt`. A following token that starts with `--` is
  left for the parser. Place positional arguments before a bare option.
- `help [COMMAND]` lists commands or describes a subcommand. A command accepts
  `--help` on its own. The caller decides where to display the returned text.
- Each parse returns an independent result with the selected command name and owned
  argument strings. `Get` returns an optional view valid while the result is alive
  and unchanged. Use `Contains` to test presence, including flags.
- `ParseNumber<T>(text, name, minimum, maximum)` accepts finite numbers in the
  inclusive range, which defaults to the type's limits. Conversion must consume
  the entire token. Negative values are valid for signed types.
- Invalid input throws `clip::ParseError`. Invalid declarations throw
  `std::invalid_argument`. The parser never prints or terminates the process.

## Builds and tests

For a CMake target, use `target_include_directories(my_target PRIVATE /path/to/clip/modules/clip/code/public)`.
To run the standalone tests from this checkout:

```sh
c++ -std=c++20 -Imodules/clip/code/public modules/clip_tests/code/private/clip_tests.cpp -o clip_tests
./clip_tests
```

With YAE, declare the package in the project's package dependencies:

```json
{"link": "https://github.com/Sunday111/clip main", "packages": ["clip"]}
```

Add `clip` to the consuming module's dependencies. From this checkout, run
`yae run clip_tests` to build and execute the same tests.
