#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"

#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// True when `name` can be the name of a custom tag: as in HTML, a lower case
// ASCII letter first, and a hyphen.
bool is_custom_element_name(std::string_view name) noexcept;

// True when the parsed nodes have a template, a slot or a custom tag, so that
// they need expand_templates().
bool needs_template_expansion(std::span<const Node> nodes) noexcept;

// Makes the tree of a parsed document with each custom tag expanded: the tag
// stays as the host element, and the content of the template whose id is its
// name goes in it. Each slot in the content gets the children of the use
// that go to it, or its own children when there are none. Template elements
// and their content are not in the tree. `text` holds all names, values and
// text of the nodes; the tree keeps it. Reports a warning for each template
// and custom tag that cannot be used. Gives Error::out_of_memory when the
// host has no memory.
std::expected<Dom, Error> expand_templates(std::span<const Node> nodes,
                                           std::span<const Attribute> attributes, Array<char> text,
                                           const HostAllocator& allocator,
                                           const DiagnosticSink& diagnostics) noexcept;

} // namespace rakit::ui
