#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace bhasa {

class RuntimeError : public std::runtime_error {
public:
    RuntimeError(std::string code, std::string message);

    const std::string& code() const noexcept;

private:
    std::string code_;
};

class RuntimeString {
public:
    static RuntimeString from_utf8(std::string value);

    const std::string& bytes() const noexcept;
    std::size_t byte_size() const noexcept;
    std::size_t length() const;
    RuntimeString concat(const RuntimeString& other) const;
    RuntimeString slice(std::size_t start, std::size_t count) const;
    std::optional<std::size_t> find(const RuntimeString& needle,
                                    std::size_t start = 0) const;

    friend bool operator==(const RuntimeString& left,
                           const RuntimeString& right) noexcept;
    friend bool operator!=(const RuntimeString& left,
                           const RuntimeString& right) noexcept;

private:
    explicit RuntimeString(std::string value);
    std::string value_;
};

enum class RuntimeValueKind {
    Void,
    Integer,
    Decimal,
    Boolean,
    Character,
    String,
    Array,
    Map,
    Set,
    Record
};

struct RuntimeObject;

class RuntimeValue {
public:
    RuntimeValue() = default;

    static RuntimeValue void_value();
    static RuntimeValue integer_value(std::int64_t value);
    static RuntimeValue decimal_value(double value);
    static RuntimeValue boolean_value(bool value);
    static RuntimeValue character_value(char32_t value);
    static RuntimeValue string_value(std::string value);

    RuntimeValueKind kind() const noexcept;
    std::int64_t as_integer() const;
    double as_decimal() const;
    bool as_boolean() const;
    char32_t as_character() const;
    const RuntimeString& as_string() const;
    std::size_t array_size() const;
    const RuntimeValue& array_at(std::size_t index) const;
    bool array_contains(const RuntimeValue& value) const;
    std::int64_t array_index_of(const RuntimeValue& value) const;
    std::size_t map_size() const;
    const RuntimeValue& map_get(const RuntimeValue& key) const;
    const RuntimeValue& map_get(const RuntimeString& key) const;
    bool map_contains(const RuntimeValue& key) const;
    bool map_contains(const RuntimeString& key) const;
    RuntimeValue map_key_value_at(std::size_t index) const;
    RuntimeString map_key_at(std::size_t index) const;
    std::size_t set_size() const;
    bool set_contains(const RuntimeValue& value) const;
    bool set_contains(const RuntimeString& value) const;
    RuntimeValue set_item_at(std::size_t index) const;
    RuntimeString set_value_at(std::size_t index) const;
    const std::string& record_type_name() const;
    const std::map<std::string, RuntimeValue>& record_fields() const;
    const RuntimeValue& record_field(const std::string& name) const;
    bool equals(const RuntimeValue& other) const;
    std::uint64_t hash() const;
    bool is_hashable_key() const noexcept;

private:
    using Storage = std::variant<std::monostate, std::int64_t, double, bool,
                                 char32_t, RuntimeString,
                                 std::shared_ptr<RuntimeObject>>;
    explicit RuntimeValue(std::shared_ptr<RuntimeObject> object);

    Storage storage_;

    friend class RuntimeHeap;
};

struct RuntimeMemorySnapshot {
    std::size_t allocations = 0;
    std::size_t live_objects = 0;
    std::size_t estimated_live_bytes = 0;
};

class RuntimeHeap {
public:
    RuntimeValue make_array(std::vector<RuntimeValue> elements);
    void set_array(RuntimeValue& array, std::size_t index,
                   RuntimeValue value);
    void push_array(RuntimeValue& array, RuntimeValue value);
    RuntimeValue remove_array(RuntimeValue& array, std::size_t index);
    RuntimeValue copy_array(const RuntimeValue& array);
    RuntimeValue make_map();
    void set_map(RuntimeValue& map, const RuntimeValue& key,
                 RuntimeValue value);
    bool remove_map(RuntimeValue& map, const RuntimeValue& key);
    RuntimeValue copy_map(const RuntimeValue& map);
    RuntimeValue make_set();
    void add_set(RuntimeValue& set, const RuntimeValue& value);
    bool remove_set(RuntimeValue& set, const RuntimeValue& value);
    RuntimeValue copy_set(const RuntimeValue& set);
    RuntimeValue make_record(
        std::string type_name,
        std::map<std::string, RuntimeValue> fields);
    RuntimeMemorySnapshot memory_snapshot() const;

private:
    std::vector<std::weak_ptr<RuntimeObject>> objects_;
    std::size_t allocations_ = 0;

