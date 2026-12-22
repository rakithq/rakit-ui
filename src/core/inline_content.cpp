#include "core/inline_content.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/font_face.hpp"
#include "core/form_controls.hpp"
#include "core/host_allocator.hpp"
#include "core/layout.hpp"
#include "core/length.hpp"
#include "core/shape_cache.hpp"
#include "core/style.hpp"
#include "core/utf8.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

// The font faces of a style: the best face of each family of font-family
// that has one, in order. The last item can be the first face of the
// document, when no family has a face.
struct FaceList {
    std::array<std::uint16_t, max_font_families> faces{};
    std::uint8_t count = 0;
    // True when no family of the list has a face, and the list holds the
    // first face of the document in its place.
    bool uses_default = false;
};

// Rounds a length of 0 or more to whole px, as a browser rounds font
// metrics.
float round_pixels(float value) noexcept {
    constexpr float half = 0.5F;
    return value <= 0.0F ? 0.0F : static_cast<float>(static_cast<std::int64_t>(value + half));
}

// The rank of a face style for a wanted style: lower is better (CSS Fonts 4,
// section 5.2, step 4.b).
int style_rank(FontStyle wanted, FontStyle face) noexcept {
    if (wanted == face) {
        return 0;
    }
    switch (wanted) {
    case FontStyle::italic:
        return face == FontStyle::oblique ? 1 : 2;
    case FontStyle::oblique:
        return face == FontStyle::italic ? 1 : 2;
    case FontStyle::normal:
        return face == FontStyle::oblique ? 1 : 2;
    }
    return 2;
}

// The rank of a face weight range for a wanted weight: lower is better (CSS
// Fonts 4, section 5.2, step 4.c). A range that holds the weight is best.
// Then, for a wanted weight from 400 to 500, the weights above it up to 500,
// then the weights below it, then above 500. Below 400, the weights below it
// come first; above 500, the weights above it.
float weight_rank(float wanted, float min_weight, float max_weight) noexcept {
    constexpr float lower_limit = 400.0F;
    constexpr float upper_limit = 500.0F;
    // Each group is far from the others, so that a group always wins over
    // the groups after it.
    constexpr float first_group = 10000.0F;
    constexpr float second_group = 2.0F * first_group;
    constexpr float third_group = 3.0F * first_group;
    if (min_weight <= wanted && wanted <= max_weight) {
        return 0.0F;
    }
    const bool above = min_weight > wanted;
    const float distance = above ? min_weight - wanted : wanted - max_weight;
    if (wanted >= lower_limit && wanted <= upper_limit) {
        if (above && min_weight <= upper_limit) {
            return first_group + distance;
        }
        return above ? third_group + distance : second_group + distance;
    }
    const bool preferred = wanted < lower_limit ? !above : above;
    return preferred ? first_group + distance : second_group + distance;
}

// True for the white space that CSS collapses.
bool is_collapsible_space(char letter) noexcept {
    return letter == ' ' || letter == '\t' || letter == '\n' || letter == '\r' || letter == '\f';
}

// True for an ASCII letter or digit, and for the letters of Latin-1 and the
// other scripts before the punctuation block, roughly.
bool is_letter_or_digit(char32_t character) noexcept {
    constexpr char32_t first_latin_letter = 0xC0;
    constexpr char32_t multiplication_sign = 0xD7;
    constexpr char32_t division_sign = 0xF7;
    constexpr char32_t general_punctuation = 0x2000;
    return (character >= U'a' && character <= U'z') || (character >= U'A' && character <= U'Z') ||
           (character >= U'0' && character <= U'9') ||
           (character >= first_latin_letter && character != multiplication_sign &&
            character != division_sign && character < general_punctuation);
}

bool is_digit(char32_t character) noexcept {
    return character >= U'0' && character <= U'9';
}

bool keeps_spaces(WhiteSpace mode) noexcept {
    return mode == WhiteSpace::pre || mode == WhiteSpace::pre_wrap;
}

bool keeps_newlines(WhiteSpace mode) noexcept {
    return mode != WhiteSpace::normal && mode != WhiteSpace::nowrap;
}

bool wraps(WhiteSpace mode) noexcept {
    return mode != WhiteSpace::nowrap && mode != WhiteSpace::pre;
}

constexpr char32_t zero_width_space = 0x200B;
constexpr char32_t hyphen = 0x2010;
constexpr char32_t ellipsis_character = 0x2026;
constexpr char32_t bullet_character = 0x2022;

} // namespace

