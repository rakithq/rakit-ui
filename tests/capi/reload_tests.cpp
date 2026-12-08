// Tests of hot reload through the C API: rkui_file_changed with files from
// memory that the test changes.
#include "binding_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

using rakit::test::BindingFixture;
using rakit::test::messages;
using rakit::test::same;
using rakit::test::Show;
using rakit::test::TestHost;

namespace {

rkui_result file_changed(const BindingFixture& screen, std::string_view path) {
    return rkui_file_changed(screen.get(), path.data(), path.size());
}

} // namespace

TEST_CASE("reload: a changed style sheet restyles the document with no new load of the HTML") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(same(screen.style("box", "width"), "10px"));

    host.files.add("screen.css", "#box { width: 20px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "20px"));
    CHECK(host.files.loads("screen.html") == 1);
}

TEST_CASE("reload: a style sheet with an error keeps the old styles and reports the error") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px }\n\xff");
    CHECK(file_changed(screen, "screen.css") == RKUI_ERROR_PARSE);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "10px"));
    CHECK(same(messages(host), "error screen.css:2:1 the file is not valid UTF-8\n"));
}

TEST_CASE("reload: a style sheet that the file interface cannot give keeps the old styles") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.remove("screen.css");
    CHECK(file_changed(screen, "screen.css") == RKUI_ERROR_FILE_READ);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "10px"));
    CHECK(same(messages(host), "error screen.html:1:1 the file interface could not give the "
                               "style sheet 'screen.css'\n"));
}

TEST_CASE("reload: a path that no document uses does nothing") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(file_changed(screen, "other.css") == RKUI_OK);
    CHECK(file_changed(screen, "") == RKUI_OK);

    CHECK(host.files.loads("screen.css") == 1);
    CHECK(same(messages(host), ""));
}

TEST_CASE("reload: the new style sheet gives its warnings with its own path") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px; colour: red }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);

    CHECK(same(messages(host), "warning screen.css:1:21 the property 'colour' is not supported\n"));
}

TEST_CASE("reload: a new style sheet keeps element handles and the changes from code") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", ".big { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    const rkui_element box = screen.element("box");
    REQUIRE(rkui_element_add_class(screen.get(), box, "big", 3) == RKUI_OK);
    REQUIRE(screen.update());
    REQUIRE(same(screen.style("box", "width"), "10px"));

    host.files.add("screen.css", ".big { width: 30px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    CHECK(rkui_element_get_layout(screen.get(), box, &layout) == RKUI_OK);
    CHECK(layout.border_box.width == 30.0F);
}

TEST_CASE("reload: each document that links the changed style sheet gets new styles") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    host.files.add("other.html", R"(<link rel="stylesheet" href="screen.css"><p id="box"></p>)");
    REQUIRE(screen.load());
    rkui_document other = 0;
    REQUIRE(rkui_document_load(screen.get(), "other.html", 10, &other) == RKUI_OK);
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    rkui_element box = 0;
    REQUIRE(rkui_document_find_element_by_id(screen.get(), other, "box", 3, &box) == RKUI_OK);
    std::array<char, 16> width{};
    std::size_t length = 0;
    CHECK(rkui_element_get_computed_style(screen.get(), box, "width", 5, width.data(),
                                          width.size(), &length) == RKUI_OK);
    CHECK(same(std::string(width.data(), length), "20px"));
    CHECK(same(screen.style("box", "width"), "20px"));
}

TEST_CASE("reload: rkui_file_changed checks its arguments") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)");
    CHECK(rkui_file_changed(nullptr, "screen.css", 10) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_file_changed(screen.get(), nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_file_changed(screen.get(), nullptr, 0) == RKUI_OK);
}
