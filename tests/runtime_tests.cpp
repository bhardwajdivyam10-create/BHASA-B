#include "bhasa/runtime.hpp"

#include <iostream>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;
int checks = 0;

void expect(bool condition, const std::string& name) {
    ++checks;
    if (condition) std::cout << "PASS " << name << "\n";
    else {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

template <typename Action>
bool has_error(const std::string& code, Action action) {
    try {
        action();
    } catch (const bhasa::RuntimeError& error) {
        return error.code() == code;
    }
    return false;
}

} // namespace

int main() {
    {
        const auto value = bhasa::RuntimeValue::integer_value(42);
        expect(value.kind() == bhasa::RuntimeValueKind::Integer &&
               value.as_integer() == 42,
               "integer runtime value");
    }
    {
        const auto value = bhasa::RuntimeValue::decimal_value(2.5);
        expect(value.kind() == bhasa::RuntimeValueKind::Decimal &&
               value.as_decimal() == 2.5,
               "decimal runtime value");
    }
    {
        const auto value = bhasa::RuntimeValue::boolean_value(true);
        expect(value.kind() == bhasa::RuntimeValueKind::Boolean &&
               value.as_boolean(),
               "boolean runtime value");
    }
    {
        const auto value = bhasa::RuntimeValue::character_value(U'\u03bb');
        expect(value.kind() == bhasa::RuntimeValueKind::Character &&
               value.as_character() == U'\u03bb',
               "Unicode scalar character runtime value");
        expect(has_error("R1003", [] {
                   bhasa::RuntimeValue::character_value(0xd800);
               }),
               "surrogate character rejected");
    }
    {
        const auto value = bhasa::RuntimeValue::void_value();
        expect(value.kind() == bhasa::RuntimeValueKind::Void,
               "void runtime value");
        expect(has_error("R0001", [&] { value.as_integer(); }),
               "checked runtime value access");
    }
    {
        const auto value =
            bhasa::RuntimeValue::string_value("A\xc3\xa9\xf0\x9f\x99\x82");
        const auto& text = value.as_string();
        expect(value.kind() == bhasa::RuntimeValueKind::String &&
               text.length() == 3 && text.byte_size() == 7,
               "UTF-8 string length counts Unicode scalar values");
        expect(text.slice(1, 1).bytes() == "\xc3\xa9",
               "Unicode-aware string slice");
        expect(text.slice(2, 20).bytes() == "\xf0\x9f\x99\x82",
               "string slice clamps to the remaining text");
        expect(text.find(bhasa::RuntimeString::from_utf8("\xf0\x9f\x99\x82")) == 2,
               "Unicode-aware string search");
        expect(text.find(bhasa::RuntimeString::from_utf8("A"), 1) ==
                   std::nullopt,
               "string search honors its codepoint start");
        expect(text.find(bhasa::RuntimeString::from_utf8(""), 3) == 3,
               "empty string search returns the start position");
        expect(text.concat(bhasa::RuntimeString::from_utf8("!")).bytes() ==
                   "A\xc3\xa9\xf0\x9f\x99\x82!",
               "UTF-8 string concatenation");
        expect(text == bhasa::RuntimeString::from_utf8(
                           "A\xc3\xa9\xf0\x9f\x99\x82") &&
               text != bhasa::RuntimeString::from_utf8("other"),
               "string equality compares UTF-8 content");
        expect(has_error("R1002", [&] { text.slice(4, 1); }),
               "out-of-range string slice reports a runtime error");
    }
    {
        expect(has_error("R1001", [] {
                   bhasa::RuntimeString::from_utf8("\xc0\xaf");
               }),
               "overlong UTF-8 rejected");
        expect(has_error("R1001", [] {
                   bhasa::RuntimeString::from_utf8("\xed\xa0\x80");
               }),
               "UTF-8 surrogate encoding rejected");
        expect(has_error("R1001", [] {
                   bhasa::RuntimeString::from_utf8("\xf4\x90\x80\x80");
               }),
               "out-of-range UTF-8 scalar rejected");
    }
    {
        bhasa::RuntimeHeap heap;
        const auto array = heap.make_array({
            bhasa::RuntimeValue::integer_value(3),
            bhasa::RuntimeValue::string_value("four")
        });
        expect(array.kind() == bhasa::RuntimeValueKind::Array &&
               array.array_size() == 2,
               "heap array construction and size");
        expect(array.array_at(0).as_integer() == 3 &&
               array.array_at(1).as_string().bytes() == "four",
               "heap array preserves element values");
        expect(has_error("R2001", [&] { array.array_at(2); }),
               "array bounds checked");
        expect(has_error("R0001", [&] { array.record_type_name(); }),
               "array and record access are type checked");
    }
    {
        bhasa::RuntimeHeap heap;
        auto values = heap.make_array({
            bhasa::RuntimeValue::integer_value(2),
            bhasa::RuntimeValue::integer_value(4),
            bhasa::RuntimeValue::integer_value(2)
        });
        auto same_values = heap.make_array({
            bhasa::RuntimeValue::integer_value(2),
            bhasa::RuntimeValue::integer_value(4),
            bhasa::RuntimeValue::integer_value(2)
        });
        auto copied = heap.copy_array(values);
        expect(values.equals(same_values) &&
               values.hash() == same_values.hash(),
               "arrays use structural equality and consistent hashing");
        expect(values.array_contains(bhasa::RuntimeValue::integer_value(4)) &&
               values.array_index_of(
                   bhasa::RuntimeValue::integer_value(2)) == 0,
               "arrays support deep search and first matching index");
        expect(copied.equals(values), "array copy begins with equal contents");
        heap.set_array(copied, 0, bhasa::RuntimeValue::integer_value(9));
        expect(!copied.equals(values) &&
               values.array_at(0).as_integer() == 2,
               "array copy has independent top-level storage");
        expect(heap.remove_array(values, 1).as_integer() == 4 &&
               values.array_size() == 2,
               "array removal returns the removed item");
        expect(has_error("R2001", [&] {
                   heap.remove_array(values, 4);
               }),
               "array removal checks bounds before mutation");
        expect(has_error("R2009", [&] {
                   auto cyclic = heap.make_array({});
                   heap.push_array(cyclic, cyclic);
               }),
               "array mutation rejects ownership cycles");
    }
    {
        bhasa::RuntimeHeap heap;
        auto left = heap.make_map();
        auto right = heap.make_map();
        const auto key_one = bhasa::RuntimeValue::integer_value(1);
        const auto key_two = bhasa::RuntimeValue::integer_value(2);
        heap.set_map(left, key_one, bhasa::RuntimeValue::string_value("one"));
        heap.set_map(left, key_two, bhasa::RuntimeValue::string_value("two"));
        heap.set_map(right, key_two, bhasa::RuntimeValue::string_value("two"));
        heap.set_map(right, key_one, bhasa::RuntimeValue::string_value("one"));
        expect(left.equals(right) && left.hash() == right.hash(),
               "maps compare and hash independent of insertion order");
        expect(left.map_get(key_one).as_string().bytes() == "one" &&
               left.map_contains(key_two),
               "maps support typed scalar keys and lookup");
        auto copied = heap.copy_map(left);
        heap.remove_map(left, key_one);
        expect(copied.map_contains(key_one) && !left.map_contains(key_one),
               "map copy has independent entries");
        expect(heap.remove_map(copied, key_two) &&
               !heap.remove_map(copied, key_two),
               "map removal reports whether a key existed");
        expect(has_error("R2013", [&] {
                   heap.set_map(left, bhasa::RuntimeValue::integer_value(3),
                                bhasa::RuntimeValue::integer_value(3));
               }),
               "map rejects values with an inconsistent runtime type");
        expect(has_error("R2013", [&] {
                   left.map_contains(
                       bhasa::RuntimeValue::string_value("wrong-kind"));
               }),
               "map lookup checks the established key type");
        expect(has_error("R2012", [&] {
                   heap.set_map(left, heap.make_array({}),
                                bhasa::RuntimeValue::integer_value(1));
               }),
               "unhashable aggregate map key rejected");
        expect(has_error("R2012", [&] {
                   heap.set_map(left,
                                bhasa::RuntimeValue::decimal_value(
                                    std::numeric_limits<double>::infinity()),
                                bhasa::RuntimeValue::integer_value(1));
               }),
               "non-finite decimal map key rejected");
        auto decimal_keys = heap.make_map();
        heap.set_map(decimal_keys,
                     bhasa::RuntimeValue::decimal_value(-0.0),
                     bhasa::RuntimeValue::string_value("zero"));
        heap.set_map(decimal_keys,
                     bhasa::RuntimeValue::decimal_value(0.0),
                     bhasa::RuntimeValue::string_value("same"));
        expect(decimal_keys.map_size() == 1 &&
               decimal_keys.map_get(
                   bhasa::RuntimeValue::decimal_value(-0.0))
                       .as_string().bytes() == "same",
               "decimal map keys normalize equivalent signed zero");
        auto text_keys = heap.make_map();
        heap.set_map(text_keys, bhasa::RuntimeValue::string_value("z"),
                     bhasa::RuntimeValue::string_value("last"));
        heap.set_map(text_keys, bhasa::RuntimeValue::string_value("aa"),
                     bhasa::RuntimeValue::string_value("first"));
        expect(text_keys.map_key_at(0).bytes() == "aa",
               "string-key iteration preserves lexical ordering");
        expect(has_error("R2009", [&] {
                   auto cyclic_map = heap.make_map();
                   auto path = heap.make_array({cyclic_map});
                   heap.set_map(cyclic_map,
                                bhasa::RuntimeValue::string_value("cycle"),
                                path);
               }),
               "map mutation rejects indirect ownership cycles");
    }
    {
        bhasa::RuntimeHeap heap;
        auto first = heap.make_set();
        auto second = heap.make_set();
        const auto integer = bhasa::RuntimeValue::integer_value(5);
        heap.add_set(first, integer);
        heap.add_set(first, bhasa::RuntimeValue::integer_value(6));
        heap.add_set(first, integer);
        heap.add_set(second, bhasa::RuntimeValue::integer_value(6));
        heap.add_set(second, integer);
        expect(first.set_size() == 2 &&
               first.set_contains(integer) &&
               first.equals(second) && first.hash() == second.hash(),
               "sets enforce uniqueness and order-independent equality");
        auto copied = heap.copy_set(first);
        expect(copied.equals(first), "set copy preserves its values");
        expect(heap.remove_set(copied, integer) &&
               !heap.remove_set(copied, integer) &&
               copied.set_size() == 1,
               "set removal reports and applies membership change");
        expect(has_error("R2012", [&] {
                   heap.add_set(copied, heap.make_array({}));
               }),
               "unhashable set item rejected");
        expect(has_error("R2013", [&] {
                   heap.add_set(copied,
                                bhasa::RuntimeValue::string_value("wrong-kind"));
               }),
               "set rejects items with an inconsistent runtime type");
        auto decimal_set = heap.make_set();
        heap.add_set(decimal_set, bhasa::RuntimeValue::decimal_value(-0.0));
        heap.add_set(decimal_set, bhasa::RuntimeValue::decimal_value(0.0));
        expect(decimal_set.set_size() == 1,
               "set uniqueness agrees with decimal equality");
        auto text_set = heap.make_set();
        heap.add_set(text_set, bhasa::RuntimeValue::string_value("z"));
        heap.add_set(text_set, bhasa::RuntimeValue::string_value("aa"));
        expect(text_set.set_value_at(0).bytes() == "aa",
               "string-set iteration preserves lexical ordering");
    }
    {
        bhasa::RuntimeHeap heap;
        const auto record = heap.make_record(
            "Person",
            {{"age", bhasa::RuntimeValue::integer_value(28)},
             {"name", bhasa::RuntimeValue::string_value("Asha")}});
        expect(record.kind() == bhasa::RuntimeValueKind::Record &&
               record.record_type_name() == "Person",
               "nominal record construction");
        expect(record.record_field("age").as_integer() == 28 &&
               record.record_field("name").as_string().bytes() == "Asha",
               "record fields preserve typed values");
        expect(has_error("R2002", [&] {
                   record.record_field("missing");
               }),
               "missing record field is diagnosed");
        expect(has_error("R2003", [&] {
                   heap.make_record("", {});
               }),
               "empty record type name rejected");
        expect(has_error("R2004", [&] {
                   heap.make_record("Invalid", {{"", bhasa::RuntimeValue()}});
               }),
               "empty record field name rejected");
    }
    {
        bhasa::RuntimeHeap heap;
        bhasa::RuntimeNativeRegistry registry;
        bhasa::install_core_native_functions(registry);
        std::vector<std::string> output;

        // Exercise CoreInput with a controlled stdin stream so keyboard input
        // behavior is covered by the runtime test suite.
        {
            std::istringstream simulated_input("Divyam\n");
            std::streambuf* previous_input = std::cin.rdbuf();
            const std::ios::iostate previous_state = std::cin.rdstate();
            std::cin.clear();
            std::cin.rdbuf(simulated_input.rdbuf());
            const auto entered = registry.invoke(
                static_cast<std::uint32_t>(bhasa::RuntimeNativeId::CoreInput),
                heap, output, {});
            std::cin.rdbuf(previous_input);
            std::cin.clear(previous_state);
            expect(entered.kind() == bhasa::RuntimeValueKind::String &&
                   entered.as_string().bytes() == "Divyam",
                   "Core input reads a line from standard input");
        }
        {
            std::istringstream empty_input;
            std::streambuf* previous_input = std::cin.rdbuf();
            const std::ios::iostate previous_state = std::cin.rdstate();
            std::cin.clear();
            std::cin.rdbuf(empty_input.rdbuf());
            const bool eof_reported = has_error("R4003", [&] {
                registry.invoke(
                    static_cast<std::uint32_t>(bhasa::RuntimeNativeId::CoreInput),
                    heap, output, {});
            });
            std::cin.rdbuf(previous_input);
            std::cin.clear(previous_state);
            expect(eof_reported,
                   "Core input reports standard-input EOF clearly");
        }

        auto integer = bhasa::RuntimeValue::integer_value(-4);
        auto math_abs = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::MathAbs),
            heap, output, {integer});
        expect(math_abs.as_integer() == 4,
               "Math abs native returns the absolute Integer");
        auto contains = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TextContains),
            heap, output,
            {bhasa::RuntimeValue::string_value("BHASA"),
             bhasa::RuntimeValue::string_value("H")});
        expect(contains.as_boolean(),
               "Text contains native performs Unicode-byte-safe search");
        auto split = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TextSplit),
            heap, output,
            {bhasa::RuntimeValue::string_value("a,b,c"),
             bhasa::RuntimeValue::string_value(",")});
        expect(split.array_size() == 3,
               "Text split native creates a real Array");
        auto joined = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TextJoin),
            heap, output,
            {split, bhasa::RuntimeValue::string_value("|")});
        expect(joined.as_string().bytes() == "a|b|c",
               "Text join native reconstructs split values");
        auto sorted = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::CollectionArraySort),
            heap, output,
            {heap.make_array({
                bhasa::RuntimeValue::integer_value(3),
                bhasa::RuntimeValue::integer_value(1),
                bhasa::RuntimeValue::integer_value(2)
            })});
        expect(sorted.array_at(0).as_integer() == 1 &&
               sorted.array_at(2).as_integer() == 3,
               "Collection array_sort native sorts scalar arrays");
        const std::string temp_path =
            (std::filesystem::temp_directory_path() /
             "bhasa_stdlib_test.txt").string();
        registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::FsWrite),
            heap, output,
            {bhasa::RuntimeValue::string_value(temp_path),
             bhasa::RuntimeValue::string_value("BHASA")});
        auto read = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::FsRead),
            heap, output,
            {bhasa::RuntimeValue::string_value(temp_path)});
        expect(read.as_string().bytes() == "BHASA",
               "Filesystem write/read natives perform real file I/O");
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        auto now = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TimeNow),
            heap, output, {});
        expect(now.as_integer() > 0,
               "Time now native returns a positive current timestamp");
        bhasa::set_runtime_program_arguments({"bhasa", "demo"});
        auto arguments = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::SystemArguments),
            heap, output, {});
        expect(arguments.array_size() == 2,
               "System arguments native returns process arguments");
        auto platform = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::SystemPlatform),
            heap, output, {});
        expect(platform.as_string().bytes() == "windows" ||
               platform.as_string().bytes() == "linux" ||
               platform.as_string().bytes() == "macos",
               "System platform native reports the runtime platform");
        registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TestRegister),
            heap, output,
            {bhasa::RuntimeValue::string_value("stdlib native test")});
        auto test_run = registry.invoke(
            static_cast<std::uint32_t>(bhasa::RuntimeNativeId::TestRun),
            heap, output, {});
        expect(test_run.as_boolean(),
               "Testing registration and run natives report success");

        auto to_integer =
            [&](const std::string& text) {
                return registry.invoke(
                    static_cast<std::uint32_t>(
                        bhasa::RuntimeNativeId::CoreToInteger),
                    heap, output,
                    {bhasa::RuntimeValue::string_value(text)});
            };
        expect(to_integer("12").as_integer() == 12,
               "String-to-Integer parses positive decimal digits");
        expect(to_integer("-42").as_integer() == -42 &&
               to_integer("+7").as_integer() == 7,
               "String-to-Integer parses negative and explicit positive signs");
        expect(to_integer("  \t004\r\n").as_integer() == 4,
               "String-to-Integer trims surrounding ASCII whitespace");
        expect(to_integer("  -9223372036854775808 ").as_integer() ==
                   std::numeric_limits<std::int64_t>::min(),
               "String-to-Integer accepts the signed 64-bit minimum");
        expect(has_error("R4001", [&] { to_integer(""); }),
               "String-to-Integer rejects an empty string");
        expect(has_error("R4001", [&] { to_integer("   \t"); }),
               "String-to-Integer rejects whitespace-only input");
        expect(has_error("R4001", [&] { to_integer("12abc"); }),
               "String-to-Integer rejects trailing invalid characters");
        expect(has_error("R4001", [&] { to_integer("9223372036854775808"); }),
               "String-to-Integer rejects signed 64-bit overflow");
        expect(has_error("R4001", [&] { to_integer("-9223372036854775809"); }),
               "String-to-Integer rejects negative signed 64-bit overflow");
    }
    {
        bhasa::RuntimeHeap heap;
        auto snapshot = heap.memory_snapshot();
        expect(snapshot.allocations == 0 && snapshot.live_objects == 0,
               "empty heap memory snapshot");
        {
            auto array = heap.make_array(
                {bhasa::RuntimeValue::integer_value(1)});
            auto record = heap.make_record("Entry", {});
            snapshot = heap.memory_snapshot();
            expect(snapshot.allocations == 2 && snapshot.live_objects == 2 &&
                   snapshot.estimated_live_bytes > 0,
                   "heap allocation and live memory diagnostics");
        }
        snapshot = heap.memory_snapshot();
        expect(snapshot.allocations == 2 && snapshot.live_objects == 0 &&
               snapshot.estimated_live_bytes == 0,
               "heap objects are reclaimed when values leave scope");
    }
    {
        bhasa::RuntimeHeap heap;
        {
            auto array = heap.make_array(
                {bhasa::RuntimeValue::integer_value(1)});
            auto map = heap.make_map();
            auto set = heap.make_set();
            heap.set_map(map, bhasa::RuntimeValue::string_value("item"), array);
            heap.add_set(set, bhasa::RuntimeValue::integer_value(1));
            auto array_copy = heap.copy_array(array);
            auto map_copy = heap.copy_map(map);
            auto set_copy = heap.copy_set(set);
            auto snapshot = heap.memory_snapshot();
            expect(snapshot.live_objects == 6 &&
                   snapshot.allocations == 6,
                   "all collection kinds and copies are tracked by the heap");
        }
        const auto snapshot = heap.memory_snapshot();
        expect(snapshot.live_objects == 0 &&
               snapshot.allocations == 6,
               "collection graph is reclaimed after the final owner leaves");
    }

    std::cout << "Runtime failures: " << failures
              << "; checks: " << checks << "\n";
    return failures == 0 ? 0 : 1;
}
