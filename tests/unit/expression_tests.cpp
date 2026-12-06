// Unit tests of the expression module: expression and values in, value or
// error out.
#include "core/diagnostics.hpp"
#include "core/expression.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstdio>
#include <expected>
#include <functional>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using rakit::ui::EvaluationError;
using rakit::ui::ExpressionIndex;
using rakit::ui::Expressions;
using rakit::ui::ExpressionScope;
using rakit::ui::ExpressionSyntax;
using rakit::ui::HostAllocator;
using rakit::ui::NotFound;
using rakit::ui::SourcePosition;

namespace {

std::string position_text(SourcePosition position) {
    return std::to_string(position.line) + ":" + std::to_string(position.column);
}

std::string value_text(const rkui_value& value) {
    if (value.type == RKUI_VALUE_NUMBER) {
        std::array<char, 32> number{};
        std::snprintf(number.data(), number.size(), "%g", value.number);
        return number.data();
    }
    if (value.type == RKUI_VALUE_STRING) {
        return "'" + std::string(value.string, value.string_length) + "'";
    }
    return value.boolean != 0 ? "true" : "false";
}

rkui_value number(double value) {
    return rkui_value{
        .type = RKUI_VALUE_NUMBER,
        .boolean = 0,
        .number = value,
        .string = nullptr,
        .string_length = 0,
    };
}

rkui_value boolean(bool value) {
    return rkui_value{
        .type = RKUI_VALUE_BOOLEAN,
        .boolean = value ? 1U : 0U,
        .number = 0.0,
        .string = nullptr,
        .string_length = 0,
    };
}

rkui_value text(std::string_view value) {
    return rkui_value{
        .type = RKUI_VALUE_STRING,
        .boolean = 0,
        .number = 0.0,
        .string = value.data(),
        .string_length = value.size(),
    };
}

// The values and functions that the expressions of a test read, and a list
// of the calls, such as "f(1, 'a')".
class TestScope {
  public:
    using Function = std::function<rkui_value(std::span<const rkui_value>)>;

    std::map<std::string, rkui_value, std::less<>> values;
    std::map<std::string, Function, std::less<>> functions;
    std::vector<std::string> calls;
    // The errors that the evaluation reported and went on after.
    std::vector<std::string> reports;

    [[nodiscard]] ExpressionScope scope() {
        return {.user_data = this, .find = &find, .call = &call, .report = &report};
    }

  private:
    static void report(void* user_data, const EvaluationError& error) noexcept {
        static_cast<TestScope*>(user_data)->reports.push_back(std::string(error.name) + " at " +
                                                              position_text(error.position));
    }

    static std::expected<rkui_value, NotFound> find(void* user_data,
                                                    std::string_view name) noexcept {
        auto* self = static_cast<TestScope*>(user_data);
        const auto found = self->values.find(name);
        if (found == self->values.end()) {
            return std::unexpected(NotFound::not_found);
        }
        return found->second;
    }

    static std::expected<rkui_value, NotFound> call(void* user_data, std::string_view name,
                                                    std::span<const rkui_value> arguments,
                                                    SourcePosition position) noexcept {
        auto* self = static_cast<TestScope*>(user_data);
        const auto found = self->functions.find(name);
        if (found == self->functions.end()) {
            return std::unexpected(NotFound::not_found);
        }
        std::string line = std::string(name) + "(";
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            line += (index == 0 ? "" : ", ") + value_text(arguments[index]);
        }
        self->calls.push_back(line + ") at " + position_text(position));
        return found->second(arguments);
    }
};

// Parses and evaluates `source`, which starts at line 1, column 1, and gives
// the result as text: a value, "syntax <message> at <line>:<column>" or
// "error <kind> '<name>' at <line>:<column>".
std::string run(std::string_view source, TestScope& scope) {
    rakit::test::CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    std::string result;
    {
        Expressions expressions(allocator, RKUI_MEMORY_TAG_DOCUMENT);
        const std::expected<ExpressionIndex, ExpressionSyntax> parsed =
            expressions.parse(source, SourcePosition{.line = 1, .column = 1}, true);
        if (!parsed) {
            result = "syntax " + std::string(rakit::ui::message_of(parsed.error().error)) + " at " +
                     position_text(parsed.error().position);
        } else {
            const ExpressionScope expression_scope = scope.scope();
            const std::expected<rkui_value, EvaluationError> value =
                expressions.evaluate(*parsed, expression_scope);
            if (value) {
                result = value_text(*value);
                for (const std::string& report : scope.reports) {
                    result += "; reported " + report;
                }
            } else {
                constexpr std::array<const char*, 3> kinds = {
                    "unknown value",
                    "unknown function",
                    "not a number",
                };
                result = std::string("error ") +
                         kinds.at(static_cast<std::size_t>(value.error().kind)) + " '" +
                         std::string(value.error().name) + "' at " +
                         position_text(value.error().position);
            }
        }
    }
    if (counting.live_allocations() != 0 || counting.errors() != 0) {
        result += " (memory problem)";
    }
    return result;
}

