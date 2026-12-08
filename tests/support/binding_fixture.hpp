// A context with one document for the tests of bindings and the DOM
// functions, and host values and lists to bind.
#pragma once

#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace rakit::test {

// Checks a text and prints it when it is not the expected text.
inline bool same(const std::string& actual, std::string_view expected) {
    if (actual != expected) {
        std::printf("  got:      \"%s\"\n  expected: \"%.*s\"\n", actual.c_str(),
                    static_cast<int>(expected.size()), expected.data());
    }
    return actual == expected;
}

// The diagnostics of a host, without the warnings about text with no font:
// the fixtures have no fonts.
inline std::string messages(const TestHost& host) {
    const std::string all = host.diagnostics.text();
    std::string kept;
    std::size_t start = 0;
    while (start < all.size()) {
        const std::size_t end = all.find('\n', start);
        const std::string line = all.substr(start, end - start + 1);
        if (!line.contains("the text has no font")) {
            kept += line;
        }
        start = end + 1;
    }
    return kept;
}

// How a fixture shows its document.
enum class Show : std::uint8_t {
    // html has display: none, so that text with no font gives no warning.
    nothing,
    // The elements have boxes; text has no font.
    boxes,
};

// A context with one document from "screen.html" and "screen.css", and a
// viewport of 800 x 600 px. The link to the style sheet comes first, so the
// HTML starts at column 42.
class BindingFixture {
  public:
    BindingFixture(TestHost& host, std::string_view html, std::string_view css = "",
                   Show show = Show::nothing)
        : context_(host) {
        host.files.add("screen.html",
                       R"(<link rel="stylesheet" href="screen.css">)" + std::string(html));
        host.files.add("screen.css", (show == Show::nothing ? "html { display: none }\n" : "") +
                                         std::string(css));
        REQUIRE(context_.ok());
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 800.0F;
        viewport.height = 600.0F;
        REQUIRE(rkui_set_viewport(context_.get(), &viewport) == RKUI_OK);
        ok_ = true;
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] rkui_context* get() const noexcept { return context_.get(); }
    [[nodiscard]] rkui_document document() const noexcept { return document_; }

    // Loads the document.
    [[nodiscard]] bool load() {
        return rkui_document_load(get(), "screen.html", 11, &document_) == RKUI_OK;
    }

    [[nodiscard]] bool update() const { return rkui_update(get(), 0.0F) == RKUI_OK; }

    [[nodiscard]] rkui_model model(std::string_view name) const {
        rkui_model made = 0;
        CHECK(rkui_model_create(get(), name.data(), name.size(), &made) == RKUI_OK);
        return made;
    }

    [[nodiscard]] rkui_element element(std::string_view element_id) const {
        rkui_element found = 0;
        CHECK(rkui_document_find_element_by_id(get(), document_, element_id.data(),
                                               element_id.size(), &found) == RKUI_OK);
        return found;
    }

    // The text of the element with the id, or "(none)" when no element has
    // it.
    [[nodiscard]] std::string text(std::string_view element_id) const {
        const rkui_element found = element(element_id);
        if (found == 0) {
            return "(none)";
        }
        std::size_t length = 0;
        CHECK(rkui_element_get_text(get(), found, nullptr, 0, &length) == RKUI_OK);
        std::string text(length, '\0');
        CHECK(rkui_element_get_text(get(), found, text.data(), text.size(), &length) == RKUI_OK);
        return text;
    }

    // The value of an attribute of the element with the id, or "(none)" when
    // the element does not have it.
    [[nodiscard]] std::string attribute(std::string_view element_id, std::string_view name) const {
        return attribute_of(element(element_id), name);
    }

    // The value of an attribute of an element, or "(none)" when the element
    // does not have it.
    [[nodiscard]] std::string attribute_of(rkui_element found, std::string_view name) const {
        std::size_t length = 0;
        std::uint32_t has = 7;
        CHECK(rkui_element_get_attribute(get(), found, name.data(), name.size(), nullptr, 0,
                                         &length, &has) == RKUI_OK);
        if (has == 0) {
            return "(none)";
        }
        std::string value(length, '\0');
        CHECK(rkui_element_get_attribute(get(), found, name.data(), name.size(), value.data(),
                                         value.size(), &length, &has) == RKUI_OK);
        return value;
    }

