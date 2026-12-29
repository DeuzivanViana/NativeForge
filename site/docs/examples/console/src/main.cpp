#include "stats.hpp"

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

int main() {
    std::vector<double> grades;
    std::cout << "Type grades, one per line. An empty line ends.\n> " << std::flush;
    for (std::string line; std::getline(std::cin, line) && !line.empty(); std::cout << "> " << std::flush) {
        double grade = 0.0;
        if (std::sscanf(line.c_str(), "%lf", &grade) == 1) grades.push_back(grade);
        else std::cout << "That is not a number.\n";
    }
    std::cout << "\033[1;32mAverage: " << average(grades) << "\033[0m\n";  // ANSI colours work
    return 0;
}
