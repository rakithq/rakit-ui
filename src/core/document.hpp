#pragma once

#include "core/animation.hpp"
#include "core/animations.hpp"
#include "core/array.hpp"
#include "core/binding.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/dom_edits.hpp"
#include "core/error.hpp"
#include "core/font_face.hpp"
#include "core/form_controls.hpp"
#include "core/grid.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/keyframes.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/math.hpp"
#include "core/paint_order.hpp"
#include "core/shape_cache.hpp"
#include "core/style.hpp"
#include "core/transitions.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// The style sheets of a document, in cascade order. Destroys each sheet.
class StyleSheetList {
  public:
    explicit StyleSheetList(const HostAllocator& allocator) noexcept
        : allocator_(allocator), sheets_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}
    ~StyleSheetList() {
        for (const Entry& entry : sheets_.span()) {
            allocator_.destroy(entry.sheet, RKUI_MEMORY_TAG_DOCUMENT);
        }
    }
    StyleSheetList(const StyleSheetList&) = delete;
    StyleSheetList& operator=(const StyleSheetList&) = delete;
    StyleSheetList(StyleSheetList&& other) noexcept = default;
    StyleSheetList& operator=(StyleSheetList&&) = delete;

    // Gets room for one more sheet, so that add() cannot fail.
    std::expected<void, Error> reserve_one_more() noexcept { return sheets_.reserve_one_more(); }
    // Takes ownership of `sheet`. Call reserve_one_more() first.
    void add(StyleSheet* sheet) noexcept {
        sheets_.push_back_within_capacity(Entry{.sheet = sheet});
    }
    // Gives the sheets of this list to `other`, and the sheets of `other`
    // to this list. Both lists must have the same allocator.
    void swap(StyleSheetList& other) noexcept { std::swap(sheets_, other.sheets_); }

  private:
    // A struct, so that the array copies a plain object and not a pointer to
    // a pointer.
    struct Entry {
        StyleSheet* sheet;
    };

    HostAllocator allocator_;
    Array<Entry> sheets_;
};

// A loaded HTML document with its style sheets, and the style and the box of
// each node. The style, box and node of an element have the same index.
class Document {
  public:
    // Makes a document from a parsed tree and its style sheets. Reads the
    // style attributes, computes the style of each element for `viewport`
    // and reports its warnings. `sheets` has the diagnostic sink of each
    // sheet in `sheet_list`, and the user agent sheet, which must live as
    // long as the document. Gives Error::out_of_memory when the host has no
    // memory.
    // `faces` are the font faces that the document gets with
    // set_font_faces() after it is made.
    // `source` is the parsed tree. The document makes its bound tree with
    // the values of `host` (with no diagnostics: the first update gives
    // them), and the styles and boxes are for the bound tree.
    static std::expected<Document*, Error>
    create(Dom source, StyleSheetList sheet_list, std::span<const StyleSheetInput> sheets,
           std::span<const FontFace> faces, const Viewport& viewport,
           const HostAllocator& allocator, const DiagnosticSink& diagnostics,
           const BindingHost& host) noexcept;

