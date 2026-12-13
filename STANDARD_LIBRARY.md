# BHASA B Standard Library Reference

This reference describes native functions implemented and executable through `.bhasa`
source programs and the BVM. Functions use the existing `CALL_NATIVE` ABI. Native IDs
are stable and append-only.

## Module imports

```bhasa
use Core
use Math
use Text
use Collections
use Filesystem
use Time
use Random
use System
use Testing
```

Import declarations are accepted and validated for the nine built-in module names.
Stage 1 native calls use the original bare names listed below.

## Core

| Function | Signature | Behavior |
|---|---|---|
| `print(value)` | `print(Any) -> Void` | Appends one value to BVM output. |
| `println(value)` | `println(Any) -> Void` | Appends one value to BVM output. |
| `input()` | `input() -> String` | Reads one line from standard input. EOF yields `""`. |
| `type_name(value)` | `type_name(Any) -> String` | Returns the runtime type or nominal record name. |
| `to_integer(value)` | `to_integer(Any) -> Integer` | Converts Integer or integral Decimal. For String values, trims ASCII whitespace, accepts an optional `+` or `-`, requires decimal digits only, and rejects empty, invalid, or out-of-range values with `R4001`. |
| `to_decimal(value)` | `to_decimal(Any) -> Decimal` | Converts Decimal, Integer, or decimal String. |
| `to_string(value)` | `to_string(Any) -> String` | Produces the runtime display representation. |
| `assert(condition)` | `assert(Boolean) -> Void` | Raises `R4003` when false. |
| `raise_error(message)` | `raise_error(Any) -> Void` | Raises structured runtime error `R4004`. |

Conversions reject invalid values and non-finite Decimals.

## Math

| Function | Signature | Behavior |
|---|---|---|
| `math_abs(value)` | `Integer -> Integer` or `Decimal -> Decimal` | Absolute value. |
| `math_min(a, b)` | matching numeric pair | Lesser value. |
| `math_max(a, b)` | matching numeric pair | Greater value. |
| `math_pow(base, exponent)` | `Decimal, Decimal -> Decimal` | Binary power. |
| `math_sqrt(value)` | numeric -> Decimal | Non-negative square root. |
| `math_floor(value)` | `Decimal -> Integer` | Rounds toward negative infinity. |
| `math_ceil(value)` | `Decimal -> Integer` | Rounds toward positive infinity. |
| `math_round(value)` | `Decimal -> Integer` | Nearest integer using C++ rounding. |
| `math_sin(value)` | `Decimal -> Decimal` | Sine in radians. |
| `math_cos(value)` | `Decimal -> Decimal` | Cosine in radians. |
| `math_tan(value)` | `Decimal -> Decimal` | Tangent in radians. |
| `math_log(value)` | `Decimal -> Decimal` | Natural logarithm for positive values. |
| `math_exp(value)` | `Decimal -> Decimal` | Natural exponential. |
| `math_pi()` | `Void -> Decimal` | Pi with binary64 precision. |
| `math_is_finite(value)` | `Any -> Boolean` | True for finite numeric values. |
| `math_is_integer(value)` | `Any -> Boolean` | True for Integer or integral finite Decimal. |

Errors use codes `R4101`–`R4106`.

## Text

The existing `RuntimeString` implementation validates UTF-8 and uses Unicode scalar
indexes for slice/find operations. Text split/replace/join operate on UTF-8 byte
subsequences while preserving valid source encoding.

| Function | Signature | Behavior |
|---|---|---|
| `text_length(text)` | `String -> Integer` | Unicode scalar count. |
| `text_find(text, needle)` | `String, String -> Integer` | First index or `-1`. |
| `text_slice(text, start, count)` | `String, Integer, Integer -> String` | Unicode scalar slice. |
| `text_contains(text, needle)` | `String, String -> Boolean` | Search membership. |
| `text_replace(text, from, to)` | `String, String, String -> String` | Replaces all byte-matched occurrences. |
| `text_split(text, separator)` | `String, String -> Array<String>` | Splits at a non-empty separator. |
| `text_join(values, separator)` | `Array<String>, String -> String` | Joins string values. |
| `text_trim(text)` | `String -> String` | Removes ASCII whitespace at both ends. |
| `text_upper(text)` | `String -> String` | ASCII letters to uppercase; non-ASCII bytes remain unchanged. |
| `text_lower(text)` | `String -> String` | ASCII letters to lowercase; non-ASCII bytes remain unchanged. |
| `text_compare(left, right)` | `String, String -> Integer` | `-1`, `0`, or `1` by UTF-8 lexicographic bytes. |