class InlineBuilder {
  public:
    InlineBuilder(const Dom& dom, std::span<const Style> styles, std::span<const FontFace> faces,
                  const HostAllocator& allocator, const DiagnosticSink& diagnostics,
                  InlineContent& out, ShapeCache* cache, const InlineContent* previous,
                  std::span<const std::uint8_t> changed) noexcept
        : dom_(&dom), styles_(styles), faces_(faces), allocator_(allocator),
          diagnostics_(diagnostics), out_(&out), cache_(cache), previous_(previous),
          changed_(changed), lists_(allocator, RKUI_MEMORY_TAG_TEXT),
          dirty_(allocator, RKUI_MEMORY_TAG_TEXT), boxed_(allocator, RKUI_MEMORY_TAG_TEXT),
          text_(allocator, RKUI_MEMORY_TAG_TEXT), flags_(allocator, RKUI_MEMORY_TAG_TEXT),
          shaped_(allocator, RKUI_MEMORY_TAG_TEXT) {}

    std::expected<void, Error> run() noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> prepared = prepare_nodes(); !prepared) {
            return prepared;
        }
        if (const std::expected<void, Error> marked = mark_dirty(); !marked) {
            return marked;
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            if (boxed_[index] == 0) {
                continue;
            }
            const Node& node = nodes[index];
            const Display display = styles_[index].display;
            const bool container = node.kind == NodeKind::element &&
                                   (display == Display::block || display == Display::inline_block);
            const bool text_item = node.kind == NodeKind::text && display == Display::block;
            if ((container || text_item) && !dirty_.empty() && dirty_[index] == 0) {
                if (const std::expected<void, Error> copied = copy_runs(index); !copied) {
                    return copied;
                }
                continue;
            }
            if (container || text_item) {
                skip_previous_runs(index);
            }
            std::expected<void, Error> built;
            if (container) {
                built = build_container(index);
            } else if (text_item) {
                built = build_text_item(index);
            }
            if (!built) {
                return built;
            }
        }
        return {};
    }

  private:
    // With a previous content: marks the containers whose runs hold changed
    // text. The runs of the other containers are the same as before.
    std::expected<void, Error> mark_dirty() noexcept {
        if (previous_ == nullptr) {
            return {};
        }
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> reserved = dirty_.reserve(nodes.size()); !reserved) {
            return reserved;
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            dirty_.push_back_within_capacity(0);
        }
        for (NodeIndex index = 0; index < nodes.size() && index < changed_.size(); ++index) {
            if (changed_[index] == 0) {
                continue;
            }
            const NodeIndex container = run_container(*dom_, styles_, index);
            if (container != no_node) {
                dirty_[container] = 1;
            }
        }
        return {};
    }

    // Copies the runs of `container` from the previous content.
    std::expected<void, Error> copy_runs(NodeIndex container) noexcept {
        const InlineContent& old = *previous_;
        while (previous_run_ < old.runs_.size() &&
               old.runs_[previous_run_].container == container) {
            const InlineRun& source = old.runs_[previous_run_];
            InlineRun run = source;
            run.first_item = static_cast<std::uint32_t>(out_->items_.size());
            for (const InlineItem& item : old.items(source)) {
                InlineItem copy = item;
                copy.first_glyph = static_cast<std::uint32_t>(out_->glyphs_.size());
                if (const std::expected<void, Error> glyphs =
                        out_->glyphs_.append(old.glyphs(item));
                    !glyphs) {
                    return glyphs;
                }
                if (const std::expected<void, Error> added = out_->items_.push_back(copy); !added) {
                    return added;
                }
            }
            run.first_ellipsis_glyph = static_cast<std::uint32_t>(out_->glyphs_.size());
            if (const std::expected<void, Error> glyphs =
                    out_->glyphs_.append(old.ellipsis(source));
                !glyphs) {
                return glyphs;
            }
            if (const std::expected<void, Error> added = out_->runs_.push_back(run); !added) {
                return added;
            }
            out_->run_starts_[run.first_node] = static_cast<std::uint32_t>(out_->runs_.size() - 1);
            ++previous_run_;
        }
        return {};
    }

    // Steps over the runs of `container` in the previous content: the build
    // makes them again.
    void skip_previous_runs(NodeIndex container) noexcept {
        if (previous_ == nullptr) {
            return;
        }
        const std::span<const InlineRun> runs = previous_->runs();
        while (previous_run_ < runs.size() && runs[previous_run_].container == container) {
            ++previous_run_;
        }
    }

    // Finds the nodes with a box, as the layout does, and the font faces and
    // the font metrics of each element.
    std::expected<void, Error> prepare_nodes() noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> reserved = lists_.reserve(nodes.size()); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = boxed_.reserve(nodes.size()); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = out_->run_starts_.reserve(nodes.size());
            !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = out_->metrics_.reserve(nodes.size());
            !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = out_->intrinsic_.reserve(nodes.size());
            !reserved) {
            return reserved;
        }
        Array<std::uint32_t> depths(allocator_, RKUI_MEMORY_TAG_TEXT);
        if (const std::expected<void, Error> reserved = depths.reserve(nodes.size()); !reserved) {
            return reserved;
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const Node& node = nodes[index];
            const bool top_level = node.parent == no_node;
            const std::uint32_t depth = top_level ? 1 : depths[node.parent] + 1;
            depths.push_back_within_capacity(depth);
            const bool parent_boxed = top_level || (boxed_[node.parent] != 0 &&
                                                    nodes[node.parent].name_or_text != "template");
            const bool boxed =
                parent_boxed && depth <= max_layout_depth &&
                (node.kind == NodeKind::text || styles_[index].display != Display::none);
            boxed_.push_back_within_capacity(boxed ? 1 : 0);
            out_->run_starts_.push_back_within_capacity(no_run);
            if (node.kind == NodeKind::text) {
                lists_.push_back_within_capacity(top_level ? FaceList{} : lists_[node.parent]);
                out_->metrics_.push_back_within_capacity(top_level ? FontBoxMetrics{}
                                                                   : out_->metrics_[node.parent]);
                out_->intrinsic_.push_back_within_capacity(IntrinsicSize{});
                continue;
            }
            prepare_element(index);
        }
        return {};
    }

    // prepare_nodes() for an element: its font faces, its font metrics and
    // the intrinsic size of a control.
    void prepare_element(NodeIndex index) noexcept {
        const Node& node = dom_->nodes()[index];
        // Most elements inherit the font of their parent: they get its faces
        // and metrics again.
        const bool parent_font = node.parent != no_node &&
                                 dom_->nodes()[node.parent].kind == NodeKind::element &&
                                 same_font(styles_[index], styles_[node.parent]);
        const FaceList list = parent_font ? lists_[node.parent] : match_faces(styles_[index]);
        lists_.push_back_within_capacity(list);
        const FontBoxMetrics metrics =
            parent_font ? out_->metrics_[node.parent] : metrics_of(list, styles_[index].font_size);
        out_->metrics_.push_back_within_capacity(metrics);
        out_->intrinsic_.push_back_within_capacity(
            control_intrinsic_size(*dom_, node, styles_[index], metrics));
    }

    // True when `style` has the font of `other` for sure: the same size,
    // weight and style, and families with the same text. An inherited family
    // points to the same text, so a family with other pointers gives false,
    // also when its words are the same.
    [[nodiscard]] static bool same_font(const Style& style, const Style& other) noexcept {
        if (style.font_size != other.font_size || style.font_weight != other.font_weight ||
            style.font_style != other.font_style ||
            style.font_family_count != other.font_family_count) {
            return false;
        }
        for (std::size_t number = 0; number < style.font_family_count; ++number) {
            const FontFamily& family = std::span(style.font_families)[number];
            const FontFamily& parent = std::span(other.font_families)[number];
            if (family.word_count != parent.word_count || family.quoted != parent.quoted) {
                return false;
            }
            for (std::size_t word = 0; word < family.word_count; ++word) {
                const std::string_view text = std::span(family.words)[word];
                const std::string_view parent_text = std::span(parent.words)[word];
                if (text.data() != parent_text.data() || text.size() != parent_text.size()) {
                    return false;
                }
            }
        }
        return true;
    }

    // The best face of each family of the font-family of `style`.
    [[nodiscard]] FaceList match_faces(const Style& style) const noexcept {
        FaceList list;
        for (std::size_t number = 0; number < style.font_family_count; ++number) {
            const FontFamily& family = std::span(style.font_families)[number];
            const std::size_t best = best_face(family, style);
            if (best == faces_.size()) {
                continue;
            }
            const auto face = static_cast<std::uint16_t>(best);
            const std::span<const std::uint16_t> used(list.faces.data(), list.count);
            if (std::ranges::find(used, face) == used.end()) {
                list.faces.at(list.count++) = face;
            }
        }
        if (list.count == 0 && !faces_.empty()) {
            list.faces[0] = 0;
            list.count = 1;
            list.uses_default = true;
        }
        return list;
    }

    // The face of `family` that matches the weight and the style of `style`
    // best, or faces_.size() when the family has no face. A generic family
    // has no face.
    [[nodiscard]] std::size_t best_face(const FontFamily& family,
                                        const Style& style) const noexcept {
        std::size_t best = faces_.size();
        if (is_generic_family(family)) {
            return best;
        }
        int best_style = 0;
        float best_weight = 0.0F;
        for (std::size_t index = 0; index < faces_.size(); ++index) {
            const FontFace& face = faces_[index];
            if (!same_family_name(face.family, family)) {
                continue;
            }
            const int rank = style_rank(style.font_style, face.style);
            const float weight = weight_rank(style.font_weight, face.min_weight, face.max_weight);
            // A later face with the same descriptors wins, as in a browser.
            if (best == faces_.size() || rank < best_style ||
                (rank == best_style && weight <= best_weight)) {
                best = index;
                best_style = rank;
                best_weight = weight;
            }
        }
        return best;
    }

    [[nodiscard]] FontBoxMetrics metrics_of(const FaceList& list, float size) const noexcept {
        if (list.count == 0) {
            return FontBoxMetrics{};
        }
        const FontMetrics& metrics = faces_[list.faces[0]].font->metrics();
        // With no valid average, Chrome takes the width of a zero, and no
        // widest character.
        const bool has_average = metrics.average_width > 0.0F;
        return FontBoxMetrics{
            .ascent = round_pixels(metrics.ascent * size),
            .descent = round_pixels(metrics.descent * size),
            .line_gap = round_pixels(metrics.line_gap * size),
            .character_width = has_average ? round_pixels(metrics.average_width * size)
                                           : metrics.zero_width * size,
            .max_character_width = has_average ? round_pixels(metrics.bounding_width * size) : 0.0F,
        };
    }

    // True for a node with a box in the flow: an absolute box is not on the
    // lines of its parent.
    [[nodiscard]] bool in_lines(NodeIndex index) const noexcept {
        return boxed_[index] != 0 && (dom_->nodes()[index].kind == NodeKind::text ||
                                      styles_[index].position != Positioning::absolute);
    }

    [[nodiscard]] bool is_inline_level(NodeIndex index) const noexcept {
        const Node& node = dom_->nodes()[index];
        if (node.kind == NodeKind::text) {
            return true;
        }
        const Display display = styles_[index].display;
        return display == Display::inline_level || is_atomic_inline(display);
    }

    // Makes a run for each group of inline-level children of a block
    // container.
    std::expected<void, Error> build_container(NodeIndex container) noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        NodeIndex child = nodes[container].first_child;
        while (child != no_node) {
            if (!in_lines(child) || !is_inline_level(child)) {
                child = nodes[child].next_sibling;
                continue;
            }
            const NodeIndex first = child;
            NodeIndex last = child;
            if (const std::expected<void, Error> started = start_run(container, first); !started) {
                return started;
            }
            // A child with no box or out of the flow does not end the group.
            while (child != no_node && (!in_lines(child) || is_inline_level(child))) {
                if (in_lines(child)) {
                    if (const std::expected<void, Error> walked = walk(child); !walked) {
                        return walked;
                    }
                    last = child;
                }
                child = nodes[child].next_sibling;
            }
            if (const std::expected<void, Error> ended = end_run(container, last); !ended) {
                return ended;
            }
        }
        return {};
    }

    // A text node in a flex or grid container is an item with one run of its own,
    // when it has text that does not collapse away.
    std::expected<void, Error> build_text_item(NodeIndex text) noexcept {
        const std::string_view content = dom_->nodes()[text].name_or_text;
        if (!keeps_spaces(styles_[text].white_space) &&
            !is_password_text(*dom_, dom_->nodes()[text]) &&
            std::ranges::all_of(content, is_collapsible_space)) {
            return {};
        }
        if (const std::expected<void, Error> started = start_run(text, text); !started) {
            return started;
        }
        if (const std::expected<void, Error> walked = add_text(text, text); !walked) {
            return walked;
        }
        return end_run(text, text);
    }

    std::expected<void, Error> start_run(NodeIndex container, NodeIndex first) noexcept {
        run_ = InlineRun{
            .container = container,
            .first_node = first,
            .last_node = first,
            .first_item = static_cast<std::uint32_t>(out_->items_.size()),
            .item_count = 0,
            .first_ellipsis_glyph = 0,
            .ellipsis_glyph_count = 0,
        };
        last_space_ = false;
        line_start_ = true;
        return {};
    }

    std::expected<void, Error> end_run(NodeIndex container, NodeIndex last) noexcept {
        run_.last_node = last;
        run_.item_count = static_cast<std::uint32_t>(out_->items_.size()) - run_.first_item;
        const Style& style = styles_[container];
        if (style.text_overflow == TextOverflow::ellipsis) {
            if (const std::expected<void, Error> shaped = shape_ellipsis(container); !shaped) {
                return shaped;
            }
        }
        if (const std::expected<void, Error> added = out_->runs_.push_back(run_); !added) {
            return added;
        }
        out_->run_starts_[run_.first_node] = static_cast<std::uint32_t>(out_->runs_.size() - 1);
        return {};
    }

    std::expected<void, Error> add_item(InlineItemKind kind, NodeIndex node,
                                        NodeIndex style_node) noexcept {
        return out_->items_.push_back(InlineItem{
            .kind = kind,
            .wraps = wraps(styles_[style_node].white_space),
            .node = node,
            .style_node = style_node,
            .first_glyph = static_cast<std::uint32_t>(out_->glyphs_.size()),
            .glyph_count = 0,
            .ascent = 0.0F,
            .descent = 0.0F,
        });
    }

    // Adds the items of an inline-level node and of its content.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    std::expected<void, Error> walk(NodeIndex index) noexcept {
        const Node& node = dom_->nodes()[index];
        if (node.kind == NodeKind::text) {
            return add_text(index, node.parent);
        }
        const Display display = styles_[index].display;
        const bool replaced = is_replaced(node);
        if (display != Display::inline_level || replaced) {
            if (!is_atomic_inline(display) && !replaced && !warned_block_) {
                warned_block_ = true;
                diagnostics_.report(Severity::warning, node.position,
                                    "a block inside an inline element is not supported yet: it "
                                    "is laid out as an inline-block");
            }
            // An atomic box ends a sequence of collapsible spaces.
            last_space_ = false;
            line_start_ = false;
            return add_item(InlineItemKind::atomic, index, index);
        }
        if (node.name_or_text == "br") {
            last_space_ = false;
            line_start_ = true;
            return add_item(InlineItemKind::line_break, index, index);
        }
        if (const std::expected<void, Error> opened = add_item(InlineItemKind::open, index, index);
            !opened) {
            return opened;
        }
        for (NodeIndex child = node.first_child; child != no_node;
             child = dom_->nodes()[child].next_sibling) {
            if (!in_lines(child)) {
                continue;
            }
            if (const std::expected<void, Error> walked = walk(child); !walked) {
                return walked;
            }
        }
        return add_item(InlineItemKind::close, index, index);
    }

    // Processes the white space of a text node (CSS Text 3, section 4.1.1)
    // and adds its text items, with a line break item for each newline that
    // white-space keeps.
    std::expected<void, Error> add_text(NodeIndex text, NodeIndex style_node) noexcept {
        if (is_password_text(*dom_, dom_->nodes()[text])) {
            return add_password(text, style_node);
        }
        const std::string_view content = dom_->nodes()[text].name_or_text;
        const WhiteSpace mode = styles_[style_node].white_space;
        text_.clear();
        for (const char letter : content) {
            if (letter == '\n' && keeps_newlines(mode)) {
                if (const std::expected<void, Error> broken = add_newline(text, style_node, mode);
                    !broken) {
                    return broken;
                }
                continue;
            }
            if (const std::expected<void, Error> added = add_character(letter, mode); !added) {
                return added;
            }
        }
        return flush_text(text, style_node);
    }

    // Adds a text item with one mask for each character of the password in
    // the text node `text`, also for white space. The password itself never
    // goes to a font, to the shape cache or into a message.
    std::expected<void, Error> add_password(NodeIndex text, NodeIndex style_node) noexcept {
        const std::string_view password = dom_->nodes()[text].name_or_text;
        if (password.empty()) {
            return {};
        }
        const std::string_view mask = password_mask(lists_[style_node]);
        text_.clear();
        for (std::size_t offset = 0; offset < password.size();
             offset += utf8_form_length(password, offset)) {
            if (const std::expected<void, Error> added =
                    text_.append(std::span<const char>(mask.data(), mask.size()));
                !added) {
                return added;
            }
        }
        last_space_ = false;
        line_start_ = false;
        const std::size_t first_glyph = out_->glyphs_.size();
        if (const std::expected<void, Error> flushed = flush_text(text, style_node); !flushed) {
            return flushed;
        }
        // The caret finds its glyph with an offset in the password.
        std::size_t offset = 0;
        std::size_t mask_offset = 0;
        for (InlineGlyph& glyph : out_->glyphs_.span().subspan(first_glyph)) {
            while (mask_offset < glyph.cluster) {
                mask_offset += mask.size();
                offset += utf8_form_length(password, offset);
            }
            glyph.cluster = static_cast<std::uint32_t>(offset);
        }
        return {};
    }

    // The mask of a password character: a bullet, as in Chrome, or an
    // asterisk when no face of the list has a bullet.
    [[nodiscard]] std::string_view password_mask(const FaceList& list) const noexcept {
        const std::span<const std::uint16_t> faces(list.faces.data(), list.count);
        const bool has_bullet = std::ranges::any_of(faces, [this](std::uint16_t face) noexcept {
            return faces_[face].font->glyph_of(bullet_character) != 0;
        });
        return has_bullet ? "\xE2\x80\xA2" : "*";
    }

    // Ends the current text item at a newline that white-space keeps.
    std::expected<void, Error> add_newline(NodeIndex text, NodeIndex style_node,
                                           WhiteSpace mode) noexcept {
        // pre-line removes the collapsible spaces before a newline.
        if (!keeps_spaces(mode) && !text_.empty() && text_[text_.size() - 1] == ' ') {
            text_.truncate(text_.size() - 1);
        }
        if (const std::expected<void, Error> flushed = flush_text(text, style_node); !flushed) {
            return flushed;
        }
        last_space_ = false;
        line_start_ = true;
        return add_item(InlineItemKind::line_break, text, style_node);
    }

    // Adds one byte of text to text_, or nothing for a space that collapses.
    std::expected<void, Error> add_character(char letter, WhiteSpace mode) noexcept {
        if (keeps_spaces(mode)) {
            last_space_ = false;
            line_start_ = false;
            return letter == '\r' ? std::expected<void, Error>() : text_.push_back(letter);
        }
        if (is_collapsible_space(letter)) {
            if (last_space_ || line_start_) {
                return {};
            }
            last_space_ = true;
            return text_.push_back(' ');
        }
        last_space_ = false;
        line_start_ = false;
        return text_.push_back(letter);
    }

    // Shapes the text in text_ as one text item, and clears text_.
    std::expected<void, Error> flush_text(NodeIndex text, NodeIndex style_node) noexcept {
        if (text_.empty()) {
            return {};
        }
        if (const std::expected<void, Error> added =
                add_item(InlineItemKind::text, text, style_node);
            !added) {
            return added;
        }
        const std::expected<void, Error> shaped = shape_item(text, style_node);
        text_.clear();
        return shaped;
    }

    // Sets the flags of each byte of text_: a soft wrap opportunity after it
    // (for the last byte of a character), and spaces.
    std::expected<void, Error> find_flags(bool may_wrap, bool collapses) noexcept {
        flags_.clear();
        if (const std::expected<void, Error> reserved = flags_.reserve(text_.size()); !reserved) {
            return reserved;
        }
        const std::string_view text(text_.data(), text_.size());
        char32_t previous = 0;
        for (std::size_t offset = 0; offset < text.size();) {
            const std::size_t length = utf8_form_length(text, offset);
            const char32_t character = decode_utf8(text, offset);
            const std::size_t next_offset = offset + length;
            const char32_t next = next_offset < text.size() ? decode_utf8(text, next_offset) : 0;
            std::uint8_t flags = 0;
            if (character == U' ') {
                flags = collapses ? glyph_space | glyph_collapsible : glyph_space;
            } else if (character == U'\t') {
                // Only white-space that keeps spaces keeps tabs.
                flags = glyph_space | glyph_tab;
            }
            // A small part of UAX #14: breaks after a space, a zero width
            // space, and a hyphen between letters that is not before a digit.
            const bool hyphen_break = (character == U'-' || character == hyphen) &&
                                      is_letter_or_digit(previous) && is_letter_or_digit(next) &&
                                      !is_digit(next);
            if (may_wrap && (character == U' ' || character == U'\t' ||
                             character == zero_width_space || hyphen_break)) {
                flags |= glyph_break_after;
            }
            for (std::size_t byte = 0; byte < length; ++byte) {
                // Only the last byte of a character has the break.
                constexpr std::uint32_t character_flags =
                    std::uint32_t{glyph_space} | glyph_collapsible | glyph_tab;
                flags_.push_back_within_capacity(
                    byte + 1 == length
                        ? flags
                        : static_cast<std::uint8_t>(std::uint32_t{flags} & character_flags));
            }
            previous = character;
            offset = next_offset;
        }
        return {};
    }

    // The face of `character` from the faces of a style: the first one that
    // has a glyph for it.
    [[nodiscard]] std::uint16_t face_of(char32_t character, const FaceList& list,
                                        std::uint16_t current) const noexcept {
        // White space stays in the font of the text around it.
        if (character == U' ' || character < U' ') {
            return current;
        }
        const std::span<const std::uint16_t> faces(list.faces.data(), list.count);
        for (const std::uint16_t face : faces) {
            if (faces_[face].font->glyph_of(character) != 0) {
                return face;
            }
        }
        // No font has the character: the first one shows its .notdef glyph.
        return list.faces[0];
    }

    void warn_once(bool& warned, SourcePosition position, std::string_view message) noexcept {
        if (!warned) {
            warned = true;
            diagnostics_.report(Severity::warning, position, message);
        }
    }

    // Shapes text_ as the glyphs of the last item, with the fonts of the
    // style of `style_node`.
    std::expected<void, Error> shape_item(NodeIndex text, NodeIndex style_node) noexcept {
        const FaceList& list = lists_[style_node];
        const Style& style = styles_[style_node];
        const SourcePosition position = dom_->nodes()[text].position;
        if (list.count == 0) {
            warn_once(warned_no_font_, position,
                      "the text has no font: add an @font-face rule for its font-family; the "
                      "text is not drawn");
            return {};
        }
        if (list.uses_default) {
            MessageBuilder message;
            message.append("no @font-face rule matches the font-family '");
            detail::write_font_families(message, style);
            message.append("': the text uses the font of the first @font-face rule");
            warn_once(warned_default_font_, position, message.view());
        }
        if (const std::expected<void, Error> flagged =
                find_flags(wraps(style.white_space), !keeps_spaces(style.white_space));
            !flagged) {
            return flagged;
        }
        const std::string_view content(text_.data(), text_.size());
        std::uint16_t current = list.faces[0];
        std::size_t start = 0;
        while (start < content.size()) {
            const std::uint16_t face = face_of(decode_utf8(content, start), list, current);
            std::size_t end = start + utf8_form_length(content, start);
            while (end < content.size() && face_of(decode_utf8(content, end), list, face) == face) {
                end += utf8_form_length(content, end);
            }
            if (const std::expected<void, Error> shaped =
                    shape_segment(content, start, end, face, style, out_->items_.size() - 1);
                !shaped) {
                return shaped;
            }
            current = face;
            start = end;
        }
        InlineItem& done = out_->items_[out_->items_.size() - 1];
        done.glyph_count = static_cast<std::uint32_t>(out_->glyphs_.size()) - done.first_glyph;
        return {};
    }

    // Shapes the bytes [start, end) of `content` with one face, and appends
    // the glyphs with their flags.
    std::expected<void, Error> shape_segment(std::string_view content, std::size_t start,
                                             std::size_t end, std::uint16_t face,
                                             const Style& style, std::size_t item_index) noexcept {
        shaped_.clear();
        const Font& font = *faces_[face].font;
        const bool spaced =
            style.letter_spacing.type == LengthType::pixels && style.letter_spacing.value != 0.0F;
        if (const std::expected<void, Error> shaped =
                cache_ != nullptr
                    ? cache_->shape(font, content, start, end - start, !spaced, shaped_)
                    : font.shape(content, start, end - start, !spaced, shaped_);
            !shaped) {
            return shaped;
        }
        const float size = style.font_size;
        const float spacing = spaced ? style.letter_spacing.value : 0.0F;
        if (const std::expected<void, Error> reserved = out_->glyphs_.reserve_more(shaped_.size());
            !reserved) {
            return reserved;
        }
        const std::span<const ShapedGlyph> glyphs = shaped_.span();
        for (std::size_t index = 0; index < glyphs.size(); ++index) {
            const ShapedGlyph& glyph = glyphs[index];
            const std::size_t cluster_end =
                index + 1 < glyphs.size() ? glyphs[index + 1].cluster : end;
            const bool last_of_cluster = cluster_end != glyph.cluster;
            std::uint8_t flags = 0;
            if (last_of_cluster && cluster_end > glyph.cluster) {
                flags = flags_[cluster_end - 1];
                // A cluster is a space only when all of its bytes are.
                for (std::size_t byte = glyph.cluster; byte < cluster_end; ++byte) {
                    if ((flags_[byte] & glyph_space) == 0) {
                        flags = static_cast<std::uint8_t>(
                            flags & ~std::uint32_t{glyph_space | glyph_collapsible});
                    }
                }
            }
            float advance = (glyph.advance * size) + (last_of_cluster ? spacing : 0.0F);
            if ((flags & glyph_tab) != 0) {
                advance = tab_interval();
            }
            out_->glyphs_.push_back_within_capacity(InlineGlyph{
                .glyph = glyph.glyph,
                .face = face,
                .flags = flags,
                .advance = advance,
                .x_offset = glyph.x_offset * size,
                .y_offset = glyph.y_offset * size,
                .size = size,
                .cluster = glyph.cluster,
            });
        }
        // Fonts from fallback can make a line taller with line-height:
        // normal.
        const FontMetrics& metrics = font.metrics();
        InlineItem& item = out_->items_[item_index];
        item.ascent = std::max(item.ascent, round_pixels(metrics.ascent * size));
        item.descent = std::max(item.descent, round_pixels(metrics.descent * size));
        return {};
    }

    // The distance between two tab stops: tab-size spaces of the first font
    // of the block of the run, each with the letter-spacing of the block
    // (CSS Text 3, section 4.2), as in Chrome.
    [[nodiscard]] float tab_interval() noexcept {
        const FaceList& list = lists_[run_.container];
        const Style& style = styles_[run_.container];
        if (list.count == 0) {
            return 0.0F;
        }
        Array<ShapedGlyph> space(allocator_, RKUI_MEMORY_TAG_TEXT);
        float advance = 0.0F;
        // Without memory for the space, a tab has no width.
        if (faces_[list.faces[0]].font->shape(" ", 0, 1, true, space) && !space.empty()) {
            advance = space[0].advance * style.font_size;
        }
        const float spacing =
            style.letter_spacing.type == LengthType::pixels ? style.letter_spacing.value : 0.0F;
        return tab_size_spaces * (advance + spacing);
    }

    // Shapes the ellipsis of a container with text-overflow: ellipsis: U+2026
    // from the first face of the container that has it, else "...".
    std::expected<void, Error> shape_ellipsis(NodeIndex container) noexcept {
        const FaceList& list = lists_[container];
        if (list.count == 0) {
            return {};
        }
        const std::span<const std::uint16_t> faces(list.faces.data(), list.count);
        std::uint16_t face = list.faces[0];
        std::string_view text = "...";
        for (const std::uint16_t candidate : faces) {
            if (faces_[candidate].font->glyph_of(ellipsis_character) != 0) {
                face = candidate;
                text = "\xE2\x80\xA6";
                break;
            }
        }
        const Style& style = styles_[container];
        shaped_.clear();
        if (const std::expected<void, Error> shaped =
                faces_[face].font->shape(text, 0, text.size(), true, shaped_);
            !shaped) {
            return shaped;
        }
        run_.first_ellipsis_glyph = static_cast<std::uint32_t>(out_->glyphs_.size());
        for (const ShapedGlyph& glyph : shaped_.span()) {
            if (const std::expected<void, Error> added = out_->glyphs_.push_back(InlineGlyph{
                    .glyph = glyph.glyph,
                    .face = face,
                    .flags = 0,
                    .advance = glyph.advance * style.font_size,
                    .x_offset = glyph.x_offset * style.font_size,
                    .y_offset = glyph.y_offset * style.font_size,
                    .size = style.font_size,
                    .cluster = glyph.cluster,
                });
                !added) {
                return added;
            }
        }
        run_.ellipsis_glyph_count =
            static_cast<std::uint32_t>(out_->glyphs_.size()) - run_.first_ellipsis_glyph;
        return {};
    }

    const Dom* dom_;
    std::span<const Style> styles_;
    std::span<const FontFace> faces_;
    HostAllocator allocator_;
    DiagnosticSink diagnostics_;
    InlineContent* out_;
    // The shapes of earlier builds, or null.
    ShapeCache* cache_;
    // The content of the same nodes and styles before a change of text, or
    // null, and for each node 1 when its text changed.
    const InlineContent* previous_;
    std::span<const std::uint8_t> changed_;
    // The next run of previous_ to copy or step over.
    std::size_t previous_run_ = 0;
    Array<FaceList> lists_;
    // With previous_: 1 for a container whose runs the build makes again.
    Array<std::uint8_t> dirty_;
    // 1 for a node with a box, as the layout gives it.
    Array<std::uint8_t> boxed_;
    // The text of the current text item after white space processing.
    Array<char> text_;
    Array<std::uint8_t> flags_;
    Array<ShapedGlyph> shaped_;
    InlineRun run_{};
    // The white space state of the current run: the last character was a
    // collapsible space, and the run is at the start of a line.
    bool last_space_ = false;
    bool line_start_ = true;
    bool warned_no_font_ = false;
    bool warned_default_font_ = false;
    bool warned_block_ = false;
};

NodeIndex run_container(const Dom& dom, std::span<const Style> styles, NodeIndex text) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    NodeIndex container = text;
    while (container != no_node) {
        const Display display = styles[container].display;
        const bool element = nodes[container].kind == NodeKind::element;
        if ((element && (display == Display::block || display == Display::inline_block)) ||
            (!element && display == Display::block)) {
            return container;
        }
        container = nodes[container].parent;
    }
    return no_node;
}

std::expected<InlineContent, Error>
InlineContent::build(const Dom& dom, std::span<const Style> styles, std::span<const FontFace> faces,
                     const HostAllocator& allocator, const DiagnosticSink& diagnostics,
                     ShapeCache* cache, const InlineContent* previous,
                     std::span<const std::uint8_t> changed) noexcept {
    InlineContent content(allocator);
    // A build that copies runs looks up only the changed text: it keeps the
    // generation of the cache, so that a later full build finds the rest.
    if (cache != nullptr && previous == nullptr) {
        cache->start();
    }
    if (const std::expected<void, Error> built =
            InlineBuilder(dom, styles, faces, allocator, diagnostics, content, cache, previous,
                          changed)
                .run();
        !built) {
        return std::unexpected(built.error());
    }
    return content;
}

} // namespace rakit::ui
