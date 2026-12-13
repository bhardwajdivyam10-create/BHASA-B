#include "bhasa/runtime.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cinttypes>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_set>
#include <utility>

namespace bhasa {

namespace {
std::vector<std::string> program_arguments_;
std::mt19937_64 random_engine(std::random_device{}());
std::vector<std::pair<std::string, bool>> test_results_;

bool utf8_offsets(const std::string& text, std::vector<std::size_t>& offsets) {
    offsets.clear();
    offsets.push_back(0);
    std::size_t index = 0;
    while (index < text.size()) {
        const auto first = static_cast<unsigned char>(text[index]);
        std::size_t width = 0;
        if (first <= 0x7f) {
            width = 1;
        } else if (first >= 0xc2 && first <= 0xdf) {
            width = 2;
        } else if (first >= 0xe0 && first <= 0xef) {
            width = 3;
        } else if (first >= 0xf0 && first <= 0xf4) {
            width = 4;
        } else {
            return false;
        }
        if (index + width > text.size()) return false;
        for (std::size_t i = 1; i < width; ++i) {
            const auto next = static_cast<unsigned char>(text[index + i]);
            if ((next & 0xc0) != 0x80) return false;
        }
        if (width >= 3) {
            const auto second = static_cast<unsigned char>(text[index + 1]);
            if ((first == 0xe0 && second < 0xa0) ||
                (first == 0xed && second > 0x9f) ||
                (first == 0xf0 && second < 0x90) ||
                (first == 0xf4 && second > 0x8f)) {
                return false;
            }
        }
        index += width;
        offsets.push_back(index);
    }
    return true;
}

[[noreturn]] void wrong_kind(const char* expected) {
    throw RuntimeError("R0001",
                       std::string("runtime value is not ") + expected);
}

bool valid_scalar(char32_t value) {
    return value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff);
}

void append_utf8(std::string& output, char32_t value) {
    if (value <= 0x7f) {
        output.push_back(static_cast<char>(value));
    } else if (value <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (value >> 6)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
    } else if (value <= 0xffff) {
        output.push_back(static_cast<char>(0xe0 | (value >> 12)));
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
    } else {
        output.push_back(static_cast<char>(0xf0 | (value >> 18)));
        output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
    }
}

std::string value_display(const RuntimeValue& value) {
    switch (value.kind()) {
        case RuntimeValueKind::Void: return "void";
        case RuntimeValueKind::Integer:
            return std::to_string(value.as_integer());
        case RuntimeValueKind::Decimal: {
            std::ostringstream stream;
            stream << value.as_decimal();
            return stream.str();
        }
        case RuntimeValueKind::Boolean:
            return value.as_boolean() ? "true" : "false";
        case RuntimeValueKind::Character: {
            std::string text;
            append_utf8(text, value.as_character());
            return text;
        }
        case RuntimeValueKind::String:
            return value.as_string().bytes();
        case RuntimeValueKind::Array: {
            std::string result = "[";
            for (std::size_t i = 0; i < value.array_size(); ++i) {
                if (i != 0) result += ", ";
                result += value_display(value.array_at(i));
            }
            return result + "]";
        }
        case RuntimeValueKind::Map:
            return "Map(" + std::to_string(value.map_size()) + ")";
        case RuntimeValueKind::Set:
            return "Set(" + std::to_string(value.set_size()) + ")";
        case RuntimeValueKind::Record: {
            std::string result = value.record_type_name() + "{";
            bool first = true;
            for (const auto& [name, field] : value.record_fields()) {
                if (!first) result += ", ";
                first = false;
                result += name + ": " + value_display(field);
            }
            return result + "}";
        }
    }
    return "void";
}

void require_native_kind(const RuntimeValue& value, RuntimeValueKind kind,
                         const char* expected) {
    if (value.kind() != kind) {
        throw RuntimeError("R3004",
                           std::string("native argument must be ") + expected);
    }
}

std::int64_t native_integer(const RuntimeValue& value) {
    require_native_kind(value, RuntimeValueKind::Integer, "Integer");
    return value.as_integer();
}

const RuntimeString& native_string(const RuntimeValue& value) {
    require_native_kind(value, RuntimeValueKind::String, "String");
    return value.as_string();
}

} // namespace

struct RuntimeObject {
    enum class Kind {
        Array,
        Map,
        Set,
        Record
    };

    Kind kind = Kind::Array;
    std::string type_name;
    std::vector<RuntimeValue> elements;
    std::map<std::string, std::pair<RuntimeValue, RuntimeValue>> entries;
    std::map<std::string, RuntimeValue> values;
    std::map<std::string, RuntimeValue> fields;
    std::optional<RuntimeValueKind> map_key_kind;
    std::optional<RuntimeValueKind> map_value_kind;
    std::string map_value_type_name;
    std::optional<RuntimeValueKind> set_item_kind;
};

namespace {

std::string hash_key(const RuntimeValue& value) {
    if (!value.is_hashable_key()) {
        throw RuntimeError("R2012",
                           "map keys and set items must be hashable scalar values");
    }
    switch (value.kind()) {
        case RuntimeValueKind::Integer:
            return "i" + std::to_string(value.as_integer());
        case RuntimeValueKind::Decimal: {
            double number = value.as_decimal();
            if (!std::isfinite(number)) {
                throw RuntimeError("R2012",
                                   "map keys and set items cannot be non-finite Decimals");
            }
            const std::uint64_t bits = number == 0.0
                ? 0
                : std::bit_cast<std::uint64_t>(number);
            char buffer[17]{};
            const auto result = std::to_chars(
                buffer, buffer + sizeof(buffer), bits, 16);
            return "d" + std::string(
                16 - static_cast<std::size_t>(result.ptr - buffer), '0') +
                std::string(buffer, result.ptr);
        }
        case RuntimeValueKind::Boolean:
            return value.as_boolean() ? "b1" : "b0";
        case RuntimeValueKind::Character:
            return "c" + std::to_string(
                static_cast<std::uint32_t>(value.as_character()));
        case RuntimeValueKind::String: {
            static constexpr char digits[] = "0123456789abcdef";
            std::string identity = "s";
            identity.reserve(1 + value.as_string().byte_size() * 2);
            for (unsigned char byte : value.as_string().bytes()) {
                identity.push_back(digits[byte >> 4]);
                identity.push_back(digits[byte & 0x0f]);
            }
            return identity;
        }
        default:
            throw RuntimeError("R2012",
                               "map keys and set items must be hashable scalar values");
    }
}

std::string runtime_type_name(const RuntimeValue& value) {
    return value.kind() == RuntimeValueKind::Record
        ? value.record_type_name()
        : std::string{};
}

void require_collection_type(
    const RuntimeValue& value,
    const std::optional<RuntimeValueKind>& expected_kind,
    const std::string& expected_name,
    const char* role) {
    if (expected_kind &&
        (value.kind() != *expected_kind ||
         runtime_type_name(value) != expected_name)) {
        throw RuntimeError("R2013",
                           std::string("collection ") + role +
                           " has a different runtime type");
    }
}

void hash_bytes(std::uint64_t& hash, const std::string& bytes) {
    for (unsigned char byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
}

void hash_value(std::uint64_t& hash, const RuntimeValue& value) {
    const auto kind = static_cast<std::uint8_t>(value.kind());
    hash ^= kind;
    hash *= 1099511628211ULL;
    switch (value.kind()) {
        case RuntimeValueKind::Void:
            return;
        case RuntimeValueKind::Integer:
            hash_bytes(hash, std::to_string(value.as_integer()));
            return;
        case RuntimeValueKind::Decimal: {
            const double number = value.as_decimal();
            const std::uint64_t bits = number == 0.0
                ? 0
                : std::bit_cast<std::uint64_t>(number);
            for (unsigned shift = 0; shift < 64; shift += 8) {
                hash ^= static_cast<std::uint8_t>(bits >> shift);
                hash *= 1099511628211ULL;
            }
            return;
        }
        case RuntimeValueKind::Boolean:
            hash ^= value.as_boolean() ? 1 : 0;
            hash *= 1099511628211ULL;
            return;
        case RuntimeValueKind::Character: {
            const auto scalar =
                static_cast<std::uint32_t>(value.as_character());
            for (unsigned shift = 0; shift < 32; shift += 8) {
                hash ^= static_cast<std::uint8_t>(scalar >> shift);
                hash *= 1099511628211ULL;
            }
            return;
        }
        case RuntimeValueKind::String:
            hash_bytes(hash, value.as_string().bytes());
            return;
        case RuntimeValueKind::Array:
            for (std::size_t i = 0; i < value.array_size(); ++i) {
                hash_value(hash, value.array_at(i));
            }
            return;
        case RuntimeValueKind::Map:
            for (std::size_t i = 0; i < value.map_size(); ++i) {
                const RuntimeValue key = value.map_key_value_at(i);
                hash_value(hash, key);
                hash_value(hash, value.map_get(key));
            }
            return;
        case RuntimeValueKind::Set:
            for (std::size_t i = 0; i < value.set_size(); ++i) {
                hash_value(hash, value.set_item_at(i));
            }
            return;
        case RuntimeValueKind::Record:
            hash_bytes(hash, value.record_type_name());
            for (const auto& [name, field] : value.record_fields()) {
                hash_bytes(hash, name);
                hash_value(hash, field);
            }
            return;
    }
}

} // namespace

RuntimeError::RuntimeError(std::string code, std::string message)
    : std::runtime_error(std::move(message)), code_(std::move(code)) {}

const std::string& RuntimeError::code() const noexcept {
    return code_;
}

RuntimeString::RuntimeString(std::string value) : value_(std::move(value)) {}

RuntimeString RuntimeString::from_utf8(std::string value) {
    std::vector<std::size_t> offsets;
    if (!utf8_offsets(value, offsets)) {
        throw RuntimeError("R1001", "string contains invalid UTF-8");
    }
    return RuntimeString(std::move(value));
}

const std::string& RuntimeString::bytes() const noexcept {
    return value_;
}

std::size_t RuntimeString::byte_size() const noexcept {
    return value_.size();
}

std::size_t RuntimeString::length() const {
    std::vector<std::size_t> offsets;
    utf8_offsets(value_, offsets);
    return offsets.size() - 1;
}

RuntimeString RuntimeString::concat(const RuntimeString& other) const {
    std::string combined;
    combined.reserve(value_.size() + other.value_.size());
    combined.append(value_);
    combined.append(other.value_);
    return RuntimeString(std::move(combined));
}

RuntimeString RuntimeString::slice(std::size_t start,
                                   std::size_t count) const {
    std::vector<std::size_t> offsets;
    utf8_offsets(value_, offsets);
    const std::size_t characters = offsets.size() - 1;
    if (start > characters) {
        throw RuntimeError("R1002", "string slice starts past its length");
    }
    const std::size_t end = start + std::min(count, characters - start);
    return RuntimeString(value_.substr(offsets[start],
                                       offsets[end] - offsets[start]));
}

std::optional<std::size_t> RuntimeString::find(
    const RuntimeString& needle, std::size_t start) const {
    std::vector<std::size_t> offsets;
    utf8_offsets(value_, offsets);
    const std::size_t characters = offsets.size() - 1;
    if (start > characters) return std::nullopt;
    if (needle.value_.empty()) return start;

    const std::size_t byte_index = value_.find(needle.value_, offsets[start]);
    if (byte_index == std::string::npos) return std::nullopt;
    const auto found = std::lower_bound(offsets.begin(), offsets.end(), byte_index);
    if (found == offsets.end() || *found != byte_index) return std::nullopt;
    return static_cast<std::size_t>(found - offsets.begin());
}

bool operator==(const RuntimeString& left,
                const RuntimeString& right) noexcept {
    return left.value_ == right.value_;
}

bool operator!=(const RuntimeString& left,
                const RuntimeString& right) noexcept {
    return !(left == right);
}

RuntimeValue::RuntimeValue(std::shared_ptr<RuntimeObject> object)
    : storage_(std::move(object)) {}

RuntimeValue RuntimeValue::void_value() {
    return RuntimeValue();
}

RuntimeValue RuntimeValue::integer_value(std::int64_t value) {
    RuntimeValue result;
    result.storage_ = value;
    return result;
}

RuntimeValue RuntimeValue::decimal_value(double value) {
    RuntimeValue result;
    result.storage_ = value;
    return result;
}

RuntimeValue RuntimeValue::boolean_value(bool value) {
    RuntimeValue result;
    result.storage_ = value;
    return result;
}

RuntimeValue RuntimeValue::character_value(char32_t value) {
    if (!valid_scalar(value)) {
        throw RuntimeError("R1003", "character is not a Unicode scalar value");
    }
    RuntimeValue result;
    result.storage_ = value;
    return result;
}

RuntimeValue RuntimeValue::string_value(std::string value) {
    RuntimeValue result;
    result.storage_ = RuntimeString::from_utf8(std::move(value));
    return result;
}

RuntimeValueKind RuntimeValue::kind() const noexcept {
    if (std::holds_alternative<std::int64_t>(storage_)) {
        return RuntimeValueKind::Integer;
    }
    if (std::holds_alternative<double>(storage_)) {
        return RuntimeValueKind::Decimal;
    }
    if (std::holds_alternative<bool>(storage_)) {
        return RuntimeValueKind::Boolean;
    }
    if (std::holds_alternative<char32_t>(storage_)) {
        return RuntimeValueKind::Character;
    }
    if (std::holds_alternative<RuntimeString>(storage_)) {
        return RuntimeValueKind::String;
    }
    if (const auto* object =
            std::get_if<std::shared_ptr<RuntimeObject>>(&storage_)) {
        switch ((*object)->kind) {
            case RuntimeObject::Kind::Array: return RuntimeValueKind::Array;
            case RuntimeObject::Kind::Map: return RuntimeValueKind::Map;
            case RuntimeObject::Kind::Set: return RuntimeValueKind::Set;
            case RuntimeObject::Kind::Record: return RuntimeValueKind::Record;
        }
    }
    return RuntimeValueKind::Void;
}

std::int64_t RuntimeValue::as_integer() const {
    const auto* value = std::get_if<std::int64_t>(&storage_);
    if (!value) wrong_kind("Integer");
    return *value;
}

double RuntimeValue::as_decimal() const {
    const auto* value = std::get_if<double>(&storage_);
    if (!value) wrong_kind("Decimal");
    return *value;
}

bool RuntimeValue::as_boolean() const {
    const auto* value = std::get_if<bool>(&storage_);
    if (!value) wrong_kind("Boolean");
    return *value;
}

char32_t RuntimeValue::as_character() const {
    const auto* value = std::get_if<char32_t>(&storage_);
    if (!value) wrong_kind("Character");
    return *value;
}

const RuntimeString& RuntimeValue::as_string() const {
    const auto* value = std::get_if<RuntimeString>(&storage_);
    if (!value) wrong_kind("String");
    return *value;
}

std::size_t RuntimeValue::array_size() const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    return (*object)->elements.size();
}