    Document(Dom source, BindingPlan plan, BoundTree tree, StyleSheetList sheet_list,
             Array<StyleSheetInput> sheets, InlineStyles inline_styles, ComputedStyles computed,
             InlineContent inline_content, Array<GlyphPlace> places, Array<LayoutBox> boxes,
             Array<LayoutScratch> scratch, Array<std::uint8_t> states, Array<ControlState> controls,
             Array<NodeIndex> bound_of_source, OwnedLengthFormulas formulas,
             const HostAllocator& allocator) noexcept
        : source_(std::move(source)), plan_(std::move(plan)), tree_(std::move(tree)),
          sheet_list_(std::move(sheet_list)), sheets_(std::move(sheets)),
          formulas_(std::move(formulas)), inline_styles_(std::move(inline_styles)),
          computed_(std::move(computed)), inline_content_(std::move(inline_content)),
          places_(std::move(places)), boxes_(std::move(boxes)), scratch_(std::move(scratch)),
          states_(std::move(states)), styled_states_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          controls_(std::move(controls)), bound_of_source_(std::move(bound_of_source)),
          remap_(allocator, RKUI_MEMORY_TAG_DOCUMENT), path_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          edits_(allocator), font_faces_(allocator, RKUI_MEMORY_TAG_DOCUMENT), texts_(allocator),
          sheet_paths_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          sheet_path_views_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          node_images_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          replaced_(allocator, RKUI_MEMORY_TAG_DOCUMENT), transitions_(allocator),
          animations_(allocator), shown_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          styled_tree_(empty_tree(allocator)), relayout_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          paint_lines_(allocator, RKUI_MEMORY_TAG_DOCUMENT), grids_(allocator),
          shape_cache_(allocator), allocator_(allocator) {
        // The styles of a new document are from these states. Without
        // memory, the first restyle computes all styles.
        if (!styled_states_.append(states_.span())) {
            styled_states_.clear();
        }
    }

    // The bound tree: the tree that the document shows.
    [[nodiscard]] const Dom& dom() const noexcept { return tree_.dom; }
    [[nodiscard]] const BindingPlan& plan() const noexcept { return plan_; }
    // The parsed tree. The texts in the expressions point into it.
    [[nodiscard]] const Dom& source() const noexcept { return source_; }
    // The scopes of the bound tree, for the expressions of a node.
    [[nodiscard]] const BoundTree& tree() const noexcept { return tree_; }
    // The call of a node of the bound tree for `event`, or null.
    [[nodiscard]] const BindingPlan::HandlerCall* find_call(NodeIndex node,
                                                            HandlerEvent event) const noexcept {
        return plan_.find_call(tree_.source[node], event);
    }
    // True when data-for made the node or a parent of it.
    [[nodiscard]] bool is_copy(NodeIndex node) const noexcept { return tree_.copy[node] != 0; }
    [[nodiscard]] NodeIndex source_of(NodeIndex node) const noexcept { return tree_.source[node]; }
    // The node of the bound tree for a source node that is not in a data-for
    // copy, or no_node when the bound tree does not have it.
    [[nodiscard]] NodeIndex bound_of_source(NodeIndex source) const noexcept {
        return source < bound_of_source_.size() ? bound_of_source_[source] : no_node;
    }
    // Changes each time the bound tree gets other nodes.
    [[nodiscard]] std::uint32_t structure_generation() const noexcept {
        return structure_generation_;
    }
    // The version of the models that the last bind used.
    [[nodiscard]] std::uint64_t bound_version() const noexcept { return bound_version_; }
    // True when the bindings must run at the next update: they never ran
    // with diagnostics, or an expression calls a host function.
    [[nodiscard]] bool needs_bind(std::uint64_t version) const noexcept {
        return edits_changed_ || language_changed_ ||
               (plan_.has_bindings() &&
                (!bound_once_ || version != bound_version_ || plan_.has_calls()));
    }

    // The changes of native code to the source tree. Call edits_changed()
    // after a change, so that the next update binds the document again.
    [[nodiscard]] DomEdits& edits() noexcept { return edits_; }
    void edits_changed() noexcept { edits_changed_ = true; }
    // Tells the document that the language of data-l10n changed, so that
    // the next update binds it again. A document with no data-l10n in its
    // file can get one from rkui_element_set_attribute, so each document
    // binds again.
    void language_changed() noexcept { language_changed_ = true; }
    // True when a text edit of a parent of the source node `node` removed
    // it for good.
    [[nodiscard]] bool removed_by_text(NodeIndex node) const noexcept {
        for (NodeIndex up = source_.nodes()[node].parent; up != no_node;
             up = source_.nodes()[up].parent) {
            if (DomEdits::find_text(edits_.of(up)) != nullptr) {
                return true;
            }
        }
        return false;
    }

    // What a bind changed.
    enum class BindChange : std::uint8_t {
        none,
        // Only text: the nodes and the attributes are the same.
        text,
        // Attributes, and maybe text: the nodes are the same.
        content,
        // Nodes: remap() gives the new node of an old node.
        nodes,
    };

