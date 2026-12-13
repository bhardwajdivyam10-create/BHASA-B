#pragma once

#include <string>

namespace bhasa {

struct SourceText {
    std::string text;
    std::string path;
};

SourceText read_source_file(const std::string& path);
SourceText read_source_text(const std::string& path, const std::string& text);

} // namespace bhasa

