#pragma once

#include "core/dom.hpp"

#include <utility>

namespace rakit::ui {

// A loaded HTML document.
class Document {
  public:
    explicit Document(Dom dom) noexcept : dom_(std::move(dom)) {}

    [[nodiscard]] const Dom& dom() const noexcept { return dom_; }

  private:
    Dom dom_;
};

} // namespace rakit::ui