std::string run(std::string_view source) {
    TestScope scope;
    return run(source, scope);
}

// Checks a result and prints it when it is not the expected text.
bool same(const std::string& actual, std::string_view expected) {
    if (actual != expected) {
        std::printf("  got:      %s\n  expected: %.*s\n", actual.c_str(),
                    static_cast<int>(expected.size()), expected.data());
    }
    return actual == expected;
}

} // namespace

TEST_CASE("an expression gives the value of a number, a string or a boolean literal") {
    CHECK(same(run("1.5"), "1.5"));
    CHECK(same(run("-2e3"), "-2000"));
    CHECK(same(run("'level 1'"), "'level 1'"));
    CHECK(same(run(" \"it's\" "), "'it's'"));
    CHECK(same(run("true"), "true"));
    CHECK(same(run("false"), "false"));
}

TEST_CASE("a name gives the value of the scope, also a name with dots") {
    TestScope scope;
    scope.values["volume"] = number(0.5);
    scope.values["audio.music"] = text("on");
    scope.values["$x_1"] = boolean(true);
    CHECK(same(run("volume", scope), "0.5"));
    CHECK(same(run("audio.music", scope), "'on'"));
    CHECK(same(run("$x_1", scope), "true"));
}

TEST_CASE("a name that the scope does not have gives an error at the name") {
    TestScope scope;
    scope.values["a"] = boolean(true);
    CHECK(same(run("a && missing", scope), "error unknown value 'missing' at 1:6"));
}

TEST_CASE("! gives the opposite of the truth of a value, as in JavaScript") {
    TestScope scope;
    scope.values["zero"] = number(0.0);
    scope.values["nan"] = number(std::numeric_limits<double>::quiet_NaN());
    scope.values["empty"] = text("");
    scope.values["word"] = text("a");
    CHECK(same(run("!true"), "false"));
    CHECK(same(run("!false"), "true"));
    CHECK(same(run("!zero", scope), "true"));
    CHECK(same(run("!nan", scope), "true"));
    CHECK(same(run("!empty", scope), "true"));
    CHECK(same(run("!word", scope), "false"));
    CHECK(same(run("!2"), "false"));
    CHECK(same(run("!-1"), "false"));
    CHECK(same(run("!!2"), "true"));
}

TEST_CASE("&& and || give a boolean and do not read the right side when the left side decides") {
    TestScope scope;
    scope.values["one"] = number(1.0);
    CHECK(same(run("one && 'x'", scope), "true"));
    CHECK(same(run("0 && missing", scope), "false"));
    CHECK(same(run("one || missing", scope), "true"));
    CHECK(same(run("0 || ''", scope), "false"));
    CHECK(same(run("false || 0 || 'x'", scope), "true"));
}

TEST_CASE("&& binds more strongly than ||, and parentheses change the order") {
    CHECK(same(run("true || false && false"), "true"));
    CHECK(same(run("(true || false) && false"), "false"));
    CHECK(same(run("!(true && false)"), "true"));
}

TEST_CASE("== and != are true only for the same type and the same value") {
    TestScope scope;
    scope.values["nan"] = number(std::numeric_limits<double>::quiet_NaN());
    CHECK(same(run("1 == 1.0"), "true"));
    CHECK(same(run("1 == '1'"), "false"));
    CHECK(same(run("1 != '1'"), "true"));
    CHECK(same(run("'ab' == \"ab\""), "true"));
    CHECK(same(run("'ab' == 'abc'"), "false"));
    CHECK(same(run("'ab' == 'cd'"), "false"));
    CHECK(same(run("0 == ''"), "false"));
    CHECK(same(run("false == 0"), "false"));
    CHECK(same(run("true == true"), "true"));
    CHECK(same(run("true != false"), "true"));
    CHECK(same(run("nan == nan", scope), "false"));
    CHECK(same(run("nan != nan", scope), "true"));
}