const RuntimeValue& RuntimeValue::array_at(std::size_t index) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    if (index >= (*object)->elements.size()) {
        throw RuntimeError("R2001", "array index is out of bounds");
    }
    return (*object)->elements[index];
}

bool RuntimeValue::array_contains(const RuntimeValue& value) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    return std::any_of((*object)->elements.begin(), (*object)->elements.end(),
                       [&](const RuntimeValue& item) {
                           return item.equals(value);
                       });
}

std::int64_t RuntimeValue::array_index_of(const RuntimeValue& value) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    const auto found = std::find_if(
        (*object)->elements.begin(), (*object)->elements.end(),
        [&](const RuntimeValue& item) { return item.equals(value); });
    if (found == (*object)->elements.end()) return -1;
    return static_cast<std::int64_t>(
        found - (*object)->elements.begin());
}

std::size_t RuntimeValue::map_size() const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    return (*object)->entries.size();
}

const RuntimeValue& RuntimeValue::map_get(const RuntimeValue& key) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    require_collection_type(key, (*object)->map_key_kind, {}, "key");
    const auto found = (*object)->entries.find(hash_key(key));
    if (found == (*object)->entries.end()) {
        throw RuntimeError("R2005", "map has no matching key");
    }
    return found->second.second;
}

const RuntimeValue& RuntimeValue::map_get(const RuntimeString& key) const {
    return map_get(RuntimeValue::string_value(key.bytes()));
}

bool RuntimeValue::map_contains(const RuntimeValue& key) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    require_collection_type(key, (*object)->map_key_kind, {}, "key");
    return (*object)->entries.find(hash_key(key)) !=
           (*object)->entries.end();
}

bool RuntimeValue::map_contains(const RuntimeString& key) const {
    return map_contains(RuntimeValue::string_value(key.bytes()));
}

RuntimeValue RuntimeValue::map_key_value_at(std::size_t index) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    if (index >= (*object)->entries.size()) {
        throw RuntimeError("R2006", "map iteration index is out of bounds");
    }
    auto entry = (*object)->entries.begin();
    std::advance(entry, static_cast<std::ptrdiff_t>(index));
    return entry->second.first;
}

RuntimeString RuntimeValue::map_key_at(std::size_t index) const {
    const RuntimeValue key = map_key_value_at(index);
    return key.as_string();
}

std::size_t RuntimeValue::set_size() const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Set) {
        wrong_kind("Set");
    }
    return (*object)->values.size();
}

bool RuntimeValue::set_contains(const RuntimeString& value) const {
    return set_contains(RuntimeValue::string_value(value.bytes()));
}

bool RuntimeValue::set_contains(const RuntimeValue& value) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Set) {
        wrong_kind("Set");
    }
    require_collection_type(value, (*object)->set_item_kind, {}, "item");
    return (*object)->values.find(hash_key(value)) !=
           (*object)->values.end();
}

RuntimeValue RuntimeValue::set_item_at(std::size_t index) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Set) {
        wrong_kind("Set");
    }
    if (index >= (*object)->values.size()) {
        throw RuntimeError("R2007", "set iteration index is out of bounds");
    }
    auto value = (*object)->values.begin();
    std::advance(value, static_cast<std::ptrdiff_t>(index));
    return value->second;
}

RuntimeString RuntimeValue::set_value_at(std::size_t index) const {
    const RuntimeValue item = set_item_at(index);
    return item.as_string();
}

const std::string& RuntimeValue::record_type_name() const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Record) {
        wrong_kind("Record");
    }
    return (*object)->type_name;
}

const std::map<std::string, RuntimeValue>& RuntimeValue::record_fields() const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Record) {
        wrong_kind("Record");
    }
    return (*object)->fields;
}

const RuntimeValue& RuntimeValue::record_field(const std::string& name) const {
    const auto* object =
        std::get_if<std::shared_ptr<RuntimeObject>>(&storage_);
    if (!object || (*object)->kind != RuntimeObject::Kind::Record) {
        wrong_kind("Record");
    }
    const auto field = (*object)->fields.find(name);
    if (field == (*object)->fields.end()) {
        throw RuntimeError("R2002", "record has no field named '" + name + "'");
    }
    return field->second;
}

bool RuntimeValue::equals(const RuntimeValue& other) const {
    if (kind() != other.kind()) return false;
    switch (kind()) {
        case RuntimeValueKind::Void:
            return true;
        case RuntimeValueKind::Integer:
            return as_integer() == other.as_integer();
        case RuntimeValueKind::Decimal:
            return as_decimal() == other.as_decimal();
        case RuntimeValueKind::Boolean:
            return as_boolean() == other.as_boolean();
        case RuntimeValueKind::Character:
            return as_character() == other.as_character();
        case RuntimeValueKind::String:
            return as_string() == other.as_string();
        case RuntimeValueKind::Array:
            if (array_size() != other.array_size()) return false;
            for (std::size_t i = 0; i < array_size(); ++i) {
                if (!array_at(i).equals(other.array_at(i))) return false;
            }
            return true;
        case RuntimeValueKind::Map:
            if (map_size() != other.map_size()) return false;
            for (std::size_t i = 0; i < map_size(); ++i) {
                const RuntimeValue key = map_key_value_at(i);
                if (!other.map_contains(key) ||
                    !map_get(key).equals(other.map_get(key))) {
                    return false;
                }
            }
            return true;
        case RuntimeValueKind::Set:
            if (set_size() != other.set_size()) return false;
            for (std::size_t i = 0; i < set_size(); ++i) {
                if (!other.set_contains(set_item_at(i))) return false;
            }
            return true;
        case RuntimeValueKind::Record: {
            if (record_type_name() != other.record_type_name() ||
                record_fields().size() != other.record_fields().size()) {
                return false;
            }
            for (const auto& [name, field] : record_fields()) {
                const auto found = other.record_fields().find(name);
                if (found == other.record_fields().end() ||
                    !field.equals(found->second)) {
                    return false;
                }
            }
            return true;
        }
    }
    return false;
}

