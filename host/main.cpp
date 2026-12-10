#include "../core/session.hpp"
#include <iostream>

int main(int argc, char** argv) {
    auto& session = openpicalc::Session::current();
    auto evaluate = [&](const std::string& expression) {
        auto result = session.evaluate(expression);
        std::cout << (result.ok ? "" : "ERROR ") << result.text << std::endl;
        return result.ok;
    };
    if (argc == 2)
        return evaluate(argv[1]) ? 0 : 1;
    if (argc != 1) {
        std::cerr << "Usage: open-picalc [expression]\n";
        return 2;
    }
    std::string line;
    while (std::getline(std::cin, line))
        evaluate(line);
    return std::cin.bad() ? 1 : 0;
}