    // Makes the bound tree again with the values of `host`, reports the
    // errors of the bindings, and computes the styles of a new tree for
    // `viewport` at the same time. On failure, the document keeps its old
    // tree, and the next bind tries again.
    std::expected<BindChange, Error> bind(const BindingHost& host, std::uint64_t version,
                                          const Viewport& viewport,
                                          const DiagnosticSink& diagnostics) noexcept;
    // After bind() gave BindChange::nodes: the node of the new tree for a
    // node of the old tree, or no_node.
    [[nodiscard]] NodeIndex remap(NodeIndex old_node) const noexcept {
        return old_node < remap_.size() ? remap_[old_node] : no_node;
    }
    // The images of a node: for each one, the index of the image in the
    // image list of the context plus 1, or 0 for none.
    struct NodeImages {
        std::uint32_t background = 0;
        // The image of an img element.
        std::uint32_t content = 0;
        // The image of -rk-nine-slice.
        std::uint32_t frame = 0;
    };
    // Keeps the paths of the linked style sheets, in their order. `views`
    // point into `paths`.
    void set_sheet_paths(Array<char> paths, Array<std::string_view> views) noexcept {
        sheet_paths_ = std::move(paths);
        sheet_path_views_ = std::move(views);
    }
    // The paths of the linked style sheets, in their order.
    [[nodiscard]] std::span<const std::string_view> sheet_paths() const noexcept {
        return sheet_path_views_.span();
    }
    // The path of the file of a style sheet input (Candidate::source): the
    // linked sheet, or the HTML file for the style attribute. Empty for the
    // built-in sheet.
    [[nodiscard]] std::string_view source_path(std::uint32_t source) const noexcept {
        if (source == 0) {
            return {};
        }
        return source <= sheet_path_views_.size() ? sheet_path_views_[source - 1] : path();
    }
    // Makes one NodeImages and one ReplacedSize for each node, all empty.
    // Gives Error::out_of_memory when the host has no memory.
    std::expected<void, Error> clear_images() noexcept;
    [[nodiscard]] std::span<NodeImages> node_images() noexcept { return node_images_.span(); }
    [[nodiscard]] std::span<const NodeImages> node_images() const noexcept {
        return node_images_.span();
    }
    // The natural size of each img element with an image, for the layout.
    [[nodiscard]] std::span<ReplacedSize> replaced_sizes() noexcept { return replaced_.span(); }
    // Marks the layout as out of date, for a change of an image.
    void invalidate_layout() noexcept { needs_layout_ = true; }
    // Scrolls the content of `node` at the next layout, which keeps the
    // offset in the scroll size.
    void scroll_to(NodeIndex node, float x_offset, float y_offset) noexcept {
        ScrollArea& scroll = boxes_[node].scroll;
        scroll.target_x = x_offset;
        scroll.target_y = y_offset;
        scroll.has_target = true;
        needs_layout_ = true;
    }

    // The path of the HTML file, as the host gave it to the load.
    [[nodiscard]] std::string_view path() const noexcept { return {path_.data(), path_.size()}; }
    // Keeps a copy of the path of the HTML file. Gives Error::out_of_memory
    // when the host has no memory.
    std::expected<void, Error> set_path(std::string_view path) noexcept;
    // The font faces of the @font-face rules of the style sheets, in cascade
    // order.
    [[nodiscard]] std::span<const FontFace> font_faces() const noexcept {
        return font_faces_.span();
    }
    void set_font_faces(Array<FontFace> faces) noexcept { font_faces_ = std::move(faces); }
    // The computed styles with no transitions (the after-change styles),
    // and their custom properties.
    [[nodiscard]] const ComputedStyles& computed() const noexcept { return computed_; }
    // The styles that the document shows: the computed styles with the
    // values of the running transitions.
    [[nodiscard]] std::span<const Style> styles() const noexcept {
        return shown_.empty() ? computed_.styles() : shown_.span();
    }
    [[nodiscard]] std::span<const LayoutBox> boxes() const noexcept { return boxes_.span(); }
    [[nodiscard]] const InlineContent& inline_content() const noexcept { return inline_content_; }
    // The place of each glyph of the inline content after the last layout.
    [[nodiscard]] std::span<const GlyphPlace> glyph_places() const noexcept {
        return places_.span();
    }
    // True when the node is an element with a box in a flex or grid
    // container.
    [[nodiscard]] bool is_item(NodeIndex node) const noexcept {
        const NodeIndex parent = tree_.dom.nodes()[node].parent;
        return parent != no_node && is_item_container(styles()[parent].display) &&
               styles()[node].display != Display::none;
    }

