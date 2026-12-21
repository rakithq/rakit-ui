// A context with one document and helpers for the input functions of the
// C API, for the tests of input and focus.
#pragma once

#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace rakit::test {

// Records each call of a host function as one line of text, such as
// "start('level 1', 2, true)", and the element of the last call.
struct CallRecorder {
    std::vector<std::string> lines;
    // The number arguments of all calls, in order.
    std::vector<double> numbers;
    rkui_document document = 0;
    rkui_element element = 0;

    static void record(void* user_data, const rkui_call* call) {
        auto* self = static_cast<CallRecorder*>(user_data);
        std::string line(call->name, call->name_length);
        line += '(';
        for (std::uint32_t index = 0; index < call->argument_count; ++index) {
            const rkui_value& value = call->arguments[index];
            if (index != 0) {
                line += ", ";
            }
            if (value.type == RKUI_VALUE_NUMBER) {
                self->numbers.push_back(value.number);
                std::array<char, 32> number{};
                std::snprintf(number.data(), number.size(), "%g", value.number);
                line += number.data();
            } else if (value.type == RKUI_VALUE_STRING) {
                line += '\'';
                line.append(value.string, value.string_length);
                line += '\'';
            } else {
                line += value.boolean != 0 ? "true" : "false";
            }
        }
        line += ')';
        self->lines.push_back(line);
        self->document = call->document;
        self->element = call->element;
    }
};

// A context with one document from "menu.html" and "menu.css", a viewport of
// 800 x 600 px and its first update.
class InputFixture {
  public:
    // `setup` runs before the load, for example to make the models of the
    // document. `head` comes before the HTML text.
    InputFixture(TestHost& host, std::string_view html, std::string_view css,
                 const std::function<void(rkui_context*)>& setup = {},
                 std::string_view head = R"(<link rel="stylesheet" href="menu.css">)")
        : context_(host) {
        host.files.add("menu.html", std::string(head) + std::string(html));
        host.files.add("menu.css", std::string(css));
        REQUIRE(context_.ok());
        if (setup) {
            setup(context_.get());
        }
        REQUIRE(rkui_document_load(context_.get(), "menu.html", 9, &document_) == RKUI_OK);
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 800.0F;
        viewport.height = 600.0F;
        REQUIRE(rkui_set_viewport(context_.get(), &viewport) == RKUI_OK);
        REQUIRE(rkui_update(context_.get(), 0.0F) == RKUI_OK);
        ok_ = true;
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] rkui_context* get() const noexcept { return context_.get(); }
    [[nodiscard]] rkui_document document() const noexcept { return document_; }

    // Moves the pointer and gives the used flag.
    [[nodiscard]] std::uint32_t move(float x_position, float y_position) const {
        std::uint32_t used = 7;
        CHECK(rkui_pointer_move(get(), x_position, y_position, &used) == RKUI_OK);
        return used;
    }

    // Presses or releases a button and gives the used flag.
    [[nodiscard]] std::uint32_t button(rkui_pointer_button_id which, bool pressed) const {
        std::uint32_t used = 7;
        CHECK(rkui_pointer_button(get(), which, pressed ? 1 : 0, &used) == RKUI_OK);
        return used;
    }
    [[nodiscard]] std::uint32_t press() const { return button(RKUI_POINTER_BUTTON_PRIMARY, true); }
    [[nodiscard]] std::uint32_t release() const {
        return button(RKUI_POINTER_BUTTON_PRIMARY, false);
    }

    // The handle of the element with the id `element_id` in the first
    // document.
    [[nodiscard]] rkui_element element(std::string_view element_id) const {
        rkui_element found = 0;
        CHECK(rkui_document_find_element_by_id(get(), document_, element_id.data(),
                                               element_id.size(), &found) == RKUI_OK);
        return found;
    }

    // The box of the element with the id `element_id` from the last update.
    [[nodiscard]] rkui_element_layout layout(std::string_view element_id) const {
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        CHECK(rkui_element_get_layout(get(), element(element_id), &layout) == RKUI_OK);
        return layout;
    }

    // Registers `name` with a recorder.
    void record(std::string_view name, CallRecorder& calls) const {
        CHECK(rkui_register_function(get(), name.data(), name.size(), &CallRecorder::record,
                                     &calls) == RKUI_OK);
    }

    // Moves the pointer to a place, then presses and releases the primary
    // button there.
    void click(float x_position, float y_position) const {
        (void)move(x_position, y_position);
        (void)press();
        (void)release();
    }

    // The computed value of `property` of the element with the id
    // `element_id` in `document`, after an update.
    [[nodiscard]] std::string computed_in(rkui_document document, std::string_view element_id,
                                          std::string_view property) const {
        CHECK(rkui_update(get(), 0.0F) == RKUI_OK);
        rkui_element element = 0;
        CHECK(rkui_document_find_element_by_id(get(), document, element_id.data(),
                                               element_id.size(), &element) == RKUI_OK);
        std::array<char, 256> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(get(), element, property.data(), property.size(),
                                              buffer.data(), buffer.size(), &length) == RKUI_OK);
        return {buffer.data(), length <= buffer.size() ? length : 0};
    }

    // The computed value of `property` of the element with the id
    // `element_id` in the first document, after an update.
    [[nodiscard]] std::string computed(std::string_view element_id,
                                       std::string_view property) const {
        return computed_in(document_, element_id, property);
    }

  private:
    TestContext context_;
    rkui_document document_ = 0;
    // True when all setup steps worked.
    bool ok_ = false;
};

} // namespace rakit::test
