#pragma once
#include <string>
#include <vector>

// Icon names to try for a window class, in order: the .desktop entry first, then the class itself.
std::vector<std::string> appIconNames(const std::string& windowClass);