    // The state of a form control of the bound tree.
    [[nodiscard]] ControlState& control(NodeIndex node) noexcept { return controls_[node]; }

    // The state bits of each node of the bound tree, for the pseudo-classes.
    [[nodiscard]] std::span<const std::uint8_t> states() const noexcept { return states_.span(); }

    // True when the styles changed after the last layout.
    [[nodiscard]] bool needs_layout() const noexcept { return needs_layout_; }
    // True when the state of an element changed after the last restyle.
    [[nodiscard]] bool needs_restyle() const noexcept { return needs_restyle_; }

    // The element under a point in viewport coordinates, from the
    // boxes and styles of the last update: the last element in paint order
    // (PaintWalk) whose border box holds the point after the element's
    // transform and the transforms of its parents, because it is drawn last,
    // that is in the clips around it and that does not have pointer-events:
    // none. In the viewport but outside all boxes, it is the html element, as
    // in a browser. Gives no_node when no element is there. `layers` and
    // `points` are the work space of the walk, with one item for each node.
    // Finds the HitPoint of each node for a point, for hit_test().
    void find_hit_points(float x_position, float y_position,
                         std::span<HitPoint> points) const noexcept;
    [[nodiscard]] NodeIndex hit_test(float x_position, float y_position, const Viewport& viewport,
                                     std::span<PaintLayer> layers,
                                     std::span<HitPoint> points) const noexcept;
    // A point in viewport coordinates in the space of the border box of
    // `node` before its transform and the transforms of its parents, as the
    // last update draws them. A transform with no inverse, such as
    // scale(0), puts no point of the viewport in the box.
    [[nodiscard]] std::expected<Point, NoInverse> local_point(NodeIndex node, float x_position,
                                                              float y_position) const noexcept;

    // Gives :hover to `node` and its parents, and takes it from all other
    // elements. no_node takes it from all elements. Gives true when an
    // element changed: then the document needs a restyle.
    bool set_hover(NodeIndex node) noexcept;
    // Gives :active to `node` and its parents, as set_hover() gives :hover.
    bool set_active(NodeIndex node) noexcept;
    // Gives :focus to `node` only, and :focus-within to `node` and its
    // parents, and takes them from the element before. no_node takes them
    // away. Gives true when an element changed.
    bool set_focus(NodeIndex node) noexcept;
    // Says if the element with the focus matches :focus-visible: true after
    // input from keys. A text input always matches it.
    void set_focus_visible(bool visible) noexcept;
    // Gives :active to `node` only, for a press of the accept key, as a
    // browser does for Space. It stays with the :active of the pointer.
    bool set_key_active(NodeIndex node) noexcept;
    // Checks a checkbox that is not checked, and takes the check from one
    // that is. Its checked attribute does not give its check any more.
    void toggle_checked(NodeIndex node) noexcept;
    // Gives or takes :checked of a checkbox with data-value until the next
    // update, which gives it from the host value.
    void set_checked(NodeIndex node, bool checked) noexcept;
    // The value of a range now.
    [[nodiscard]] double range_value(NodeIndex node) const noexcept;
    // Sets the value of a range that the player changed. A range with
    // data-value shows it until the next update.
    void set_range_value(NodeIndex node, double value, bool bound) noexcept;
    // Ends the changes of the controls with data-value at an update: they
    // show the host values again. Gives true when a control changed.
    bool end_pending() noexcept;
    // The text of a text input now, and the byte offset of its caret.
    [[nodiscard]] std::string_view input_text(NodeIndex node) const noexcept;
    [[nodiscard]] std::uint32_t input_caret(NodeIndex node) const noexcept;
    // Sets the text and the caret of a text input that the player changed.
    // A text input with data-value (`bound`) shows it until the next update.
    // Gives Error::out_of_memory when the host has no memory.
    std::expected<void, Error> set_input_text(NodeIndex node, std::string_view text,
                                              std::uint32_t caret, bool bound) noexcept;
    // Keeps the hash of a text that the player wrote to the host value of a
    // text input, so that the next bind does not take it as a host change.
    void set_written_text(NodeIndex node, std::string_view text) noexcept {
        controls_[node].host_text = text_hash(text);
    }
    // Moves the caret of a text input to a byte offset in its text.
    void set_input_caret(NodeIndex node, std::uint32_t caret) noexcept;
    // The x of the caret of a text input, from the glyph places of the last
    // layout.
    [[nodiscard]] float caret_x(NodeIndex node) const noexcept;

