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

## Namespaces

Use `AddNamespace` to combine options from independently configured modules. Each
namespace starts with a distinct long option and can have its own subcommands.

```cpp
clip::Command tool("tool");
tool.Option("--size", "COUNT");
clip::Command renderer("--render");
renderer.AddCommand(clip::Command("draw", "Draw an image").Option("--size", "WIDTHxHEIGHT"));
tool.AddNamespace(std::move(renderer));
const auto args = tool.Parse(argc, argv);
```

For `tool --size 4 --render draw --size 640x480`, `args.Get("--size")` returns
`4` and `args.namespaces.at("--render").Get("--size")` returns `640x480`.
A namespace may occur once. Root options precede all namespaces. Each group
ends at the next registered marker. After `--`, markers are literal arguments.
A namespace marker cannot also be an option in any group or its subcommands.
Register namespaces on the root command alongside parameters. Put any
subcommands inside the namespaces.

Print `args.help` and exit when it is non-empty. `tool --help` lists root
parameters and all namespaces. `tool --render --help` lists rendering commands,
and `tool --render draw --help` gives the options for drawing. Help can be
requested without supplying required positional arguments in any group.
Malformed options, unknown commands and repeated markers still produce errors.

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
  argument strings. `command` is the selected name. `path` owns the sequence of
  subcommand names, excluding the application or namespace marker. For
  `tool scene inspect`, the path is `{"scene", "inspect"}` and the command is
  `"inspect"`. A command with no subcommand selected has an empty path.
  `Get` returns an optional view valid while the result is alive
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

Add `clip` to the consuming module's dependencies. To run this repository's tests with YAE,
create a locked workspace from a clean checkout and run the tests in its project worktree.

```sh
yae workspace create ../clip-workspace --project_dir "$PWD" --locked
cd ../clip-workspace/clip
yae run --frozen clip_tests
```