TEST_CASE("<, <=, > and >= compare numbers") {
    CHECK(same(run("1 < 2"), "true"));
    CHECK(same(run("2 < 2"), "false"));
    CHECK(same(run("2 <= 2"), "true"));
    CHECK(same(run("3 <= 2"), "false"));
    CHECK(same(run("3 > 2"), "true"));
    CHECK(same(run("2 > 2"), "false"));
    CHECK(same(run("2 >= 2"), "true"));
    CHECK(same(run("1 >= 2"), "false"));
}

TEST_CASE("a comparison with a value that is not a number reports an error and gives false") {
    CHECK(same(run("1 < 'a'"), "false; reported < at 1:3"));
    CHECK(same(run("true >= 1"), "false; reported >= at 1:6"));
    CHECK(same(run("!(1 < 'a')"), "true; reported < at 1:5"));
}

TEST_CASE("comparisons bind more strongly than && and ==, as in JavaScript") {
    CHECK(same(run("1 < 2 && 3 > 4"), "false"));
    CHECK(same(run("1 < 2 == true"), "true"));
    CHECK(same(run("1 == 1 && 2 != 2 || true"), "true"));
}

TEST_CASE("a call gives the result of the host function with the values of its arguments") {
    TestScope scope;
    scope.values["seconds"] = number(90.0);
    scope.functions["format_time"] = [](std::span<const rkui_value> arguments) {
        return arguments[0].number == 90.0 ? text("1:30") : text("?");
    };
    scope.functions["none"] = [](std::span<const rkui_value>) { return boolean(true); };
    CHECK(same(run("format_time(seconds)", scope), "'1:30'"));
    CHECK(same(run(" none ( ) ", scope), "true"));
    CHECK(same(run("format_time(1, 'a', true)", scope), "'?'"));
    REQUIRE(scope.calls.size() == 3);
    CHECK(same(scope.calls[0], "format_time(90) at 1:1"));
    CHECK(same(scope.calls[1], "none() at 1:2"));
    CHECK(same(scope.calls[2], "format_time(1, 'a', true) at 1:1"));
}

TEST_CASE("a call in a call gives its result as an argument") {
    TestScope scope;
    scope.functions["twice"] = [](std::span<const rkui_value> arguments) {
        return number(arguments[0].number * 2.0);
    };
    CHECK(same(run("twice(twice(3)) == 12", scope), "true"));
}

TEST_CASE("a call of a function that the scope does not have gives an error at the name") {
    TestScope scope;
    CHECK(same(run("true && nothing(1)", scope), "error unknown function 'nothing' at 1:9"));
}

TEST_CASE("an error in an argument stops the call") {
    TestScope scope;
    scope.functions["f"] = [](std::span<const rkui_value>) { return boolean(true); };
    CHECK(same(run("f(missing)", scope), "error unknown value 'missing' at 1:3"));
    CHECK(scope.calls.empty());
}