std::uint64_t RuntimeValue::hash() const {
    std::uint64_t result = 14695981039346656037ULL;
    hash_value(result, *this);
    return result;
}

bool RuntimeValue::is_hashable_key() const noexcept {
    switch (kind()) {
        case RuntimeValueKind::Integer:
        case RuntimeValueKind::Boolean:
        case RuntimeValueKind::Character:
        case RuntimeValueKind::String:
            return true;
        case RuntimeValueKind::Decimal:
            return std::isfinite(as_decimal());
        default:
            return false;
    }
}

RuntimeValue RuntimeHeap::make_array(std::vector<RuntimeValue> elements) {
    auto object = std::make_shared<RuntimeObject>();
    object->kind = RuntimeObject::Kind::Array;
    object->elements = std::move(elements);
    std::erase_if(objects_, [](const auto& allocation) {
        return allocation.expired();
    });
    objects_.push_back(object);
    ++allocations_;
    return RuntimeValue(std::move(object));
}

void RuntimeHeap::set_array(RuntimeValue& array, std::size_t index,
                            RuntimeValue value) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&array.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    auto& object = **handle;
    if (index >= object.elements.size()) {
        throw RuntimeError("R2001", "array index is out of bounds");
    }
    if (would_create_cycle(array, value)) {
        throw RuntimeError("R2009", "cyclic aggregate references are not supported");
    }
    object.elements[index] = std::move(value);
}

void RuntimeHeap::push_array(RuntimeValue& array, RuntimeValue value) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&array.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    if (would_create_cycle(array, value)) {
        throw RuntimeError("R2009", "cyclic aggregate references are not supported");
    }
    (*handle)->elements.push_back(std::move(value));
}

RuntimeValue RuntimeHeap::remove_array(RuntimeValue& array,
                                       std::size_t index) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&array.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Array) {
        wrong_kind("Array");
    }
    auto& elements = (*handle)->elements;
    if (index >= elements.size()) {
        throw RuntimeError("R2001", "array index is out of bounds");
    }
    RuntimeValue removed = std::move(elements[index]);
    elements.erase(elements.begin() + static_cast<std::ptrdiff_t>(index));
    return removed;
}

RuntimeValue RuntimeHeap::copy_array(const RuntimeValue& array) {
    if (array.kind() != RuntimeValueKind::Array) wrong_kind("Array");
    std::vector<RuntimeValue> elements;
    elements.reserve(array.array_size());
    for (std::size_t i = 0; i < array.array_size(); ++i) {
        elements.push_back(array.array_at(i));
    }
    return make_array(std::move(elements));
}

RuntimeValue RuntimeHeap::make_map() {
    auto object = std::make_shared<RuntimeObject>();
    object->kind = RuntimeObject::Kind::Map;
    std::erase_if(objects_, [](const auto& allocation) {
        return allocation.expired();
    });
    objects_.push_back(object);
    ++allocations_;
    return RuntimeValue(std::move(object));
}

void RuntimeHeap::set_map(RuntimeValue& map, const RuntimeValue& key,
                          RuntimeValue value) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&map.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    const std::string identity = hash_key(key);
    auto& object = **handle;
    require_collection_type(key, object.map_key_kind, {}, "key");
    require_collection_type(value, object.map_value_kind,
                            object.map_value_type_name, "value");
    if (would_create_cycle(map, value)) {
        throw RuntimeError("R2009", "cyclic aggregate references are not supported");
    }
    object.entries[identity] = {key, std::move(value)};
    if (!object.map_key_kind) {
        object.map_key_kind = key.kind();
        object.map_value_kind = object.entries[identity].second.kind();
        object.map_value_type_name =
            runtime_type_name(object.entries[identity].second);
    }
}

bool RuntimeHeap::remove_map(RuntimeValue& map, const RuntimeValue& key) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&map.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Map) {
        wrong_kind("Map");
    }
    require_collection_type(key, (*handle)->map_key_kind, {}, "key");
    return (*handle)->entries.erase(hash_key(key)) != 0;
}

RuntimeValue RuntimeHeap::copy_map(const RuntimeValue& map) {
    if (map.kind() != RuntimeValueKind::Map) wrong_kind("Map");
    RuntimeValue result = make_map();
    auto* target =
        std::get_if<std::shared_ptr<RuntimeObject>>(&result.storage_);
    const auto* source =
        std::get_if<std::shared_ptr<RuntimeObject>>(&map.storage_);
    (*target)->entries = (*source)->entries;
    (*target)->map_key_kind = (*source)->map_key_kind;
    (*target)->map_value_kind = (*source)->map_value_kind;
    (*target)->map_value_type_name = (*source)->map_value_type_name;
    return result;
}

RuntimeValue RuntimeHeap::make_set() {
    auto object = std::make_shared<RuntimeObject>();
    object->kind = RuntimeObject::Kind::Set;
    std::erase_if(objects_, [](const auto& allocation) {
        return allocation.expired();
    });
    objects_.push_back(object);
    ++allocations_;
    return RuntimeValue(std::move(object));
}

void RuntimeHeap::add_set(RuntimeValue& set, const RuntimeValue& value) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&set.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Set) {
        wrong_kind("Set");
    }
    const std::string identity = hash_key(value);
    auto& object = **handle;
    require_collection_type(value, object.set_item_kind, {}, "item");
    object.values.emplace(identity, value);
    if (!object.set_item_kind) object.set_item_kind = value.kind();
}

bool RuntimeHeap::remove_set(RuntimeValue& set, const RuntimeValue& value) {
    auto* handle =
        std::get_if<std::shared_ptr<RuntimeObject>>(&set.storage_);
    if (!handle || (*handle)->kind != RuntimeObject::Kind::Set) {
        wrong_kind("Set");
    }
    require_collection_type(value, (*handle)->set_item_kind, {}, "item");
    return (*handle)->values.erase(hash_key(value)) != 0;
}

RuntimeValue RuntimeHeap::copy_set(const RuntimeValue& set) {
    if (set.kind() != RuntimeValueKind::Set) wrong_kind("Set");
    RuntimeValue result = make_set();
    auto* target =
        std::get_if<std::shared_ptr<RuntimeObject>>(&result.storage_);
    const auto* source =
        std::get_if<std::shared_ptr<RuntimeObject>>(&set.storage_);
    (*target)->values = (*source)->values;
    (*target)->set_item_kind = (*source)->set_item_kind;
    return result;
}

bool RuntimeHeap::would_create_cycle(const RuntimeValue& target_value,
                                     const RuntimeValue& candidate) const {
    const auto* target =
        std::get_if<std::shared_ptr<RuntimeObject>>(&target_value.storage_);
    if (!target) return false;
    std::unordered_set<const RuntimeObject*> visited;
    std::function<bool(const RuntimeValue&)> reaches_target =
        [&](const RuntimeValue& value) {
            const auto* child =
                std::get_if<std::shared_ptr<RuntimeObject>>(&value.storage_);
            if (!child) return false;
            if (child->get() == target->get()) return true;
            if (!visited.insert(child->get()).second) return false;
            for (const RuntimeValue& item : (*child)->elements) {
                if (reaches_target(item)) return true;
            }
            for (const auto& entry : (*child)->entries) {
                if (reaches_target(entry.second.second)) return true;
            }
            for (const auto& field : (*child)->fields) {
                if (reaches_target(field.second)) return true;
            }
            return false;
        };
    return reaches_target(candidate);
}

RuntimeValue RuntimeHeap::make_record(
    std::string type_name, std::map<std::string, RuntimeValue> fields) {
    if (type_name.empty()) {
        throw RuntimeError("R2003", "record type name cannot be empty");
    }
    for (const auto& [name, value] : fields) {
        (void)value;
        if (name.empty()) {
            throw RuntimeError("R2004", "record field name cannot be empty");
        }
    }
    auto object = std::make_shared<RuntimeObject>();
    object->kind = RuntimeObject::Kind::Record;
    object->type_name = std::move(type_name);
    object->fields = std::move(fields);
    std::erase_if(objects_, [](const auto& allocation) {
        return allocation.expired();
    });
    objects_.push_back(object);
    ++allocations_;
    return RuntimeValue(std::move(object));
}

RuntimeMemorySnapshot RuntimeHeap::memory_snapshot() const {
    RuntimeMemorySnapshot snapshot;
    snapshot.allocations = allocations_;
    for (const auto& allocation : objects_) {
        const auto object = allocation.lock();
        if (!object) continue;
        ++snapshot.live_objects;
        snapshot.estimated_live_bytes += sizeof(RuntimeObject) +
            object->type_name.capacity() +
            object->map_value_type_name.capacity() +
            object->elements.capacity() * sizeof(RuntimeValue) +
            object->fields.size() *
                sizeof(std::pair<const std::string, RuntimeValue>) +
            object->entries.size() *
                sizeof(std::pair<const std::string,
                                 std::pair<RuntimeValue, RuntimeValue>>) +
            object->values.size() *
                sizeof(std::pair<const std::string, RuntimeValue>);
        for (const auto& [name, value] : object->fields) {
            (void)value;
            snapshot.estimated_live_bytes += name.capacity();
        }
        for (const auto& [key, entry] : object->entries) {
            snapshot.estimated_live_bytes += key.capacity();
            if (entry.first.kind() == RuntimeValueKind::String) {
                snapshot.estimated_live_bytes +=
                    entry.first.as_string().byte_size();
            }
        }
        for (const auto& [key, value] : object->values) {
            (void)value;
            snapshot.estimated_live_bytes += key.capacity();
        }
    }
    return snapshot;
}

bool RuntimeNativeRegistry::register_function(
    RuntimeNativeFunction function) {
    if (function.id == 0 || function.name.empty() ||
        function.minimum_arity > function.maximum_arity || !function.invoke ||
        by_id_.find(function.id) != by_id_.end() ||
        by_name_.find(function.name) != by_name_.end()) {
        return false;
    }
    by_name_.emplace(function.name, function.id);
    by_id_.emplace(function.id, std::move(function));
    return true;
}