    // Uses new style sheets: computes the styles of the tree with `sheets`
    // (the user agent sheet first, then the sheets of `list`) and the fonts
    // of `faces`, and reports the warnings of the cascade to the sink of
    // each sheet. Properties with a transition animate to their new values.
    // On success, `list` and `faces` get the old sheets and faces, for the
    // caller to release. On failure, the document keeps its old styles, and
    // `list` and `faces` stay.
    std::expected<void, Error> replace_style_sheets(StyleSheetList& list,
                                                    std::span<const StyleSheetInput> sheets,
                                                    Array<FontFace>& faces,
                                                    const Viewport& viewport) noexcept;

    // Computes the styles again, with no diagnostics: the load gave them.
    // With `all`, computes all styles (for a new viewport). Else computes
    // only the styles that the changed states of elements change, or all
    // when it cannot know them. Gives Error::out_of_memory, and keeps the
    // old styles, when the host has no memory.
    std::expected<void, Error> restyle(const Viewport& viewport, bool all = false) noexcept;

    // Computes the box of each element. Only a document with a grid can need
    // memory; on failure, the next update tries again.
    std::expected<void, Error> layout(const Viewport& viewport) noexcept;

    // Moves the time of the transitions and animations forward by `seconds`, and
    // computes the shown styles again. Gives true when the shown styles
    // changed. Gives Error::out_of_memory when the host has no memory.
    std::expected<bool, Error> advance(double seconds, const Viewport& viewport) noexcept;
    // The transitions that came to their end since the last call of
    // clear_ended_transitions().
    [[nodiscard]] std::span<const EndedTransition> ended_transitions() const noexcept {
        return transitions_.ended();
    }
    void clear_ended_transitions() noexcept { transitions_.clear_ended(); }
    // The animations that came to their end since the last call of
    // clear_ended_animations().
    [[nodiscard]] std::span<const EndedAnimation> ended_animations() const noexcept {
        return animations_.ended();
    }
    [[nodiscard]] std::string_view ended_name(const EndedAnimation& ended) const noexcept {
        return animations_.ended_name(ended);
    }
    void clear_ended_animations() noexcept { animations_.clear_ended(); }
    // Computes the shown styles again when the last try had no memory.
    // Gives Error::out_of_memory when the host still has none.
    std::expected<void, Error> show_transitions(const Viewport& viewport) noexcept {
        if (!needs_shown_) {
            return {};
        }
        paint_full_ = true;
        return refresh_shown(viewport);
    }

    // What changed for the paint after clear_paint_change(): when
    // paint_full() is false, only the lines of paint_lines() moved, after a
    // change of only text, and the rest of the last draw list stays true.
    // The context also knows the changes from outside (input, scroll, the
    // viewport): this tells only the changes in the document.
    [[nodiscard]] bool paint_full() const noexcept { return paint_full_; }
    [[nodiscard]] std::span<const NodeIndex> paint_lines() const noexcept {
        return paint_lines_.span();
    }
    void clear_paint_change() noexcept {
        paint_full_ = false;
        paint_lines_.clear();
    }

