#include "bhasa/source_reader.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace bhasa {

namespace {

bool valid_utf8(const std::string& text) {
    for (std::size_t i = 0; i < text.size();) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c <= 0x7f) {
            ++i;
        } else if ((c & 0xe0) == 0xc0) {
            if (i + 1 >= text.size()) return false;
            unsigned char c1 = static_cast<unsigned char>(text[i + 1]);
            if ((c1 & 0xc0) != 0x80 || c < 0xc2) return false;
            i += 2;
        } else if ((c & 0xf0) == 0xe0) {
            if (i + 2 >= text.size()) return false;
            unsigned char c1 = static_cast<unsigned char>(text[i + 1]);
            unsigned char c2 = static_cast<unsigned char>(text[i + 2]);
            if ((c1 & 0xc0) != 0x80 || (c2 & 0xc0) != 0x80) return false;
            if (c == 0xe0 && c1 < 0xa0) return false;
            if (c == 0xed && c1 >= 0xa0) return false;
            i += 3;
        } else if ((c & 0xf8) == 0xf0) {
            if (i + 3 >= text.size()) return false;
            unsigned char c1 = static_cast<unsigned char>(text[i + 1]);
            unsigned char c2 = static_cast<unsigned char>(text[i + 2]);
            unsigned char c3 = static_cast<unsigned char>(text[i + 3]);
            if ((c1 & 0xc0) != 0x80 || (c2 & 0xc0) != 0x80 || (c3 & 0xc0) != 0x80) return false;
            if (c == 0xf0 && c1 < 0x90) return false;
            if (c == 0xf4 && c1 >= 0x90) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

std::string normalize_newlines(std::string text) {
    std::string normalized;
    normalized.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            normalized.push_back('\n');
        } else {
            normalized.push_back(text[i]);
        }
    }
    return normalized;
}

} // namespace

SourceText read_source_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open source file: " + path);
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return read_source_text(path, text);
}

SourceText read_source_text(const std::string& path, const std::string& text) {
    if (!valid_utf8(text)) throw std::runtime_error("source is not valid UTF-8: " + path);
    return {normalize_newlines(text), path};
}

} // namespace bhasa