const RuntimeNativeFunction* RuntimeNativeRegistry::find(
    std::uint32_t id) const {
    const auto found = by_id_.find(id);
    return found == by_id_.end() ? nullptr : &found->second;
}

const RuntimeNativeFunction* RuntimeNativeRegistry::find(
    const std::string& name) const {
    const auto found = by_name_.find(name);
    return found == by_name_.end() ? nullptr : find(found->second);
}

RuntimeValue RuntimeNativeRegistry::invoke(
    std::uint32_t id, RuntimeHeap& heap, std::vector<std::string>& output,
    const std::vector<RuntimeValue>& arguments) const {
    const RuntimeNativeFunction* function = find(id);
    if (!function) {
        throw RuntimeError("R3001", "native function id is not registered");
    }
    if (arguments.size() < function->minimum_arity ||
        arguments.size() > function->maximum_arity) {
        throw RuntimeError("R3002",
                           "native function '" + function->name +
                           "' received the wrong number of arguments");
    }
    return function->invoke(heap, output, arguments);
}

std::optional<RuntimeNativeId> runtime_native_id(const std::string& name) {
    if (name == "text_length") return RuntimeNativeId::TextLength;
    if (name == "text_find") return RuntimeNativeId::TextFind;
    if (name == "text_slice") return RuntimeNativeId::TextSlice;
    if (name == "array_size") return RuntimeNativeId::ArraySize;
    if (name == "array_set") return RuntimeNativeId::ArraySet;
    if (name == "array_push") return RuntimeNativeId::ArrayPush;
    if (name == "map_new") return RuntimeNativeId::MapNew;
    if (name == "map_set") return RuntimeNativeId::MapSet;
    if (name == "map_get") return RuntimeNativeId::MapGet;
    if (name == "map_contains") return RuntimeNativeId::MapContains;
    if (name == "map_keys") return RuntimeNativeId::MapKeys;
    if (name == "set_new") return RuntimeNativeId::SetNew;
    if (name == "set_add") return RuntimeNativeId::SetAdd;
    if (name == "set_contains") return RuntimeNativeId::SetContains;
    if (name == "set_items") return RuntimeNativeId::SetItems;
    if (name == "collection_length") return RuntimeNativeId::CollectionLength;
    if (name == "collection_at") return RuntimeNativeId::CollectionAt;
    if (name == "show") return RuntimeNativeId::Show;
    if (name == "record_get") return RuntimeNativeId::RecordGet;
    if (name == "array_remove") return RuntimeNativeId::ArrayRemove;
    if (name == "array_contains") return RuntimeNativeId::ArrayContains;
    if (name == "array_index_of") return RuntimeNativeId::ArrayIndexOf;
    if (name == "array_copy") return RuntimeNativeId::ArrayCopy;
    if (name == "map_remove") return RuntimeNativeId::MapRemove;
    if (name == "map_copy") return RuntimeNativeId::MapCopy;
    if (name == "set_remove") return RuntimeNativeId::SetRemove;
    if (name == "set_copy") return RuntimeNativeId::SetCopy;
    if (name == "print") return RuntimeNativeId::CorePrint;
    if (name == "println") return RuntimeNativeId::CorePrintln;
    if (name == "input") return RuntimeNativeId::CoreInput;
    if (name == "type_name") return RuntimeNativeId::CoreTypeName;
    if (name == "to_integer") return RuntimeNativeId::CoreToInteger;
    if (name == "to_decimal") return RuntimeNativeId::CoreToDecimal;
    if (name == "to_string") return RuntimeNativeId::CoreToString;
    if (name == "assert") return RuntimeNativeId::CoreAssert;
    if (name == "raise_error") return RuntimeNativeId::CoreError;
    if (name == "abs" || name == "math_abs") return RuntimeNativeId::MathAbs;
    if (name == "min" || name == "math_min") return RuntimeNativeId::MathMin;
    if (name == "max" || name == "math_max") return RuntimeNativeId::MathMax;
    if (name == "pow" || name == "math_pow") return RuntimeNativeId::MathPow;
    if (name == "sqrt" || name == "math_sqrt") return RuntimeNativeId::MathSqrt;
    if (name == "floor" || name == "math_floor") return RuntimeNativeId::MathFloor;
    if (name == "ceil" || name == "math_ceil") return RuntimeNativeId::MathCeil;
    if (name == "round" || name == "math_round") return RuntimeNativeId::MathRound;
    if (name == "sin" || name == "math_sin") return RuntimeNativeId::MathSin;
    if (name == "cos" || name == "math_cos") return RuntimeNativeId::MathCos;
    if (name == "tan" || name == "math_tan") return RuntimeNativeId::MathTan;
    if (name == "log" || name == "math_log") return RuntimeNativeId::MathLog;
    if (name == "exp" || name == "math_exp") return RuntimeNativeId::MathExp;
    if (name == "math_pi") return RuntimeNativeId::MathPi;
    if (name == "is_finite" || name == "math_is_finite") return RuntimeNativeId::MathIsFinite;
    if (name == "is_integer" || name == "math_is_integer") return RuntimeNativeId::MathIsInteger;
    if (name == "text_contains") return RuntimeNativeId::TextContains;
    if (name == "text_replace") return RuntimeNativeId::TextReplace;
    if (name == "text_split") return RuntimeNativeId::TextSplit;
    if (name == "text_join") return RuntimeNativeId::TextJoin;
    if (name == "text_trim") return RuntimeNativeId::TextTrim;
    if (name == "text_upper") return RuntimeNativeId::TextUpper;
    if (name == "text_lower") return RuntimeNativeId::TextLower;
    if (name == "text_compare") return RuntimeNativeId::TextCompare;
    if (name == "array_sort") return RuntimeNativeId::CollectionArraySort;
    if (name == "array_find") return RuntimeNativeId::CollectionArrayFind;
    if (name == "map_keys_all") return RuntimeNativeId::CollectionMapKeys;
    if (name == "map_values_all") return RuntimeNativeId::CollectionMapValues;
    if (name == "set_items_all") return RuntimeNativeId::CollectionSetItems;
    if (name == "collection_copy") return RuntimeNativeId::CollectionCopy;
    if (name == "collection_equals") return RuntimeNativeId::CollectionEquals;
    if (name == "fs_read") return RuntimeNativeId::FsRead;
    if (name == "fs_write") return RuntimeNativeId::FsWrite;
    if (name == "fs_append") return RuntimeNativeId::FsAppend;
    if (name == "fs_exists") return RuntimeNativeId::FsExists;
    if (name == "fs_list") return RuntimeNativeId::FsList;
    if (name == "fs_base_name") return RuntimeNativeId::FsBaseName;
    if (name == "fs_dir_name") return RuntimeNativeId::FsDirName;
    if (name == "fs_make_dir") return RuntimeNativeId::FsMakeDir;
    if (name == "time_now") return RuntimeNativeId::TimeNow;
    if (name == "time_steady") return RuntimeNativeId::TimeSteady;
    if (name == "time_format") return RuntimeNativeId::TimeFormat;
    if (name == "time_from_millis") return RuntimeNativeId::TimeFromMillis;
    if (name == "random_seed") return RuntimeNativeId::RandomSeed;
    if (name == "random_integer") return RuntimeNativeId::RandomInteger;
    if (name == "random_decimal") return RuntimeNativeId::RandomDecimal;
    if (name == "random_boolean") return RuntimeNativeId::RandomBoolean;
    if (name == "system_arguments") return RuntimeNativeId::SystemArguments;
    if (name == "system_environment") return RuntimeNativeId::SystemEnvironment;
    if (name == "system_platform") return RuntimeNativeId::SystemPlatform;
    if (name == "system_exit") return RuntimeNativeId::SystemExit;
    if (name == "system_runtime") return RuntimeNativeId::SystemRuntime;
    if (name == "test_register") return RuntimeNativeId::TestRegister;
    if (name == "test_assert") return RuntimeNativeId::TestAssert;
    if (name == "test_run") return RuntimeNativeId::TestRun;
    if (name == "test_report") return RuntimeNativeId::TestReport;
    return std::nullopt;
}

