#pragma once

#include "diagnostic.hpp"
#include "source_reader.hpp"
#include "token.hpp"

#include <vector>

namespace bhasa {

class Lexer {
public:
    explicit Lexer(SourceText source);

    std::vector<Token> scan();
    const std::vector<Diagnostic>& diagnostics() const;

private:
    SourceText source_;
    std::vector<Diagnostic> diagnostics_;
};

} // namespace bhasa