TEST_CASE("has_call is true only for an expression with a call") {
    rakit::test::CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Expressions expressions(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    const SourcePosition start{.line = 1, .column = 1};
    const auto plain = expressions.parse("a && !(b < 2)", start, true);
    const auto inner = expressions.parse("a || !(f() < 2)", start, true);
    REQUIRE(plain.has_value());
    REQUIRE(inner.has_value());
    CHECK(!expressions.has_call(*plain));
    CHECK(expressions.has_call(*inner));
}

TEST_CASE("a text that is not a valid expression gives a syntax error at its place") {
    CHECK(same(run(""), "syntax expected a value: a name, a number, a text in quotes, true, "
                        "false or '(' at 1:1"));
    CHECK(same(run("a &&"), "syntax expected a value: a name, a number, a text in quotes, true, "
                            "false or '(' at 1:5"));
    CHECK(same(run("(a"), "syntax expected ')' at 1:3"));
    CHECK(same(run("f(1 2)"), "syntax expected ',' or ')' after an argument at 1:5"));
    CHECK(same(run("a b"), "syntax expected an operator or the end at 1:3"));
    CHECK(same(run("'abc"), "syntax the text has no end quote at 1:1"));
    CHECK(same(run("'a\\b'"), "syntax a text cannot have a backslash: use the other quote for a "
                              "quote in the text at 1:3"));
    CHECK(same(run("a = 1"), "syntax use '==' to compare at 1:3"));
    CHECK(same(run("a & b"), "syntax use '&&' for and at 1:3"));
    CHECK(same(run("a | b"), "syntax use '||' for or at 1:3"));
    CHECK(same(run("1x"), "syntax expected a value: a name, a number, a text in quotes, true, "
                          "false or '(' at 1:1"));
    CHECK(same(run("1e"), "syntax expected a value: a name, a number, a text in quotes, true, "
                          "false or '(' at 1:1"));
    CHECK(same(run("1e+"), "syntax expected a value: a name, a number, a text in quotes, true, "
                           "false or '(' at 1:1"));
    CHECK(same(run("a."), "syntax expected a value: a name, a number, a text in quotes, true, "
                          "false or '(' at 1:1"));
}

TEST_CASE("an expression can nest 32 levels, and more gives a syntax error") {
    std::string ok_text(31, '(');
    ok_text += '1';
    ok_text += std::string(31, ')');
    CHECK(same(run(ok_text), "1"));
    std::string deep(32, '(');
    deep += '1';
    deep += std::string(32, ')');
    CHECK(same(run(deep), "syntax the expression is nested too deep at 1:32"));
    CHECK(same(run(std::string(40, '!') + "true"),
               "syntax the expression is nested too deep at 1:32"));
}

TEST_CASE("! that are not nested in each other do not count as levels") {
    TestScope scope;
    scope.functions["f"] = [](std::span<const rkui_value>) { return boolean(false); };
    std::string arguments = "!1";
    for (int index = 1; index < 16; ++index) {
        arguments += ", !1";
    }
    const std::string call = "f(" + arguments + ")";
    CHECK(same(run(call + " || " + call + " || " + call, scope), "false"));
}

TEST_CASE("a long chain of operators is a deep tree too, and gives a syntax error") {
    std::string chain = "true";
    for (int index = 1; index < 32; ++index) {
        chain += " && true";
    }
    CHECK(same(run(chain), "true"));
    CHECK(same(run(chain + " && true"), "syntax the expression is nested too deep at 1:254"));
}

TEST_CASE("a call can have 32 arguments, and more gives a syntax error") {
    TestScope scope;
    scope.functions["f"] = [](std::span<const rkui_value> arguments) {
        return number(static_cast<double>(arguments.size()));
    };
    std::string all = "f(1";
    for (int index = 1; index < 32; ++index) {
        all += ",1";
    }
    CHECK(same(run(all + ")", scope), "32"));
    CHECK(same(run(all + ",1)", scope), "syntax a call can have at most 32 arguments at 1:67"));
}

TEST_CASE("positions of a text that is not the same as the source are its start") {
    rakit::test::CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Expressions expressions(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    const auto parsed = expressions.parse("a b", SourcePosition{.line = 4, .column = 9}, false);
    REQUIRE(!parsed.has_value());
    CHECK(parsed.error().position.line == 4);
    CHECK(parsed.error().position.column == 9);
    const auto good =
        expressions.parse("\n  missing", SourcePosition{.line = 4, .column = 9}, true);
    REQUIRE(good.has_value());
    TestScope scope;
    const auto value = expressions.evaluate(*good, scope.scope());
    REQUIRE(!value.has_value());
    CHECK(value.error().position.line == 5);
    CHECK(value.error().position.column == 3);
}

TEST_CASE("a parse that runs out of memory gives out of memory and keeps no memory") {
    std::size_t failures = 0;
    bool parsed_once = false;
    for (std::size_t allowed = 0; allowed < 32 && !parsed_once; ++allowed) {
        rakit::test::CountingAllocator counting;
        const HostAllocator allocator(counting.interface());
        {
            Expressions expressions(allocator, RKUI_MEMORY_TAG_DOCUMENT);
            counting.fail_after(allowed);
            const auto parsed = expressions.parse("f(a, b, c, d, e, f, g, h, i, j) && x || y == 1",
                                                  SourcePosition{.line = 1, .column = 1}, true);
            if (!parsed) {
                ++failures;
                CHECK(parsed.error().error == rakit::ui::ExpressionSyntaxError::out_of_memory);
            }
            parsed_once = parsed.has_value();
        }
        CHECK(counting.live_allocations() == 0);
    }
    CHECK(failures > 0);
    CHECK(parsed_once);
}