const char* runtime_native_name(RuntimeNativeId id) {
    switch (id) {
        case RuntimeNativeId::TextLength: return "text_length";
        case RuntimeNativeId::TextFind: return "text_find";
        case RuntimeNativeId::TextSlice: return "text_slice";
        case RuntimeNativeId::ArraySize: return "array_size";
        case RuntimeNativeId::ArraySet: return "array_set";
        case RuntimeNativeId::ArrayPush: return "array_push";
        case RuntimeNativeId::MapNew: return "map_new";
        case RuntimeNativeId::MapSet: return "map_set";
        case RuntimeNativeId::MapGet: return "map_get";
        case RuntimeNativeId::MapContains: return "map_contains";
        case RuntimeNativeId::MapKeys: return "map_keys";
        case RuntimeNativeId::SetNew: return "set_new";
        case RuntimeNativeId::SetAdd: return "set_add";
        case RuntimeNativeId::SetContains: return "set_contains";
        case RuntimeNativeId::SetItems: return "set_items";
        case RuntimeNativeId::CollectionLength: return "collection_length";
        case RuntimeNativeId::CollectionAt: return "collection_at";
        case RuntimeNativeId::Show: return "show";
        case RuntimeNativeId::RecordMake: return "record_make";
        case RuntimeNativeId::RecordGet: return "record_get";
        case RuntimeNativeId::ArrayRemove: return "array_remove";
        case RuntimeNativeId::ArrayContains: return "array_contains";
        case RuntimeNativeId::ArrayIndexOf: return "array_index_of";
        case RuntimeNativeId::ArrayCopy: return "array_copy";
        case RuntimeNativeId::MapRemove: return "map_remove";
        case RuntimeNativeId::MapCopy: return "map_copy";
        case RuntimeNativeId::SetRemove: return "set_remove";
        case RuntimeNativeId::SetCopy: return "set_copy";
        case RuntimeNativeId::CorePrint: return "print";
        case RuntimeNativeId::CorePrintln: return "println";
        case RuntimeNativeId::CoreInput: return "input";
        case RuntimeNativeId::CoreTypeName: return "type_name";
        case RuntimeNativeId::CoreToInteger: return "to_integer";
        case RuntimeNativeId::CoreToDecimal: return "to_decimal";
        case RuntimeNativeId::CoreToString: return "to_string";
        case RuntimeNativeId::CoreAssert: return "assert";
        case RuntimeNativeId::CoreError: return "raise_error";
        case RuntimeNativeId::MathAbs: return "math_abs";
        case RuntimeNativeId::MathMin: return "math_min";
        case RuntimeNativeId::MathMax: return "math_max";
        case RuntimeNativeId::MathPow: return "math_pow";
        case RuntimeNativeId::MathSqrt: return "math_sqrt";
        case RuntimeNativeId::MathFloor: return "math_floor";
        case RuntimeNativeId::MathCeil: return "math_ceil";
        case RuntimeNativeId::MathRound: return "math_round";
        case RuntimeNativeId::MathSin: return "math_sin";
        case RuntimeNativeId::MathCos: return "math_cos";
        case RuntimeNativeId::MathTan: return "math_tan";
        case RuntimeNativeId::MathLog: return "math_log";
        case RuntimeNativeId::MathExp: return "math_exp";
        case RuntimeNativeId::MathPi: return "math_pi";
        case RuntimeNativeId::MathIsFinite: return "math_is_finite";
        case RuntimeNativeId::MathIsInteger: return "math_is_integer";
        case RuntimeNativeId::TextContains: return "text_contains";
        case RuntimeNativeId::TextReplace: return "text_replace";
        case RuntimeNativeId::TextSplit: return "text_split";
        case RuntimeNativeId::TextJoin: return "text_join";
        case RuntimeNativeId::TextTrim: return "text_trim";
        case RuntimeNativeId::TextUpper: return "text_upper";
        case RuntimeNativeId::TextLower: return "text_lower";
        case RuntimeNativeId::TextCompare: return "text_compare";
        case RuntimeNativeId::CollectionArraySort: return "array_sort";
        case RuntimeNativeId::CollectionArrayFind: return "array_find";
        case RuntimeNativeId::CollectionArrayFilter: return "array_filter";
        case RuntimeNativeId::CollectionArrayMap: return "array_map";
        case RuntimeNativeId::CollectionMapKeys: return "map_keys_all";
        case RuntimeNativeId::CollectionMapValues: return "map_values_all";
        case RuntimeNativeId::CollectionSetItems: return "set_items_all";
        case RuntimeNativeId::CollectionCopy: return "collection_copy";
        case RuntimeNativeId::CollectionEquals: return "collection_equals";
        case RuntimeNativeId::FsRead: return "fs_read";
        case RuntimeNativeId::FsWrite: return "fs_write";
        case RuntimeNativeId::FsAppend: return "fs_append";
        case RuntimeNativeId::FsExists: return "fs_exists";
        case RuntimeNativeId::FsList: return "fs_list";
        case RuntimeNativeId::FsBaseName: return "fs_base_name";
        case RuntimeNativeId::FsDirName: return "fs_dir_name";
        case RuntimeNativeId::FsMakeDir: return "fs_make_dir";
        case RuntimeNativeId::TimeNow: return "time_now";
        case RuntimeNativeId::TimeSteady: return "time_steady";
        case RuntimeNativeId::TimeFormat: return "time_format";
        case RuntimeNativeId::TimeFromMillis: return "time_from_millis";
        case RuntimeNativeId::RandomSeed: return "random_seed";
        case RuntimeNativeId::RandomInteger: return "random_integer";
        case RuntimeNativeId::RandomDecimal: return "random_decimal";
        case RuntimeNativeId::RandomBoolean: return "random_boolean";
        case RuntimeNativeId::SystemArguments: return "system_arguments";
        case RuntimeNativeId::SystemEnvironment: return "system_environment";
        case RuntimeNativeId::SystemPlatform: return "system_platform";
        case RuntimeNativeId::SystemExit: return "system_exit";
        case RuntimeNativeId::SystemRuntime: return "system_runtime";
        case RuntimeNativeId::TestRegister: return "test_register";
        case RuntimeNativeId::TestAssert: return "test_assert";
        case RuntimeNativeId::TestRun: return "test_run";
        case RuntimeNativeId::TestReport: return "test_report";
    }
    return "unknown";
}

std::pair<std::size_t, std::size_t> runtime_native_arity(RuntimeNativeId id) {
    switch (id) {
        case RuntimeNativeId::MapNew:
        case RuntimeNativeId::SetNew:
        case RuntimeNativeId::MathPi:
        case RuntimeNativeId::TimeNow:
        case RuntimeNativeId::TimeSteady:
        case RuntimeNativeId::RandomBoolean:
        case RuntimeNativeId::SystemArguments:
        case RuntimeNativeId::SystemPlatform:
        case RuntimeNativeId::SystemRuntime:
        case RuntimeNativeId::CoreInput:
        case RuntimeNativeId::TestRun:
        case RuntimeNativeId::TestReport:
            return {0, 0};
        case RuntimeNativeId::TextLength:
        case RuntimeNativeId::ArraySize:
        case RuntimeNativeId::MapKeys:
        case RuntimeNativeId::SetItems:
        case RuntimeNativeId::CollectionLength:
        case RuntimeNativeId::ArrayCopy:
        case RuntimeNativeId::MapCopy:
        case RuntimeNativeId::SetCopy:
        case RuntimeNativeId::CoreTypeName:
        case RuntimeNativeId::CoreToInteger:
        case RuntimeNativeId::CoreToDecimal:
        case RuntimeNativeId::CoreToString:
        case RuntimeNativeId::CorePrint:
        case RuntimeNativeId::CorePrintln:
        case RuntimeNativeId::CoreError:
        case RuntimeNativeId::MathAbs:
        case RuntimeNativeId::MathSqrt:
        case RuntimeNativeId::MathFloor:
        case RuntimeNativeId::MathCeil:
        case RuntimeNativeId::MathRound:
        case RuntimeNativeId::MathSin:
        case RuntimeNativeId::MathCos:
        case RuntimeNativeId::MathTan:
        case RuntimeNativeId::MathLog:
        case RuntimeNativeId::MathExp:
        case RuntimeNativeId::MathIsFinite:
        case RuntimeNativeId::MathIsInteger:
        case RuntimeNativeId::TextTrim:
        case RuntimeNativeId::TextUpper:
        case RuntimeNativeId::TextLower:
        case RuntimeNativeId::CollectionCopy:
        case RuntimeNativeId::CollectionArraySort:
        case RuntimeNativeId::CollectionMapKeys:
        case RuntimeNativeId::CollectionMapValues:
        case RuntimeNativeId::CollectionSetItems:
        case RuntimeNativeId::FsRead:
        case RuntimeNativeId::FsExists:
        case RuntimeNativeId::FsList:
        case RuntimeNativeId::FsBaseName:
        case RuntimeNativeId::FsDirName:
        case RuntimeNativeId::FsMakeDir:
        case RuntimeNativeId::RandomSeed:
        case RuntimeNativeId::SystemEnvironment:
        case RuntimeNativeId::SystemExit:
        case RuntimeNativeId::TestRegister:
            return {1, 1};
        case RuntimeNativeId::TextFind:
        case RuntimeNativeId::ArrayPush:
        case RuntimeNativeId::MapGet:
        case RuntimeNativeId::MapContains:
        case RuntimeNativeId::SetAdd:
        case RuntimeNativeId::SetContains:
        case RuntimeNativeId::CollectionAt:
        case RuntimeNativeId::RecordGet:
        case RuntimeNativeId::ArrayContains:
        case RuntimeNativeId::ArrayIndexOf:
        case RuntimeNativeId::SetRemove:
        case RuntimeNativeId::ArrayRemove:
        case RuntimeNativeId::MapRemove:
        case RuntimeNativeId::MathMin:
        case RuntimeNativeId::MathMax:
        case RuntimeNativeId::MathPow:
        case RuntimeNativeId::TextContains:
        case RuntimeNativeId::TextSplit:
        case RuntimeNativeId::TextJoin:
        case RuntimeNativeId::TextCompare:
        case RuntimeNativeId::CollectionArrayFind:
        case RuntimeNativeId::CollectionEquals:
        case RuntimeNativeId::FsWrite:
        case RuntimeNativeId::FsAppend:
        case RuntimeNativeId::TimeFormat:
        case RuntimeNativeId::RandomInteger:
        case RuntimeNativeId::RandomDecimal:
            return {2, 2};
        case RuntimeNativeId::TextSlice:
        case RuntimeNativeId::TextReplace:
        case RuntimeNativeId::ArraySet:
        case RuntimeNativeId::MapSet:
            return {3, 3};
        case RuntimeNativeId::CoreAssert:
            return {1, 3};
        case RuntimeNativeId::TestAssert:
            return {1, 3};
        case RuntimeNativeId::TimeFromMillis:
            return {1, 1};
        case RuntimeNativeId::Show:
            return {1, 1};
        case RuntimeNativeId::RecordMake:
            return {1, static_cast<std::size_t>(-1)};
    }
    return {0, 0};
}

