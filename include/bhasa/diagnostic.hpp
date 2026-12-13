#pragma once

#include <cstddef>
#include <string>

namespace bhasa {

enum class Severity {
    Error,
    Warning
};

struct Diagnostic {
    Severity severity;
    std::string stage;
    std::string code;
    std::string message;
    std::string path;
    std::size_t line;
    std::size_t column;
    std::size_t length;
};

} // namespace bhasa