    [[nodiscard]] std::string style(std::string_view element_id, std::string_view property) const {
        std::array<char, 64> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(get(), element(element_id), property.data(),
                                              property.size(), buffer.data(), buffer.size(),
                                              &length) == RKUI_OK);
        return {buffer.data(), length};
    }

  private:
    TestContext context_;
    rkui_document document_ = 0;
    bool ok_ = false;
};

inline rkui_binding binding_of(rkui_binding_type type, const void* data, std::uint32_t flags = 0) {
    rkui_binding binding{};
    binding.struct_size = sizeof(rkui_binding);
    binding.type = type;
    binding.flags = flags;
    binding.data = data;
    return binding;
}

// Binds a host value to a name of a model, and checks the result.
template <class T>
void bind(rkui_context* context, rkui_model model, std::string_view name, rkui_binding_type type,
          const T* value, std::uint32_t flags = 0) {
    const rkui_binding binding = binding_of(type, value, flags);
    CHECK(rkui_model_bind(context, model, name.data(), name.size(), &binding) == RKUI_OK);
}

inline void bind_text(rkui_context* context, rkui_model model, std::string_view name,
                      const char* text, std::uint32_t flags = 0) {
    const rkui_binding binding = binding_of(RKUI_BINDING_STRING, text, flags);
    CHECK(rkui_model_bind(context, model, name.data(), name.size(), &binding) == RKUI_OK);
}

// A list of save slots of the host: each item has a name and a level.
struct SlotList {
    std::vector<std::string> names;
    std::vector<std::int32_t> levels;
    // Calls of bind_item, and the last item, for tests that keep it.
    std::size_t binds = 0;
    rkui_item* last_item = nullptr;

    static std::uint32_t count(void* user_data) {
        return static_cast<std::uint32_t>(static_cast<SlotList*>(user_data)->names.size());
    }

    static void bind_item(void* user_data, std::uint32_t index, rkui_item* item) {
        auto* self = static_cast<SlotList*>(user_data);
        ++self->binds;
        self->last_item = item;
        const rkui_binding name = binding_of(RKUI_BINDING_STRING, self->names.at(index).c_str());
        CHECK(rkui_item_bind(item, "name", 4, &name) == RKUI_OK);
        if (index < self->levels.size()) {
            const rkui_binding level = binding_of(RKUI_BINDING_INT32, &self->levels.at(index));
            CHECK(rkui_item_bind(item, "level", 5, &level) == RKUI_OK);
        }
    }

    [[nodiscard]] rkui_binding binding(std::uint32_t flags = 0) {
        rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr, flags);
        list.list.user_data = this;
        list.list.count = &count;
        list.list.bind_item = &bind_item;
        return list;
    }
};

// A list of texts: each item is a text itself.
struct TextList {
    std::vector<std::string> texts;

    static std::uint32_t count(void* user_data) {
        return static_cast<std::uint32_t>(static_cast<TextList*>(user_data)->texts.size());
    }

    static void bind_item(void* user_data, std::uint32_t index, rkui_item* item) {
        const auto* self = static_cast<TextList*>(user_data);
        const rkui_binding text = binding_of(RKUI_BINDING_STRING, self->texts.at(index).c_str());
        CHECK(rkui_item_bind(item, nullptr, 0, &text) == RKUI_OK);
    }

    [[nodiscard]] rkui_binding binding() {
        rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
        list.list.user_data = this;
        list.list.count = &count;
        list.list.bind_item = &bind_item;
        return list;
    }
};

inline void bind_list(rkui_context* context, rkui_model model, std::string_view name,
                      const rkui_binding& list) {
    CHECK(rkui_model_bind(context, model, name.data(), name.size(), &list) == RKUI_OK);
}

} // namespace rakit::test