void install_core_native_functions(RuntimeNativeRegistry& registry) {
    auto add = [&](RuntimeNativeId id, std::size_t min_arity,
                   std::size_t max_arity,
                   auto callback) {
        if (!registry.register_function({
                static_cast<std::uint32_t>(id), runtime_native_name(id),
                min_arity, max_arity, callback})) {
            throw RuntimeError("R3003", "duplicate or invalid native registration");
        }
    };
    add(RuntimeNativeId::TextLength, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::integer_value(
                static_cast<std::int64_t>(native_string(args[0]).length()));
        });
    add(RuntimeNativeId::TextFind, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const auto found = native_string(args[0]).find(native_string(args[1]));
            return RuntimeValue::integer_value(
                found ? static_cast<std::int64_t>(*found) : -1);
        });
    add(RuntimeNativeId::TextSlice, 3, 3,
        [](RuntimeHeap&, auto&, const auto& args) {
            const auto start = native_integer(args[1]);
            const auto count = native_integer(args[2]);
            if (start < 0 || count < 0) {
                throw RuntimeError("R1002", "string slice indexes cannot be negative");
            }
            return RuntimeValue::string_value(
                native_string(args[0]).slice(static_cast<std::size_t>(start),
                                             static_cast<std::size_t>(count)).bytes());
        });
    add(RuntimeNativeId::ArraySize, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Array) {
                throw RuntimeError("R0001", "runtime value is not Array");
            }
            return RuntimeValue::integer_value(
                static_cast<std::int64_t>(args[0].array_size()));
        });
    add(RuntimeNativeId::ArraySet, 3, 3,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            const auto index = native_integer(args[1]);
            if (index < 0) throw RuntimeError("R2001", "array index is out of bounds");
            RuntimeValue array = args[0];
            heap.set_array(array, static_cast<std::size_t>(index), args[2]);
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::ArrayPush, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            RuntimeValue array = args[0];
            heap.push_array(array, args[1]);
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::ArrayRemove, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            const auto index = native_integer(args[1]);
            if (index < 0) {
                throw RuntimeError("R2001", "array index is out of bounds");
            }
            RuntimeValue array = args[0];
            return heap.remove_array(
                array, static_cast<std::size_t>(index));
        });
    add(RuntimeNativeId::ArrayContains, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                args[0].array_contains(args[1]));
        });
    add(RuntimeNativeId::ArrayIndexOf, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::integer_value(
                args[0].array_index_of(args[1]));
        });
    add(RuntimeNativeId::ArrayCopy, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            return heap.copy_array(args[0]);
        });
    add(RuntimeNativeId::MapNew, 0, 0,
        [](RuntimeHeap& heap, auto&, const auto&) {
            return heap.make_map();
        });
    add(RuntimeNativeId::MapSet, 3, 3,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            RuntimeValue map = args[0];
            heap.set_map(map, args[1], args[2]);
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::MapGet, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return args[0].map_get(args[1]);
        });
    add(RuntimeNativeId::MapContains, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                args[0].map_contains(args[1]));
        });
    add(RuntimeNativeId::MapKeys, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            std::vector<RuntimeValue> keys;
            for (std::size_t i = 0; i < args[0].map_size(); ++i) {
                keys.push_back(args[0].map_key_value_at(i));
            }
            return heap.make_array(std::move(keys));
        });
    add(RuntimeNativeId::MapRemove, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            RuntimeValue map = args[0];
            return RuntimeValue::boolean_value(
                heap.remove_map(map, args[1]));
        });
    add(RuntimeNativeId::MapCopy, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            return heap.copy_map(args[0]);
        });
    add(RuntimeNativeId::SetNew, 0, 0,
        [](RuntimeHeap& heap, auto&, const auto&) {
            return heap.make_set();
        });
    add(RuntimeNativeId::SetAdd, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            RuntimeValue set = args[0];
            heap.add_set(set, args[1]);
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::SetContains, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                args[0].set_contains(args[1]));
        });
    add(RuntimeNativeId::SetItems, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            std::vector<RuntimeValue> items;
            for (std::size_t i = 0; i < args[0].set_size(); ++i) {
                items.push_back(args[0].set_item_at(i));
            }
            return heap.make_array(std::move(items));
        });
    add(RuntimeNativeId::SetRemove, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            RuntimeValue set = args[0];
            return RuntimeValue::boolean_value(
                heap.remove_set(set, args[1]));
        });
    add(RuntimeNativeId::SetCopy, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            return heap.copy_set(args[0]);
        });
    add(RuntimeNativeId::CollectionLength, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::size_t size = 0;
            if (args[0].kind() == RuntimeValueKind::Array) {
                size = args[0].array_size();
            } else if (args[0].kind() == RuntimeValueKind::Map) {
                size = args[0].map_size();
            } else if (args[0].kind() == RuntimeValueKind::Set) {
                size = args[0].set_size();
            } else {
                throw RuntimeError("R0001", "value is not an iterable collection");
            }
            return RuntimeValue::integer_value(static_cast<std::int64_t>(size));
        });
    add(RuntimeNativeId::CollectionAt, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const auto index = native_integer(args[1]);
            if (index < 0) {
                throw RuntimeError("R2006", "collection index is out of bounds");
            }
            const std::size_t offset = static_cast<std::size_t>(index);
            if (args[0].kind() == RuntimeValueKind::Array) {
                return args[0].array_at(offset);
            }
            if (args[0].kind() == RuntimeValueKind::Map) {
                return args[0].map_key_value_at(offset);
            }
            if (args[0].kind() == RuntimeValueKind::Set) {
                return args[0].set_item_at(offset);
            }
            throw RuntimeError("R0001", "value is not an iterable collection");
        });
    add(RuntimeNativeId::Show, 1, 1,
        [](RuntimeHeap&, auto& output, const auto& args) {
            output.push_back(value_display(args[0]));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::RecordMake, 1, static_cast<std::size_t>(-1),
        [](RuntimeHeap& heap, auto&, const auto& args) {
            const std::string& descriptor = native_string(args[0]).bytes();
            std::vector<std::string> components;
            std::size_t start = 0;
            while (true) {
                const std::size_t separator = descriptor.find('|', start);
                components.push_back(descriptor.substr(
                    start, separator == std::string::npos
                        ? std::string::npos : separator - start));
                if (separator == std::string::npos) break;
                start = separator + 1;
            }
            if (components.size() != args.size() ||
                components.empty() || components[0].empty()) {
                throw RuntimeError("R2011", "invalid record construction layout");
            }
            std::map<std::string, RuntimeValue> fields;
            for (std::size_t i = 1; i < components.size(); ++i) {
                if (!fields.emplace(components[i], args[i]).second) {
                    throw RuntimeError("R2012", "duplicate record field in layout");
                }
            }
            return heap.make_record(components[0], std::move(fields));
        });
    add(RuntimeNativeId::RecordGet, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return args[0].record_field(native_string(args[1]).bytes());
        });
    add(RuntimeNativeId::CorePrint, 1, 1,
        [](RuntimeHeap&, auto& output, const auto& args) {
            output.push_back(value_display(args[0]));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::CorePrintln, 1, 1,
        [](RuntimeHeap&, auto& output, const auto& args) {
            output.push_back(value_display(args[0]));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::CoreInput, 0, 0,
        [](RuntimeHeap&, auto& output, const auto&) {
            // Output is normally collected by the VM and printed by the CLI
            // after execution. Flush it before blocking for stdin so prompts
            // are visible while the program is waiting for the user.
            for (const auto& line : output) {
                std::cout << line << '\n';
            }
            if (!output.empty()) {
                std::cout.flush();
                output.clear();
            }

            std::string line;
            if (!std::getline(std::cin, line)) {
                throw RuntimeError(
                    "R4003",
                    "no input available on standard input (stdin reached EOF)");
            }
            return RuntimeValue::string_value(line);
        });
    add(RuntimeNativeId::CoreTypeName, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            const char* name = "Unknown";
            switch (args[0].kind()) {
                case RuntimeValueKind::Void: name = "Void"; break;
                case RuntimeValueKind::Integer: name = "Integer"; break;
                case RuntimeValueKind::Decimal: name = "Decimal"; break;
                case RuntimeValueKind::Boolean: name = "Boolean"; break;
                case RuntimeValueKind::Character: name = "Character"; break;
                case RuntimeValueKind::String: name = "String"; break;
                case RuntimeValueKind::Array: name = "Array"; break;
                case RuntimeValueKind::Map: name = "Map"; break;
                case RuntimeValueKind::Set: name = "Set"; break;
                case RuntimeValueKind::Record:
                    name = args[0].record_type_name().c_str();
                    break;
            }
            return RuntimeValue::string_value(name);
        });
    add(RuntimeNativeId::CoreToInteger, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Integer) {
                return args[0];
            }
            if (args[0].kind() == RuntimeValueKind::Decimal) {
                double value = args[0].as_decimal();
                if (!std::isfinite(value) ||
                    value < static_cast<double>(INT64_MIN) ||
                    value > static_cast<double>(INT64_MAX)) {
                    throw RuntimeError("R4001", "decimal cannot be converted to Integer");
                }
                return RuntimeValue::integer_value(static_cast<std::int64_t>(value));
            }
            if (args[0].kind() == RuntimeValueKind::String) {
                const std::string& text = args[0].as_string().bytes();
                std::size_t first = 0;
                while (first < text.size() &&
                       (text[first] == ' ' || text[first] == '\t' ||
                        text[first] == '\r' || text[first] == '\n')) {
                    ++first;
                }
                std::size_t last = text.size();
                while (last > first &&
                       (text[last - 1] == ' ' || text[last - 1] == '\t' ||
                        text[last - 1] == '\r' || text[last - 1] == '\n')) {
                    --last;
                }
                if (first == last) {
                    throw RuntimeError("R4001", "string cannot be converted to Integer");
                }

                std::string numeric = text.substr(first, last - first);
                bool negative = !numeric.empty() && numeric.front() == '-';
                if (!numeric.empty() && numeric.front() == '+') {
                    numeric.erase(numeric.begin());
                }
                if (negative && numeric.size() > 1) {
                    // Keep the sign for from_chars.
                } else if (negative) {
                    // A lone "-" is validated below.
                }
                if (numeric.empty() ||
                    (!negative &&
                     std::any_of(numeric.begin(), numeric.end(),
                                 [](unsigned char c) { return c < '0' || c > '9'; })) ||
                    (negative &&
                     (numeric.size() == 1 ||
                      std::any_of(numeric.begin() + 1, numeric.end(),
                                  [](unsigned char c) {
                                      return c < '0' || c > '9';
                                  })))) {
                    throw RuntimeError("R4001", "string cannot be converted to Integer");
                }

                std::int64_t value = 0;
                const char* begin = numeric.data();
                const char* end = begin + numeric.size();
                const auto parsed = std::from_chars(begin, end, value);
                if (parsed.ec != std::errc{} || parsed.ptr != end) {
                    throw RuntimeError("R4001", "string cannot be converted to Integer");
                }
                return RuntimeValue::integer_value(value);
            }
            throw RuntimeError("R4001", "value cannot be converted to Integer");
        });
    add(RuntimeNativeId::CoreToDecimal, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Decimal) return args[0];
            if (args[0].kind() == RuntimeValueKind::Integer) {
                return RuntimeValue::decimal_value(
                    static_cast<double>(args[0].as_integer()));
            }
            if (args[0].kind() == RuntimeValueKind::String) {
                char* end = nullptr;
                const std::string& text = args[0].as_string().bytes();
                double value = std::strtod(text.c_str(), &end);
                if (end != text.c_str() + text.size() || !std::isfinite(value)) {
                    throw RuntimeError("R4002", "string cannot be converted to Decimal");
                }
                return RuntimeValue::decimal_value(value);
            }
            throw RuntimeError("R4002", "value cannot be converted to Decimal");
        });
    add(RuntimeNativeId::CoreToString, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::string_value(value_display(args[0]));
        });
    add(RuntimeNativeId::CoreAssert, 1, 3,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (!args[0].as_boolean()) {
                const std::string message = args.size() > 1
                    ? value_display(args[1]) : "assertion failed";
                throw RuntimeError("R4003", message);
            }
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::CoreError, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            throw RuntimeError("R4004",
                               "BHASA B runtime error: " +
                               value_display(args[0]));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::MathAbs, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Integer) {
                std::int64_t value = args[0].as_integer();
                if (value == INT64_MIN) throw RuntimeError("R4101", "integer absolute value overflow");
                return RuntimeValue::integer_value(value < 0 ? -value : value);
            }
            if (args[0].kind() == RuntimeValueKind::Decimal) {
                return RuntimeValue::decimal_value(std::fabs(args[0].as_decimal()));
            }
            throw RuntimeError("R4101", "abs requires Integer or Decimal");
        });
    add(RuntimeNativeId::MathMin, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Integer &&
                args[1].kind() == RuntimeValueKind::Integer) {
                return RuntimeValue::integer_value(
                    std::min(args[0].as_integer(), args[1].as_integer()));
            }
            if (args[0].kind() == RuntimeValueKind::Decimal &&
                args[1].kind() == RuntimeValueKind::Decimal) {
                return RuntimeValue::decimal_value(
                    std::min(args[0].as_decimal(), args[1].as_decimal()));
            }
            throw RuntimeError("R4101", "min requires matching numeric values");
        });
    add(RuntimeNativeId::MathMax, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Integer &&
                args[1].kind() == RuntimeValueKind::Integer) {
                return RuntimeValue::integer_value(
                    std::max(args[0].as_integer(), args[1].as_integer()));
            }
            if (args[0].kind() == RuntimeValueKind::Decimal &&
                args[1].kind() == RuntimeValueKind::Decimal) {
                return RuntimeValue::decimal_value(
                    std::max(args[0].as_decimal(), args[1].as_decimal()));
            }
            throw RuntimeError("R4101", "max requires matching numeric values");
        });
    add(RuntimeNativeId::MathPow, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal ||
                args[1].kind() != RuntimeValueKind::Decimal) {
                throw RuntimeError("R4102", "pow requires Decimal operands");
            }
            double value = std::pow(args[0].as_decimal(), args[1].as_decimal());
            if (!std::isfinite(value)) throw RuntimeError("R4102", "pow produced a non-finite result");
            return RuntimeValue::decimal_value(value);
        });
    add(RuntimeNativeId::MathSqrt, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            double value = args[0].kind() == RuntimeValueKind::Decimal
                ? args[0].as_decimal()
                : args[0].kind() == RuntimeValueKind::Integer
                    ? static_cast<double>(args[0].as_integer()) : 0.0;
            if (args[0].kind() == RuntimeValueKind::Void ||
                args[0].kind() == RuntimeValueKind::Boolean ||
                args[0].kind() == RuntimeValueKind::String ||
                args[0].kind() == RuntimeValueKind::Array ||
                args[0].kind() == RuntimeValueKind::Map ||
                args[0].kind() == RuntimeValueKind::Set ||
                args[0].kind() == RuntimeValueKind::Record ||
                args[0].kind() == RuntimeValueKind::Character ||
                value < 0.0) {
                throw RuntimeError("R4103", "sqrt requires a non-negative numeric value");
            }
            return RuntimeValue::decimal_value(std::sqrt(value));
        });
    add(RuntimeNativeId::MathFloor, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4104", "floor requires Decimal");
            return RuntimeValue::integer_value(
                static_cast<std::int64_t>(std::floor(args[0].as_decimal())));
        });
    add(RuntimeNativeId::MathCeil, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4104", "ceil requires Decimal");
            return RuntimeValue::integer_value(
                static_cast<std::int64_t>(std::ceil(args[0].as_decimal())));
        });
    add(RuntimeNativeId::MathRound, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4104", "round requires Decimal");
            return RuntimeValue::integer_value(
                static_cast<std::int64_t>(std::round(args[0].as_decimal())));
        });
    add(RuntimeNativeId::MathSin, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4105", "sin requires Decimal");
            return RuntimeValue::decimal_value(std::sin(args[0].as_decimal()));
        });
    add(RuntimeNativeId::MathCos, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4105", "cos requires Decimal");
            return RuntimeValue::decimal_value(std::cos(args[0].as_decimal()));
        });
    add(RuntimeNativeId::MathTan, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4105", "tan requires Decimal");
            return RuntimeValue::decimal_value(std::tan(args[0].as_decimal()));
        });
    add(RuntimeNativeId::MathLog, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal ||
                args[0].as_decimal() <= 0.0)
                throw RuntimeError("R4106", "log requires a positive Decimal");
            return RuntimeValue::decimal_value(std::log(args[0].as_decimal()));
        });
    add(RuntimeNativeId::MathExp, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Decimal)
                throw RuntimeError("R4106", "exp requires Decimal");
            double value = std::exp(args[0].as_decimal());
            if (!std::isfinite(value)) throw RuntimeError("R4106", "exp overflow");
            return RuntimeValue::decimal_value(value);
        });
    add(RuntimeNativeId::MathPi, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            return RuntimeValue::decimal_value(
                3.141592653589793238462643383279502884);
        });
    add(RuntimeNativeId::MathIsFinite, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                args[0].kind() == RuntimeValueKind::Decimal
                    ? std::isfinite(args[0].as_decimal())
                    : args[0].kind() == RuntimeValueKind::Integer);
        });
    add(RuntimeNativeId::MathIsInteger, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                args[0].kind() == RuntimeValueKind::Integer ||
                (args[0].kind() == RuntimeValueKind::Decimal &&
                 std::isfinite(args[0].as_decimal()) &&
                 std::trunc(args[0].as_decimal()) == args[0].as_decimal()));
        });
    add(RuntimeNativeId::TextContains, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(
                native_string(args[0]).find(native_string(args[1])).has_value());
        });
    add(RuntimeNativeId::TextReplace, 3, 3,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::string result = native_string(args[0]).bytes();
            const std::string from = native_string(args[1]).bytes();
            const std::string to = native_string(args[2]).bytes();
            if (from.empty()) throw RuntimeError("R4201", "text_replace needle cannot be empty");
            std::size_t position = 0;
            while ((position = result.find(from, position)) != std::string::npos) {
                result.replace(position, from.size(), to);
                position += to.size();
            }
            return RuntimeValue::string_value(result);
        });
    add(RuntimeNativeId::TextSplit, 2, 2,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            const std::string text = native_string(args[0]).bytes();
            const std::string separator = native_string(args[1]).bytes();
            if (separator.empty()) throw RuntimeError("R4202", "text_split separator cannot be empty");
            std::vector<RuntimeValue> parts;
            std::size_t start = 0;
            while (true) {
                std::size_t found = text.find(separator, start);
                parts.push_back(RuntimeValue::string_value(
                    text.substr(start, found == std::string::npos
                                          ? std::string::npos
                                          : found - start)));
                if (found == std::string::npos) break;
                start = found + separator.size();
            }
            return heap.make_array(std::move(parts));
        });
    add(RuntimeNativeId::TextJoin, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Array)
                throw RuntimeError("R4203", "text_join requires an Array");
            const std::string separator = native_string(args[1]).bytes();
            std::string result;
            for (std::size_t i = 0; i < args[0].array_size(); ++i) {
                if (args[0].array_at(i).kind() != RuntimeValueKind::String)
                    throw RuntimeError("R4203", "text_join array elements must be Strings");
                if (i != 0) result += separator;
                result += args[0].array_at(i).as_string().bytes();
            }
            return RuntimeValue::string_value(result);
        });
    add(RuntimeNativeId::TextTrim, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string& input = native_string(args[0]).bytes();
            std::size_t begin = 0;
            std::size_t end = input.size();
            auto whitespace = [](unsigned char byte) {
                return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n';
            };
            while (begin < end && whitespace(static_cast<unsigned char>(input[begin]))) ++begin;
            while (end > begin && whitespace(static_cast<unsigned char>(input[end - 1]))) --end;
            return RuntimeValue::string_value(input.substr(begin, end - begin));
        });
    add(RuntimeNativeId::TextUpper, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::string result = native_string(args[0]).bytes();
            for (char& character : result) {
                if (character >= 'a' && character <= 'z')
                    character = static_cast<char>(character - 'a' + 'A');
            }
            return RuntimeValue::string_value(result);
        });
    add(RuntimeNativeId::TextLower, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::string result = native_string(args[0]).bytes();
            for (char& character : result) {
                if (character >= 'A' && character <= 'Z')
                    character = static_cast<char>(character - 'A' + 'a');
            }
            return RuntimeValue::string_value(result);
        });
    add(RuntimeNativeId::TextCompare, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string& left = native_string(args[0]).bytes();
            const std::string& right = native_string(args[1]).bytes();
            return RuntimeValue::integer_value(
                left == right ? 0 : (left < right ? -1 : 1));
        });
    add(RuntimeNativeId::CollectionArraySort, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Array)
                throw RuntimeError("R4301", "array_sort requires an Array");
            std::vector<RuntimeValue> elements;
            for (std::size_t i = 0; i < args[0].array_size(); ++i)
                elements.push_back(args[0].array_at(i));
            if (!elements.empty()) {
                const RuntimeValueKind kind = elements[0].kind();
                for (const RuntimeValue& item : elements) {
                    if (item.kind() != kind)
                        throw RuntimeError("R4301", "array_sort requires a homogeneous scalar array");
                }
                std::sort(elements.begin(), elements.end(),
                          [](const RuntimeValue& left, const RuntimeValue& right) {
                              if (left.kind() == RuntimeValueKind::Integer)
                                  return left.as_integer() < right.as_integer();
                              if (left.kind() == RuntimeValueKind::Decimal)
                                  return left.as_decimal() < right.as_decimal();
                              if (left.kind() == RuntimeValueKind::String)
                                  return left.as_string().bytes() < right.as_string().bytes();
                              if (left.kind() == RuntimeValueKind::Boolean)
                                  return static_cast<int>(left.as_boolean()) <
                                         static_cast<int>(right.as_boolean());
                              throw RuntimeError("R4301", "array_sort supports Integer, Decimal, String, or Boolean arrays");
                          });
            }
            return heap.make_array(std::move(elements));
        });
    add(RuntimeNativeId::CollectionArrayFind, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::integer_value(
                args[0].array_index_of(args[1]));
        });
    add(RuntimeNativeId::CollectionCopy, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            if (args[0].kind() == RuntimeValueKind::Array)
                return heap.copy_array(args[0]);
            if (args[0].kind() == RuntimeValueKind::Map)
                return heap.copy_map(args[0]);
            if (args[0].kind() == RuntimeValueKind::Set)
                return heap.copy_set(args[0]);
            throw RuntimeError("R4302", "collection_copy requires Array, Map, or Set");
        });
    add(RuntimeNativeId::CollectionEquals, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::boolean_value(args[0].equals(args[1]));
        });
    add(RuntimeNativeId::CollectionMapKeys, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Map)
                throw RuntimeError("R4303", "map_keys_all requires a Map");
            std::vector<RuntimeValue> keys;
            for (std::size_t i = 0; i < args[0].map_size(); ++i)
                keys.push_back(args[0].map_key_value_at(i));
            return heap.make_array(std::move(keys));
        });
    add(RuntimeNativeId::CollectionMapValues, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Map)
                throw RuntimeError("R4303", "map_values_all requires a Map");
            std::vector<RuntimeValue> values;
            for (std::size_t i = 0; i < args[0].map_size(); ++i) {
                RuntimeValue key = args[0].map_key_value_at(i);
                values.push_back(args[0].map_get(key));
            }
            return heap.make_array(std::move(values));
        });
    add(RuntimeNativeId::CollectionSetItems, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            if (args[0].kind() != RuntimeValueKind::Set)
                throw RuntimeError("R4303", "set_items_all requires a Set");
            std::vector<RuntimeValue> items;
            for (std::size_t i = 0; i < args[0].set_size(); ++i)
                items.push_back(args[0].set_item_at(i));
            return heap.make_array(std::move(items));
        });
    add(RuntimeNativeId::FsRead, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string path = native_string(args[0]).bytes();
            std::ifstream file(path, std::ios::binary);
            if (!file) throw RuntimeError("R4401", "cannot read file '" + path + "'");
            std::ostringstream buffer;
            buffer << file.rdbuf();
            if (!file.good() && !file.eof())
                throw RuntimeError("R4401", "failed while reading file '" + path + "'");
            return RuntimeValue::string_value(buffer.str());
        });
    add(RuntimeNativeId::FsWrite, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string path = native_string(args[0]).bytes();
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            if (!file) throw RuntimeError("R4402", "cannot write file '" + path + "'");
            file.write(native_string(args[1]).bytes().data(),
                       static_cast<std::streamsize>(native_string(args[1]).bytes().size()));
            if (!file) throw RuntimeError("R4402", "failed while writing file '" + path + "'");
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::FsAppend, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string path = native_string(args[0]).bytes();
            std::ofstream file(path, std::ios::binary | std::ios::app);
            if (!file) throw RuntimeError("R4403", "cannot append file '" + path + "'");
            file.write(native_string(args[1]).bytes().data(),
                       static_cast<std::streamsize>(native_string(args[1]).bytes().size()));
            if (!file) throw RuntimeError("R4403", "failed while appending file '" + path + "'");
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::FsExists, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::error_code error;
            bool exists = std::filesystem::exists(
                native_string(args[0]).bytes(), error);
            if (error) throw RuntimeError("R4404", "cannot inspect path");
            return RuntimeValue::boolean_value(exists);
        });
    add(RuntimeNativeId::FsList, 1, 1,
        [](RuntimeHeap& heap, auto&, const auto& args) {
            std::error_code error;
            std::filesystem::directory_iterator begin(
                native_string(args[0]).bytes(), error);
            if (error) throw RuntimeError("R4405", "cannot list directory");
            std::vector<RuntimeValue> names;
            for (std::filesystem::directory_iterator end; begin != end; begin.increment(error)) {
                if (error) throw RuntimeError("R4405", "failed while listing directory");
                names.push_back(RuntimeValue::string_value(begin->path().filename().string()));
            }
            std::sort(names.begin(), names.end(),
                      [](const RuntimeValue& left, const RuntimeValue& right) {
                          return left.as_string().bytes() < right.as_string().bytes();
                      });
            return heap.make_array(std::move(names));
        });
    add(RuntimeNativeId::FsBaseName, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::string_value(
                std::filesystem::path(native_string(args[0]).bytes())
                    .filename().string());
        });
    add(RuntimeNativeId::FsDirName, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            return RuntimeValue::string_value(
                std::filesystem::path(native_string(args[0]).bytes())
                    .parent_path().string());
        });
    add(RuntimeNativeId::FsMakeDir, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::error_code error;
            bool created = std::filesystem::create_directories(
                native_string(args[0]).bytes(), error);
            if (error) throw RuntimeError("R4406", "cannot create directory");
            return RuntimeValue::boolean_value(created);
        });
    add(RuntimeNativeId::TimeNow, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            const auto now = std::chrono::system_clock::now();
            const auto millis =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    now.time_since_epoch()).count();
            return RuntimeValue::integer_value(millis);
        });
    add(RuntimeNativeId::TimeSteady, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            const auto now = std::chrono::steady_clock::now();
            const auto millis =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    now.time_since_epoch()).count();
            return RuntimeValue::decimal_value(static_cast<double>(millis));
        });
    add(RuntimeNativeId::TimeFormat, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::int64_t millis = native_integer(args[0]);
            const std::string format = native_string(args[1]).bytes();
            std::time_t seconds = static_cast<std::time_t>(millis / 1000);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &seconds);
