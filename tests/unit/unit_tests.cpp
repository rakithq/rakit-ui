// Unit tests at module seams: the C++ interfaces of core modules (HTML
// parser, CSS cascade, layout, expressions, spatial navigation). Each module
// gets its own <module>_tests.cpp file next to this one, added to
// rakit_ui_unit_tests in tests/CMakeLists.txt. Tests use only the public
// interface of a module, not its internals.
#include "rakit_test.hpp" // IWYU pragma: keep (the module tests are in other files)