  private:
    // The computed styles, the inline content and the glyph places of a
    // tree.
    struct Presentation {
        ComputedStyles computed;
        InlineContent content;
        Array<GlyphPlace> places;
    };
    [[nodiscard]] std::expected<Presentation, Error>
    present(const Dom& dom, const InlineStyles& inline_styles, std::span<const std::uint8_t> states,
            const Viewport& viewport, std::span<const StyleOverride> overrides = {}) const noexcept;
    // Uses a presentation: the document needs a layout. The shown styles
    // get the values of the running transitions.
    void take(Presentation presentation, const Viewport& viewport) noexcept;
    // Starts and stops the transitions and animations for new computed styles `after` of
    // `dom`, before the document takes them. `remap` gives the new node of
    // each old node; it is empty when the nodes stay. `boxes` are the boxes
    // of the new nodes from the last layout.
    std::expected<void, Error> change_motion_from_shown(const ComputedStyles& after, const Dom& dom,
                                                        std::span<const NodeIndex> remap,
                                                        std::span<const LayoutBox> boxes) noexcept;
    // The part of change_motion_from_shown() after the styles are known. `before`
    // are the styles from before the change (see styles_before_change()), and
    // `nodes` is as in Transitions::StyleChange.
    std::expected<void, Error> change_motion(std::span<const Style> before,
                                             const ComputedStyles& after, const Dom& dom,
                                             std::span<const NodeIndex> remap,
                                             std::span<const LayoutBox> boxes,
                                             std::span<const NodeIndex> nodes) noexcept;
    // Makes `copy` the shown styles without the values of the animations when
    // there are such values: a transition starts from a value with no
    // animation. Gives the styles to compare with new ones.
    std::expected<std::span<const Style>, Error>
    styles_before_change(Array<Style>& copy) const noexcept;
    // The presentation with the values of the transitions and animations
    // now, for values that other values depend on.
    std::expected<Presentation, Error> present_motion(const Viewport& viewport) noexcept;
    // True when a transition or an animation changes a property for which
    // `test` is true.
    [[nodiscard]] bool any_motion(bool (*test)(Property) noexcept) const noexcept;
    // Computes the shown styles from the computed styles and the running
    // transitions. On failure, the document shows the computed styles until
    // the next advance() tries again.
    std::expected<void, Error> refresh_shown(const Viewport& viewport) noexcept;
    // Makes the inline content and the glyph places again from `styles`.
    std::expected<void, Error> rebuild_content(std::span<const Style> styles) noexcept;
    // Computes again only the styles of the elements whose states changed
    // after the last cascade and that a selector tests, and of their
    // children. Gives false when it cannot, so that the caller computes all
    // styles again.
    std::expected<bool, Error> restyle_changed(const Viewport& viewport) noexcept;
    // Notes the states of the last cascade, for restyle_changed().
    void note_styled_states() noexcept;
    // The styles of the nodes that restyle_changed() computes again, from
    // before it: the shown ones for the transitions, and the computed ones to
    // put back after a failure, so that the next update starts the
    // transitions.
    struct StyleBackup {
        Array<Style> shown;
        Array<Style> computed;
        Array<NodeIndex> nodes;
    };
    // Marks the roots of restyle_changed(): the nodes whose changed states a
    // selector tests, with their later siblings when it tests the state for
    // them, and in `again` these and their children. Gives the
    // number of nodes in `again`. The arrays have room for all nodes.
    std::size_t mark_restyle(Array<std::uint8_t>& roots, Array<std::uint8_t>& again) const noexcept;
    std::expected<StyleBackup, Error> back_up_styles(std::span<const Style> shown,
                                                     std::span<const std::uint8_t> again,
                                                     std::size_t count) const noexcept;
    // Puts the styles of the backup back, and `keyframes` when it is not null.
    void put_back(const StyleBackup& backup, KeyframeSet* keyframes) noexcept;
    // Points the transition and animation lists of `styles` at the tokens of
    // the computed styles, which can move them.
    static void point_lists(std::span<Style> styles, std::span<const Style> computed) noexcept;
    // Computes the shown styles again when a layout changed the size of a box
    // that an animation used.
    std::expected<void, Error> follow_boxes(const Viewport& viewport) noexcept;
    // Ends a restyle: notes the states and shows the new styles.
    void finish_restyle(const Viewport& viewport) noexcept;
    // Frees the formulas that no style and no transition uses, when there can
    // be many of them. Call it only when no other styles use the table.
    void sweep_formulas() noexcept;
    // Makes the shown styles again after a change of the styles or the
    // text.
    void show_after_change(const Viewport& viewport) noexcept;

