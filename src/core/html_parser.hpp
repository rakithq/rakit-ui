#pragma once

#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"

#include <expected>
#include <string_view>

namespace rakit::ui {

// Parses an HTML document. Reports each warning and error to `diagnostics`.
// After an error, the parse continues as a browser does, to find more errors,
// and stops after max_errors errors (see html_parser.cpp). Gives Error::parse
// when there was an error, and Error::out_of_memory when the host has no
// memory before the first error.
std::expected<Dom, Error> parse_html(std::string_view source, const HostAllocator& allocator,
                                     const DiagnosticSink& diagnostics) noexcept;

} // namespace rakit::ui