    bool would_create_cycle(const RuntimeValue& target,
                            const RuntimeValue& candidate) const;
};

enum class RuntimeNativeId : std::uint32_t {
    TextLength = 1,
    TextFind = 2,
    TextSlice = 3,
    ArraySize = 4,
    ArraySet = 5,
    ArrayPush = 6,
    MapNew = 7,
    MapSet = 8,
    MapGet = 9,
    MapContains = 10,
    MapKeys = 11,
    SetNew = 12,
    SetAdd = 13,
    SetContains = 14,
    SetItems = 15,
    CollectionLength = 16,
    CollectionAt = 17,
    Show = 18,
    RecordMake = 19,
    RecordGet = 20,
    ArrayRemove = 21,
    ArrayContains = 22,
    ArrayIndexOf = 23,
    ArrayCopy = 24,
    MapRemove = 25,
    MapCopy = 26,
    SetRemove = 27,
    SetCopy = 28,
    // Core
    CorePrint = 29,
    CorePrintln = 30,
    CoreInput = 31,
    CoreTypeName = 32,
    CoreToInteger = 33,
    CoreToDecimal = 34,
    CoreToString = 35,
    CoreAssert = 36,
    CoreError = 37,
    // Math
    MathAbs = 38,
    MathMin = 39,
    MathMax = 40,
    MathPow = 41,
    MathSqrt = 42,
    MathFloor = 43,
    MathCeil = 44,
    MathRound = 45,
    MathSin = 46,
    MathCos = 47,
    MathTan = 48,
    MathLog = 49,
    MathExp = 50,
    MathPi = 51,
    MathIsFinite = 52,
    MathIsInteger = 53,
    // Text
    TextContains = 54,
    TextReplace = 55,
    TextSplit = 56,
    TextJoin = 57,
    TextTrim = 58,
    TextUpper = 59,
    TextLower = 60,
    TextCompare = 61,
    // Collections
    CollectionArraySort = 62,
    CollectionArrayFind = 63,
    CollectionArrayFilter = 64,
    CollectionArrayMap = 65,
    CollectionMapKeys = 66,
    CollectionMapValues = 67,
    CollectionSetItems = 68,
    CollectionCopy = 69,
    CollectionEquals = 70,
    // Filesystem
    FsRead = 71,
    FsWrite = 72,
    FsAppend = 73,
    FsExists = 74,
    FsList = 75,
    FsBaseName = 76,
    FsDirName = 77,
    FsMakeDir = 78,
    // Time
    TimeNow = 79,
    TimeSteady = 80,
    TimeFormat = 81,
    TimeFromMillis = 82,
    // Random
    RandomSeed = 83,
    RandomInteger = 84,
    RandomDecimal = 85,
    RandomBoolean = 86,
    // System
    SystemArguments = 87,
    SystemEnvironment = 88,
    SystemPlatform = 89,
    SystemExit = 90,
    SystemRuntime = 91,
    // Testing
    TestRegister = 92,
    TestAssert = 93,
    TestRun = 94,
    TestReport = 95
};

struct RuntimeNativeFunction {
    std::uint32_t id = 0;
    std::string name;
    std::size_t minimum_arity = 0;
    std::size_t maximum_arity = 0;
    std::function<RuntimeValue(RuntimeHeap&,
                               std::vector<std::string>&,
                               const std::vector<RuntimeValue>&)> invoke;
};

class RuntimeNativeRegistry {
public:
    bool register_function(RuntimeNativeFunction function);
    const RuntimeNativeFunction* find(std::uint32_t id) const;
    const RuntimeNativeFunction* find(const std::string& name) const;
    RuntimeValue invoke(std::uint32_t id, RuntimeHeap& heap,
                        std::vector<std::string>& output,
                        const std::vector<RuntimeValue>& arguments) const;

private:
    std::unordered_map<std::uint32_t, RuntimeNativeFunction> by_id_;
    std::unordered_map<std::string, std::uint32_t> by_name_;
};

std::optional<RuntimeNativeId> runtime_native_id(const std::string& name);
const char* runtime_native_name(RuntimeNativeId id);
std::pair<std::size_t, std::size_t> runtime_native_arity(RuntimeNativeId id);
void install_core_native_functions(RuntimeNativeRegistry& registry);
void set_runtime_program_arguments(std::vector<std::string> arguments);
const std::vector<std::string>& runtime_program_arguments();

} // namespace bhasa