    // The arrays of a new bound tree with other nodes, and the pointer and
    // focus states on its nodes. With `same_nodes`, the arrays of the
    // document stay, and the change is empty.
    struct NodeChange {
        Array<NodeIndex> remap;
        Array<std::uint8_t> states;
        Array<ControlState> controls;
        Array<LayoutBox> boxes;
        Array<LayoutScratch> scratch;
        NodeIndex hover;
        NodeIndex active;
        NodeIndex focus;
        NodeIndex key_active;
    };
    [[nodiscard]] std::expected<NodeChange, Error>
    change_nodes(const BoundTree& tree, std::span<const NodeIndex> bound_of_source,
                 bool same_nodes) const noexcept;

    // Sets change_base of each text input that shows a new text of the host.
    void follow_host_texts() noexcept;
    // Moves the text of the focused text input left so that its caret
    // shows, after a layout. The other text inputs show the start.
    void scroll_inputs() noexcept;
    // Points the text node of each text input of `dom` at its text now: the
    // text of its entry in texts_, else its value attribute. `remap` maps
    // the nodes of the entries (nodes of tree_) to the nodes of `dom`.
    template <class Remap> void show_input_texts(Dom& dom, Remap remap) const noexcept;

    // Sets or clears the bit `state` of `node` and its parents. no_node does
    // nothing.
    void set_state(NodeIndex node, std::uint8_t state, bool set) noexcept;
    // Sets or clears the bit `state` of `node` only. no_node does nothing.
    void set_own_state(NodeIndex node, std::uint8_t state, bool set) noexcept;
    // Sets the :active bits of the pointer and of the accept key again,
    // after one of them was cleared.
    void restore_active() noexcept;
    // Moves the bit `state` from `current` and its parents to `node` and its
    // parents, and sets `current` to `node`. Gives true when it changed.
    bool move_state(NodeIndex& current, NodeIndex node, std::uint8_t state) noexcept;

    // A bound tree with no nodes.
    static BoundTree empty_tree(const HostAllocator& allocator) noexcept {
        return BoundTree{
            .dom = Dom(Array<Node>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
                       Array<Attribute>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
                       Array<char>(allocator, RKUI_MEMORY_TAG_DOCUMENT)),
            .source = Array<NodeIndex>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
            .scope = Array<std::uint32_t>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
            .copy = Array<std::uint8_t>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
            .scopes = Array<BindingScope>(allocator, RKUI_MEMORY_TAG_DOCUMENT),
        };
    }

    // A bind that changed only the text of text nodes: the styles stay, and
    // only the inline content is made again.
    std::expected<void, Error> bind_text(BoundTree tree, const Viewport& viewport) noexcept;
    // Notes the containers of the changed text for a layout of only their
    // lines, and gives the glyphs of the other runs of `content` their
    // places of the last layout. Gives false when the runs do not match.
    bool note_relayout(const Dom& dom, std::span<const std::uint8_t> changed,
                       const InlineContent& content, std::span<GlyphPlace> places) noexcept;
    // Adds the containers of the changed text nodes to relayout_, and marks
    // them in `dirty` (one byte for each node). Gives false when a text has
    // no such container.
    bool note_relayout_containers(const Dom& dom, std::span<const std::uint8_t> changed,
                                  Array<std::uint8_t>& dirty) noexcept;
    void copy_run_places(const InlineContent& old_content, const InlineRun& old_run,
                         const InlineContent& content, const InlineRun& run,
                         std::span<GlyphPlace> places) const noexcept;