## Collections

Existing collection creation and mutation APIs remain available. Additional utilities:

| Function | Signature | Behavior |
|---|---|---|
| `array_sort(values)` | `Array<T> -> Array<T>` | Sorts homogeneous Integer, Decimal, String, or Boolean arrays. |
| `array_find(values, value)` | `Array<T>, T -> Integer` | Structural first match or `-1`. |
| `map_keys_all(map)` | `Map<K,V> -> Array<K>` | Returns ordered keys. |
| `map_values_all(map)` | `Map<K,V> -> Array<V>` | Returns values in key order. |
| `set_items_all(set)` | `Set<T> -> Array<T>` | Returns ordered items. |
| `collection_copy(value)` | `Array/Map/Set -> same kind` | Creates a shallow outer copy. |
| `collection_equals(left, right)` | `Any, Any -> Boolean` | Structural/runtime equality. |

Predicate-based filtering and mapping are not exposed as native stubs. They require
deed/predicate call support in the native ABI and remain staged for the next runtime
integration pass.

## Filesystem

All paths are native operating-system paths. The implementation does not execute shell
commands and never expands macros.

| Function | Signature | Behavior |
|---|---|---|
| `fs_read(path)` | `String -> String` | Reads a file as UTF-8 bytes without source transcoding. |
| `fs_write(path, text)` | `String, String -> Void` | Creates/truncates and writes a file. |
| `fs_append(path, text)` | `String, String -> Void` | Appends bytes to a file. |
| `fs_exists(path)` | `String -> Boolean` | Checks path existence. |
| `fs_list(path)` | `String -> Array<String>` | Lists immediate child names in lexical order. |
| `fs_base_name(path)` | `String -> String` | Returns the final path component. |
| `fs_dir_name(path)` | `String -> String` | Returns the parent path. |
| `fs_make_dir(path)` | `String -> Boolean` | Creates directories and reports whether anything was created. |

Read/write/list failures use `R4401`–`R4406`.

## Time

| Function | Signature | Behavior |
|---|---|---|
| `time_now()` | `Void -> Integer` | Unix epoch milliseconds. |
| `time_steady()` | `Void -> Decimal` | Steady-clock milliseconds as Decimal. |
| `time_format(millis, format)` | `Integer, String -> String` | Formats local time with C `strftime`. |
| `time_from_millis(millis)` | `Integer -> Decimal` | Converts milliseconds to seconds. |

## Random

| Function | Signature | Behavior |
|---|---|---|
| `random_seed(seed)` | `Integer -> Void` | Seeds the process-global MT19937_64 engine. |
| `random_integer(low, high)` | `Integer, Integer -> Integer` | Uniform inclusive integer range. |
| `random_decimal(low, high)` | numeric pair -> Decimal | Uniform real range. |
| `random_boolean()` | `Void -> Boolean` | One pseudorandom bit. |

Invalid ranges produce `R4601` or `R4602`. The engine is deterministic per seed.

## System

| Function | Signature | Behavior |
|---|---|---|
| `system_arguments()` | `Void -> Array<String>` | Program arguments visible to the runtime. |
| `system_environment(name)` | `String -> String` | Environment value or empty String if absent. |
| `system_platform()` | `Void -> String` | `windows`, `linux`, `macos`, or `unknown`. |
| `system_exit(code)` | `Integer -> Void` | Calls the native process exit function. |
| `system_runtime()` | `Void -> String` | Returns `BHASA B BVM C++20`. |

## Testing

| Function | Signature | Behavior |
|---|---|---|
| `test_register(name)` | `String -> Void` | Registers a named test result as initially successful. |
| `test_assert(condition, name?)` | `Boolean[, String] -> Void` | Marks a test failure and raises `T0001` on false. |
| `test_run()` | `Void -> Boolean` | Returns true when at least one test exists and all pass. |
| `test_report()` | `Void -> Void` | Appends PASS/FAIL lines and a total to BVM output. |