#else
            localtime_r(&seconds, &local);
#endif
            char output[128]{};
            std::strftime(output, sizeof(output),
                          format.c_str(), &local);
            return RuntimeValue::string_value(output);
        });
    add(RuntimeNativeId::TimeFromMillis, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::int64_t millis = native_integer(args[0]);
            return RuntimeValue::decimal_value(
                static_cast<double>(millis) / 1000.0);
        });
    add(RuntimeNativeId::RandomSeed, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            random_engine.seed(static_cast<std::uint64_t>(
                native_integer(args[0])));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::RandomInteger, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::int64_t low = native_integer(args[0]);
            std::int64_t high = native_integer(args[1]);
            if (low > high) throw RuntimeError("R4601", "random integer range is empty");
            std::uint64_t span =
                static_cast<std::uint64_t>(high) -
                static_cast<std::uint64_t>(low) + 1;
            if (span == 0) throw RuntimeError("R4601", "random integer range is too large");
            std::uint64_t value =
                static_cast<std::uint64_t>(random_engine()) % span;
            return RuntimeValue::integer_value(
                low + static_cast<std::int64_t>(value));
        });
    add(RuntimeNativeId::RandomDecimal, 2, 2,
        [](RuntimeHeap&, auto&, const auto& args) {
            double low = args[0].kind() == RuntimeValueKind::Decimal
                ? args[0].as_decimal() : static_cast<double>(args[0].as_integer());
            double high = args[1].kind() == RuntimeValueKind::Decimal
                ? args[1].as_decimal() : static_cast<double>(args[1].as_integer());
            if (!std::isfinite(low) || !std::isfinite(high) || low > high)
                throw RuntimeError("R4602", "invalid random Decimal range");
            std::uniform_real_distribution<double> distribution(low, high);
            return RuntimeValue::decimal_value(distribution(random_engine));
        });
    add(RuntimeNativeId::RandomBoolean, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            return RuntimeValue::boolean_value(
                (random_engine() & 1ULL) != 0);
        });
    add(RuntimeNativeId::SystemArguments, 0, 0,
        [](RuntimeHeap& heap, auto&, const auto&) {
            std::vector<RuntimeValue> values;
            for (const std::string& argument : program_arguments_)
                values.push_back(RuntimeValue::string_value(argument));
            return heap.make_array(std::move(values));
        });
    add(RuntimeNativeId::SystemEnvironment, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            const std::string name = native_string(args[0]).bytes();
            if (const char* value = std::getenv(name.c_str())) {
                return RuntimeValue::string_value(value);
            }
            return RuntimeValue::string_value("");
        });
    add(RuntimeNativeId::SystemPlatform, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
#ifdef _WIN32
            return RuntimeValue::string_value("windows");
#elif __linux__
            return RuntimeValue::string_value("linux");
#elif __APPLE__
            return RuntimeValue::string_value("macos");
#else
            return RuntimeValue::string_value("unknown");
#endif
        });
    add(RuntimeNativeId::SystemExit, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            std::exit(static_cast<int>(native_integer(args[0])));
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::SystemRuntime, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            return RuntimeValue::string_value("BHASA B BVM C++20");
        });
    add(RuntimeNativeId::TestRegister, 1, 1,
        [](RuntimeHeap&, auto&, const auto& args) {
            test_results_.push_back({
                native_string(args[0]).bytes(), true
            });
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::TestAssert, 1, 3,
        [](RuntimeHeap&, auto&, const auto& args) {
            if (!args[0].as_boolean()) {
                const std::string name = args.size() > 1
                    ? value_display(args[1]) : "unnamed assertion";
                test_results_.push_back({name, false});
                throw RuntimeError("T0001", "test assertion failed: " + name);
            }
            return RuntimeValue::void_value();
        });
    add(RuntimeNativeId::TestRun, 0, 0,
        [](RuntimeHeap&, auto&, const auto&) {
            for (const auto& result : test_results_) {
                if (!result.second)
                    return RuntimeValue::boolean_value(false);
            }
            return RuntimeValue::boolean_value(!test_results_.empty());
        });
    add(RuntimeNativeId::TestReport, 0, 0,
        [](RuntimeHeap&, auto& output, const auto&) {
            std::size_t passed = 0;
            for (const auto& result : test_results_) {
                if (result.second) ++passed;
                output.push_back(
                    (result.second ? "PASS " : "FAIL ") + result.first);
            }
            output.push_back(
                "Tests: " + std::to_string(passed) + "/" +
                std::to_string(test_results_.size()) + " passed");
            return RuntimeValue::void_value();
        });
}

void set_runtime_program_arguments(std::vector<std::string> arguments) {
    program_arguments_ = std::move(arguments);
}

const std::vector<std::string>& runtime_program_arguments() {
    return program_arguments_;
}

} // namespace bhasa