    // The parsed tree. The plan and the bound tree point into it.
    Dom source_;
    BindingPlan plan_;
    BoundTree tree_;
    // The computed styles refer to the text of the sheets and of the DOM, so
    // these stay as long as the document.
    StyleSheetList sheet_list_;
    // The sheets for the cascade, with sinks that drop all diagnostics.
    Array<StyleSheetInput> sheets_;
    // The formulas of the lengths of the computed styles, the shown styles
    // and the transitions.
    OwnedLengthFormulas formulas_;
    InlineStyles inline_styles_;
    ComputedStyles computed_;
    InlineContent inline_content_;
    Array<GlyphPlace> places_;
    Array<LayoutBox> boxes_;
    Array<LayoutScratch> scratch_;
    // The state bits of each node, for the pseudo-classes.
    Array<std::uint8_t> states_;
    // The state bits of the last cascade, or empty when it is not known.
    Array<std::uint8_t> styled_states_;
    // The viewport of the last cascade.
    Viewport styled_viewport_;
    // The state of each node that is a form control.
    Array<ControlState> controls_;
    Array<NodeIndex> bound_of_source_;
    // For each node of the tree before the last bind: its node now.
    Array<NodeIndex> remap_;
    std::uint32_t structure_generation_ = 0;
    std::uint64_t bound_version_ = 0;
    bool bound_once_ = false;
    Array<char> path_;
    DomEdits edits_;
    // The edits changed after the last bind.
    bool edits_changed_ = false;
    // rkui_set_language came after the last bind.
    bool language_changed_ = false;
    Array<FontFace> font_faces_;
    // The texts that the player gave the text inputs.
    ControlTexts texts_;
    Array<char> sheet_paths_;
    Array<std::string_view> sheet_path_views_;
    Array<NodeImages> node_images_;
    Array<ReplacedSize> replaced_;
    Transitions transitions_;
    Animations animations_;
    // The computed styles with the values of the running transitions and
    // animations, or empty when there are none.
    Array<Style> shown_;
    // True when the inline content came from shown styles with transition
    // values of text properties, such as font-size.
    bool content_from_shown_ = false;
    // True when the last shown styles had a transition of a property that
    // changes the layout.
    bool layout_animated_ = false;
    // True when the shown styles are not up to date after a failure.
    bool needs_shown_ = false;
    // The bound tree that the style attributes (inline_styles_) and so the
    // computed styles point into, after binds that changed only text: their
    // trees have the same attributes, so the styles stay the same. Empty
    // when they point into tree_.
    BoundTree styled_tree_;
    // The containers whose lines the next layout makes again, or empty for a
    // full layout.
    Array<NodeIndex> relayout_;
    // See paint_full().
    Array<NodeIndex> paint_lines_;
    bool paint_full_ = true;
    // The places of the items in the grids of the last layout.
    GridPlan grids_;
    // The shaped text of the last builds of the inline content. A cache only:
    // present() and the other const steps can fill it.
    mutable ShapeCache shape_cache_;
    HostAllocator allocator_;
    bool needs_layout_ = true;
    bool needs_restyle_ = false;
    // See set_focus_visible().
    bool focus_visible_ = false;
    // The element with :hover that the pointer is over, or no_node.
    NodeIndex hover_node_ = no_node;
    // The element with :active that a press started on, or no_node.
    NodeIndex active_node_ = no_node;
    // The element with :focus, or no_node.
    NodeIndex focus_node_ = no_node;
    // The element with :active from the accept key, or no_node.
    NodeIndex key_active_node_ = no_node;
};

} // namespace rakit::ui
