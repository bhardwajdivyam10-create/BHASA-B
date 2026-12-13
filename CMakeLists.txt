cmake_minimum_required(VERSION 3.25)

project(BHASA_B VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(bhasa_compiler
  src/source_reader.cpp
  src/lexer.cpp
  src/parser.cpp
  src/semantic.cpp
  src/types.cpp
  src/ir.cpp
  src/optimizer.cpp
  src/bytecode.cpp
  src/vm.cpp
  src/runtime.cpp
)

target_include_directories(bhasa_compiler PUBLIC include)
target_compile_features(bhasa_compiler PUBLIC cxx_std_20)
target_compile_definitions(bhasa_compiler PRIVATE BHASA_B_VERSION="0.1.0")

add_executable(bhasac
  tools/bhasac.cpp
)
target_link_libraries(bhasac PRIVATE bhasa_compiler)

add_executable(bhasa
  tools/bhasa.cpp
)
target_link_libraries(bhasa PRIVATE bhasa_compiler)

add_executable(bhasa-shell
  tools/bhasa_shell.cpp
)
target_link_libraries(bhasa-shell PRIVATE bhasa_compiler)

enable_testing()
add_executable(lexer_tests
  tests/lexer_tests.cpp
)
target_link_libraries(lexer_tests PRIVATE bhasa_compiler)
add_test(NAME lexer_tests COMMAND lexer_tests)

add_executable(parser_tests
  tests/parser_tests.cpp
)
target_link_libraries(parser_tests PRIVATE bhasa_compiler)
add_test(NAME parser_tests COMMAND parser_tests)

add_executable(semantic_tests
  tests/semantic_tests.cpp
)
target_link_libraries(semantic_tests PRIVATE bhasa_compiler)
add_test(NAME semantic_tests COMMAND semantic_tests)

add_executable(type_tests
  tests/type_tests.cpp
)
target_link_libraries(type_tests PRIVATE bhasa_compiler)
add_test(NAME type_tests COMMAND type_tests)

add_executable(ir_tests
  tests/ir_tests.cpp
)
target_link_libraries(ir_tests PRIVATE bhasa_compiler)
add_test(NAME ir_tests COMMAND ir_tests)

add_executable(optimizer_tests
  tests/optimizer_tests.cpp
)
target_link_libraries(optimizer_tests PRIVATE bhasa_compiler)
add_test(NAME optimizer_tests COMMAND optimizer_tests)

add_executable(bytecode_tests
  tests/bytecode_tests.cpp
)
target_link_libraries(bytecode_tests PRIVATE bhasa_compiler)
add_test(NAME bytecode_tests COMMAND bytecode_tests)

add_executable(vm_tests
  tests/vm_tests.cpp
)
target_link_libraries(vm_tests PRIVATE bhasa_compiler)
add_test(NAME vm_tests COMMAND vm_tests)

add_executable(runtime_tests
  tests/runtime_tests.cpp
)
target_link_libraries(runtime_tests PRIVATE bhasa_compiler)
add_test(NAME runtime_tests COMMAND runtime_tests)

install(TARGETS bhasac bhasa bhasa-shell bhasa_compiler
  RUNTIME DESTINATION bin
  ARCHIVE DESTINATION lib
)
install(DIRECTORY include/bhasa DESTINATION include)
install(DIRECTORY examples DESTINATION share/bhasa)
install(FILES
  README.md
  BHASA_B_SPEC.md
  ARCHITECTURE.md
  STANDARD_LIBRARY.md
  CHANGELOG.md
  TEST_REPORT.md
  DESTINATION share/bhasa/docs
)

