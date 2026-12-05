#pragma once

#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"

#include <expected>
#include <string_view>

namespace rakit::ui {

// Parses an HTML document. Reports each warning and error to `diagnostics`.
// Gives Error::parse after an error: the parse stops at the first error.
// Gives Error::out_of_memory when the host has no memory.
std::expected<Dom, Error> parse_html(std::string_view source, const HostAllocator& allocator,
                                     const DiagnosticSink& diagnostics) noexcept;

} // namespace rakit::ui
