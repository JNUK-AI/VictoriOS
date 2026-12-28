#include <iostream>
#include <iterator>
#include <wsbc/Runtime.hpp>

/// Execute a verified bytecode envelope on standard input.
int main(int argc, char** argv)
{
    if (argc != 3 || std::string_view(argv[1]) != "--run-bc" || std::string_view(argv[2]) != "-")
        return 2;
    std::string output;
    std::string diagnostic;
    const std::string input(std::istreambuf_iterator<char>(std::cin), {});
    if (wsbc::runBatch(input, output, diagnostic)) {
        std::cerr << "-:" << diagnostic << '\n';
        return 1;
    }
    std::cout << output;
    return std::cout ? 0 : 1;
}
