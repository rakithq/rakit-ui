// Benchmarks of the C API for the performance targets of milestone 1:
//
// - update_changed: an update of a 1,000-element screen in which one bound
//   value changed (target: less than 0.5 ms),
// - update_unchanged: an update of the same screen with no change (target:
//   close to 0 ms and no allocation),
// - layout_flex and layout_grid: an update of that screen in which the width of
//   the inventory changed, so that all boxes get their layout again: with flex
//   layout, and with CSS grids for the slots and in each slot,
// - layout_unchanged: an update of the screen with grids with no change,
// - parse: the load of a 50 KB HTML and CSS screen (target: less than 5 ms),
//
// and of the slow spots that the comparison benchmark found:
//
// - list_load and list_change: a data-for list of 2,000 rows,
// - list_hover: a hover change in that list.
//
// Each benchmark prints one JSON line: the times of its samples, the
// allocations of the library in all timed samples, and the peak of the
// memory that the library holds. The host has no GPU: its texture interface
// makes handles only.
//
//     rakit_ui_benchmarks [--filter TEXT] [--repeat N] [--fonts DIR]

#include "bench_commit.hpp"

#include <rakit_ui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace {

// --- Host -----------------------------------------------------------------

class Allocator {
  public:
    rkui_allocator interface() noexcept { return rkui_allocator{this, allocate, deallocate}; }
    [[nodiscard]] std::size_t allocations() const noexcept { return allocations_; }
    [[nodiscard]] std::size_t peak_bytes() const noexcept { return peak_bytes_; }

  private:
    static void* allocate(void* user_data, std::size_t size, std::size_t alignment,
                          rkui_memory_tag /*tag*/) noexcept {
        auto* self = static_cast<Allocator*>(user_data);
        ++self->allocations_;
        self->live_bytes_ += size;
        self->peak_bytes_ = std::max(self->peak_bytes_, self->live_bytes_);
        const std::size_t align = std::max(alignment, sizeof(void*));
#if defined(_WIN32)
        return _aligned_malloc(size, align);
#else
        void* memory = nullptr;
        return posix_memalign(&memory, align, size) == 0 ? memory : nullptr;
#endif
    }

    static void deallocate(void* user_data, void* memory, std::size_t size,
                           std::size_t /*alignment*/, rkui_memory_tag /*tag*/) noexcept {
        static_cast<Allocator*>(user_data)->live_bytes_ -= size;
#if defined(_WIN32)
        _aligned_free(memory);
#else
        std::free(memory);
#endif
    }

    std::size_t allocations_ = 0;
    std::size_t live_bytes_ = 0;
    std::size_t peak_bytes_ = 0;
};

class Files {
  public:
    void add(std::string path, std::string bytes) { files_[std::move(path)] = std::move(bytes); }
    rkui_file_interface interface() noexcept { return rkui_file_interface{this, load, release}; }

  private:
    static rkui_result load(void* user_data, const char* path, std::size_t path_length,
                            const void** out_data, std::size_t* out_size) noexcept {
        const auto* self = static_cast<Files*>(user_data);
        const auto found = self->files_.find(std::string(path, path_length));
        if (found == self->files_.end()) {
            return RKUI_ERROR_FILE_READ;
        }
        *out_data = found->second.data();
        *out_size = found->second.size();
        return RKUI_OK;
    }

    static void release(void* /*user_data*/, const void* /*data*/, std::size_t /*size*/) noexcept {}

    std::map<std::string, std::string, std::less<>> files_;
};

rkui_result create_texture(void* user_data, std::uint32_t /*width*/, std::uint32_t /*height*/,
                           rkui_texture_format /*format*/, std::uint64_t* out_texture) noexcept {
    *out_texture = ++*static_cast<std::uint64_t*>(user_data);
    return RKUI_OK;
}

void update_texture(void* /*user_data*/, std::uint64_t /*texture*/, std::uint32_t /*x*/,
                    std::uint32_t /*y*/, std::uint32_t /*width*/, std::uint32_t /*height*/,
                    const void* /*data*/, std::size_t /*row_pitch*/) noexcept {}

void destroy_texture(void* /*user_data*/, std::uint64_t /*texture*/) noexcept {}

double now_ms() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

// A context with a 1280 x 720 viewport.
class Host {
  public:
    explicit Host(const Files& files) : files_(files) {
        rkui_context_desc desc{};
        desc.struct_size = sizeof desc;
        desc.version = RKUI_VERSION;
        desc.allocator = allocator_.interface();
        desc.files = files_.interface();
        desc.textures =
            rkui_texture_interface{&textures_, create_texture, update_texture, destroy_texture};
        if (rkui_context_create(&desc, &context_) != RKUI_OK) {
            std::fputs("cannot make a context\n", stderr);
            std::exit(1);
        }
        rkui_viewport viewport{};
        viewport.struct_size = sizeof viewport;
        viewport.width = 1280.0F;
        viewport.height = 720.0F;
        viewport.pixel_ratio = 1.0F;
        check(rkui_set_viewport(context_, &viewport), "viewport");
    }

    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    Host(Host&&) = delete;
    Host& operator=(Host&&) = delete;
    ~Host() { rkui_context_destroy(context_); }

    static void check(rkui_result result, const char* what) {
        if (result != RKUI_OK) {
            std::fprintf(stderr, "%s failed: %d\n", what, static_cast<int>(result));
            std::exit(1);
        }
    }

    void load(const std::string& path) {
        rkui_document document = 0;
        check(rkui_document_load(context_, path.c_str(), path.size(), &document), "load");
    }

    // An update and a render, as a host does each frame.
    void frame(float seconds = 1.0F / 60.0F) {
        rkui_draw_list draw_list{};
        draw_list.struct_size = sizeof draw_list;
        check(rkui_update(context_, seconds), "update");
        check(rkui_render(context_, &draw_list), "render");
    }

    [[nodiscard]] rkui_context* context() const noexcept { return context_; }
    [[nodiscard]] const Allocator& allocator() const noexcept { return allocator_; }

  private:
    Allocator allocator_;
    Files files_;
    std::uint64_t textures_ = 0;
    rkui_context* context_ = nullptr;
};

// --- Screens --------------------------------------------------------------

std::string read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "cannot read %s\n", path.c_str());
        std::exit(1);
    }
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const char* const font_css =
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf); }\n"
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Bold.ttf); font-weight: bold; "
    "}\n"
    "body { margin: 0; font-family: \"Noto Sans\"; font-size: 16px; line-height: 1.4; color: "
    "#e5e7eb; background-color: #0b1220; }\n"
    "p { margin: 0; }\n";

// An inventory screen of 100 slots with 10 elements each: 1,000 elements.
// The gold value in the header is bound and changes. The file is `name`.html.
// `container` has the attributes of the element around the slots, and `css` the
// rules that come after the ones of this screen.
void add_inventory_screen(Files& files, const std::string& name, const std::string& container,
                          const std::string& css) {
    std::string html = "<!DOCTYPE html>\n<html>\n<head><link rel=\"stylesheet\" href=\"" + name +
                       ".css\"></head>\n<body data-model=\"game\">\n"
                       "<p class=\"gold\">Gold: {{gold}}</p>\n<div " +
                       container + ">\n";
    for (int slot = 0; slot < 100; ++slot) {
        const std::string number = std::to_string(slot + 1);
        html += "<div class=\"slot\"><div class=\"icon\"></div><div class=\"bar\"></div>"
                "<div class=\"info\">"
                "<p class=\"name\">Item " +
                number + "</p><p class=\"kind\">Kind " + std::to_string(slot % 7) +
                "</p></div><div class=\"stats\"><span class=\"count\">x" +
                std::to_string(slot % 12 + 1) + "</span><span class=\"weight\">" +
                std::to_string(slot % 9 + 1) + " kg</span></div><span class=\"price\">" +
                std::to_string(slot * 13 % 500) + "</span></div>\n";
    }
    html += "</div>\n</body>\n</html>\n";
    files.add(name + ".html", html);
    files.add(name + ".css",
              std::string(font_css) +
                  ".gold { font-size: 20px; font-weight: bold; color: #fdba74; padding: 8px; }\n"
                  ".grid { display: flex; flex-wrap: wrap; gap: 4px; padding: 8px; }\n"
                  ".slot { display: flex; width: 240px; height: 48px; gap: 6px; align-items: "
                  "center; padding: 4px; border-radius: 6px; background-color: #1e293b; }\n"
                  ".slot:hover { background-color: #334155; }\n"
                  ".icon { width: 40px; height: 40px; border-radius: 4px; background-color: "
                  "#475569; }\n"
                  ".bar { width: 4px; height: 40px; border-radius: 2px; background-color: "
                  "#22c55e; }\n"
                  ".info { flex-grow: 1; }\n.name { font-size: 14px; }\n"
                  ".kind { font-size: 12px; color: #94a3b8; }\n"
                  ".stats { display: flex; flex-direction: column; font-size: 12px; }\n"
                  ".price { width: 36px; text-align: right; color: #fdba74; font-size: 13px; }\n" +
                  css);
}

// A settings screen of about 50 KB of HTML and CSS: 200 rows and 200 rules.
std::size_t add_large_screen(Files& files) {
    std::string css = font_css;
    for (int rule = 0; rule < 200; ++rule) {
        const std::string number = std::to_string(rule);
        css += ".group" + number + " .row { padding: " + std::to_string(rule % 7) +
               "px 12px; margin-bottom: 2px; border-radius: 4px; background-color: #1e293b; }\n";
    }
    std::string html = "<!DOCTYPE html>\n<html>\n<head><link rel=\"stylesheet\" "
                       "href=\"large.css\"></head>\n<body>\n";
    int row = 0;
    while (html.size() + css.size() < 50 * 1024) {
        const std::string number = std::to_string(row);
        html += "<div class=\"group" + std::to_string(row % 200) +
                "\"><div class=\"row\">"
                "<span class=\"label\">Setting " +
                number +
                "</span>"
                "<input type=\"checkbox\"><span class=\"hint\">Turns option " +
                number + " on or off.</span></div></div>\n";
        ++row;
    }
    html += "</body>\n</html>\n";
    files.add("large.html", html);
    files.add("large.css", css);
    return html.size() + css.size();
}

// A high score list of 2,000 rows with 4 bound values each.
void add_list_screen(Files& files) {
    files.add(
        "list.html",
        "<!DOCTYPE html>\n<html>\n<head><link rel=\"stylesheet\" href=\"list.css\"></head>\n"
        "<body data-model=\"scores\">\n<div class=\"list\">\n"
        "<div class=\"entry\" data-for=\"row in rows\"><span class=\"rank\">{{row.rank}}</span>"
        "<span class=\"name\">{{row.name}}</span><span class=\"level\">Level {{row.level}}</span>"
        "<span class=\"score\">{{row.score}}</span></div>\n</div>\n</body>\n</html>\n");
    files.add("list.css",
              std::string(font_css) +
                  ".list { height: 600px; overflow-y: scroll; }\n"
                  ".entry { display: flex; height: 32px; gap: 16px; padding: 0 16px; }\n"
                  ".entry:hover { background-color: #1e293b; }\n"
                  ".rank { width: 64px; }\n.name { flex-grow: 1; }\n"
                  ".level { width: 96px; }\n.score { width: 96px; }\n");
}

constexpr std::uint32_t list_rows = 2000;

struct Scores {
    std::array<float, list_rows> ranks{};
    std::array<float, list_rows> levels{};
    std::array<float, list_rows> scores{};
    std::vector<std::string> names;
};

rkui_binding make_binding(rkui_binding_type type, const void* data) {
    rkui_binding binding{};
    binding.struct_size = sizeof binding;
    binding.type = type;
    binding.data = data;
    return binding;
}

std::uint32_t count_rows(void* /*user_data*/) {
    return list_rows;
}

void bind_row(void* user_data, std::uint32_t index, rkui_item* item) {
    const auto* scores = static_cast<const Scores*>(user_data);
    const rkui_binding rank = make_binding(RKUI_BINDING_FLOAT, &scores->ranks[index]);
    const rkui_binding name = make_binding(RKUI_BINDING_STRING, scores->names[index].c_str());
    const rkui_binding level = make_binding(RKUI_BINDING_FLOAT, &scores->levels[index]);
    const rkui_binding score = make_binding(RKUI_BINDING_FLOAT, &scores->scores[index]);
    rkui_item_bind(item, "rank", 4, &rank);
    rkui_item_bind(item, "name", 4, &name);
    rkui_item_bind(item, "level", 5, &level);
    rkui_item_bind(item, "score", 5, &score);
}

// --- Measurement ------------------------------------------------------------

// Larger repeats would take hours, and overflow the sample counts.
constexpr int max_repeat = 1000;

struct Options {
    std::string filter;
    std::string fonts = RAKIT_BENCH_FONTS;
    int repeat = 1;
};

struct Result {
    std::vector<double> times;
    std::size_t allocations = 0;
    std::size_t peak_bytes = 0;
    std::string note;
};

void print(std::string_view name, Result result) {
    std::ranges::sort(result.times);
    const auto at = [&result](double fraction) {
        return result.times[static_cast<std::size_t>(fraction *
                                                     static_cast<double>(result.times.size() - 1))];
    };
    std::printf("{\"benchmark\":\"%.*s\",\"samples\":%zu,\"median_ms\":%.4f,\"p99_ms\":%.4f,"
                "\"min_ms\":%.4f,\"allocations\":%zu,\"peak_kb\":%.1f,\"note\":\"%s\","
                "\"commit\":\"%s\"}\n",
                static_cast<int>(name.size()), name.data(), result.times.size(), at(0.5), at(0.99),
                result.times.front(), result.allocations,
                static_cast<double>(result.peak_bytes) / 1024.0, result.note.c_str(),
                RAKIT_BENCH_COMMIT);
    std::fflush(stdout);
}

// Times one sample of `work`, and adds the allocations of `host` in it.
template <typename Work> void time_sample(Host& host, Result& result, Work&& work) {
    const std::size_t before = host.allocator().allocations();
    const double start = now_ms();
    std::forward<Work>(work)();
    result.times.push_back(now_ms() - start);
    result.allocations += host.allocator().allocations() - before;
}

Files base_files(const Options& options) {
    Files files;
    files.add("fonts/NotoSans-Regular.ttf", read_file(options.fonts + "/NotoSans-Regular.ttf"));
    files.add("fonts/NotoSans-Bold.ttf", read_file(options.fonts + "/NotoSans-Bold.ttf"));
    add_inventory_screen(files, "inventory", "class=\"grid\"", "");
    const std::string container = "class=\"grid\" style=\"width: {{gold}}px\"";
    add_inventory_screen(files, "flex", container, "");
    add_inventory_screen(
        files, "grid", container,
        ".grid { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); }\n"
        ".slot { display: grid; grid-template-columns: 40px 4px 1fr auto 36px; width: auto; }\n");
    add_list_screen(files);
    return files;
}

// One host with the inventory screen, after its first frame.
struct Inventory {
    explicit Inventory(const Files& files, const char* page = "inventory.html") : host(files) {
        rkui_model model = 0;
        Host::check(rkui_model_create(host.context(), "game", 4, &model), "model");
        const rkui_binding binding = make_binding(RKUI_BINDING_FLOAT, &gold);
        Host::check(rkui_model_bind(host.context(), model, "gold", 4, &binding), "bind");
        host.load(page);
        host.frame(0.0F);
    }
    float gold = 100.0F;
    Host host;
};

Result update_changed(const Files& files) {
    Inventory inventory(files);
    Result result;
    for (int warmup = 0; warmup < 50; ++warmup) {
        inventory.gold += 1.0F;
        inventory.host.frame();
    }
    for (int sample = 0; sample < 500; ++sample) {
        inventory.gold += 1.0F;
        time_sample(inventory.host, result, [&] { inventory.host.frame(); });
    }
    result.peak_bytes = inventory.host.allocator().peak_bytes();
    result.note = "1000 elements, one bound text changes";
    return result;
}

Result update_unchanged(const Files& files, const char* page = "inventory.html") {
    Inventory inventory(files, page);
    Result result;
    for (int warmup = 0; warmup < 50; ++warmup) {
        inventory.host.frame();
    }
    for (int sample = 0; sample < 2000; ++sample) {
        time_sample(inventory.host, result, [&] { inventory.host.frame(); });
    }
    result.peak_bytes = inventory.host.allocator().peak_bytes();
    result.note = "1000 elements, no change";
    return result;
}

// The width of the inventory goes from 700 px up in steps of 1 px, and starts
// again.
Result layout_changed(const Files& files, const char* page) {
    Inventory inventory(files, page);
    Result result;
    const auto change = [&](int step) { inventory.gold = 700.0F + static_cast<float>(step % 50); };
    for (int warmup = 0; warmup < 50; ++warmup) {
        change(warmup);
        inventory.host.frame();
    }
    for (int sample = 0; sample < 200; ++sample) {
        change(sample);
        time_sample(inventory.host, result, [&] { inventory.host.frame(); });
    }
    result.peak_bytes = inventory.host.allocator().peak_bytes();
    result.note = "1000 elements, the width of the inventory changes";
    return result;
}

Result parse(const Files& files, const Options& options) {
    Files large = files;
    const std::size_t bytes = add_large_screen(large);
    Result result;
    for (int sample = 0; sample < 30 * options.repeat; ++sample) {
        Host host(large);
        // The first loads warm up.
        if (sample < 3) {
            host.load("large.html");
        } else {
            time_sample(host, result, [&] { host.load("large.html"); });
        }
        result.peak_bytes = std::max(result.peak_bytes, host.allocator().peak_bytes());
    }
    result.note = std::to_string(bytes) + " bytes of HTML and CSS: rkui_document_load";
    return result;
}

// A host with the list screen; `manual` makes the list a manual binding.
struct List {
    List(const Files& files, bool manual) : host(files) {
        scores.names.reserve(list_rows);
        for (std::uint32_t index = 0; index < list_rows; ++index) {
            scores.ranks[index] = static_cast<float>(index + 1);
            scores.levels[index] = static_cast<float>(1 + (index * 31) % 60);
            scores.scores[index] = static_cast<float>((index * 7919) % 100000);
            scores.names.push_back("Player " + std::to_string(index));
        }
        Host::check(rkui_model_create(host.context(), "scores", 6, &model), "model");
        rkui_binding list{};
        list.struct_size = sizeof list;
        list.type = RKUI_BINDING_LIST;
        list.flags = manual ? RKUI_BINDING_MANUAL : 0;
        list.list = rkui_list{&scores, count_rows, bind_row};
        Host::check(rkui_model_bind(host.context(), model, "rows", 4, &list), "bind");
    }
    Scores scores;
    rkui_model model = 0;
    Host host;
};

Result list_load(const Files& files, const Options& options) {
    Result result;
    for (int sample = 0; sample < 3 * options.repeat; ++sample) {
        List list(files, true);
        time_sample(list.host, result, [&] {
            list.host.load("list.html");
            list.host.frame(0.0F);
        });
        result.peak_bytes = std::max(result.peak_bytes, list.host.allocator().peak_bytes());
    }
    result.note = "2000 rows, 10000 elements: load and first frame";
    return result;
}

Result list_change(const Files& files) {
    List list(files, true);
    list.host.load("list.html");
    list.host.frame(0.0F);
    Result result;
    for (int sample = 0; sample < 20; ++sample) {
        list.scores.scores[static_cast<std::size_t>(sample)] += 1.0F;
        Host::check(rkui_model_mark_dirty(list.host.context(), list.model, "rows", 4), "dirty");
        time_sample(list.host, result, [&] { list.host.frame(); });
    }
    result.peak_bytes = list.host.allocator().peak_bytes();
    result.note = "2000 rows: one score changes";
    return result;
}

Result list_hover(const Files& files) {
    List list(files, true);
    list.host.load("list.html");
    list.host.frame(0.0F);
    Result result;
    std::uint32_t used = 0;
    for (int sample = 0; sample < 20; ++sample) {
        Host::check(rkui_pointer_move(list.host.context(), 400.0F,
                                      40.0F + 32.0F * static_cast<float>(sample % 10), &used),
                    "pointer");
        time_sample(list.host, result, [&] { list.host.frame(); });
    }
    result.peak_bytes = list.host.allocator().peak_bytes();
    result.note = "2000 rows: the pointer moves to another row";
    return result;
}

Result list_read(const Files& files) {
    List list(files, false);
    list.host.load("list.html");
    list.host.frame(0.0F);
    Result result;
    for (int sample = 0; sample < 50; ++sample) {
        time_sample(list.host, result, [&] { list.host.frame(); });
    }
    result.peak_bytes = list.host.allocator().peak_bytes();
    result.note = "2000 rows, not manual, no change: the update reads each item";
    return result;
}

bool parse_options(int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--filter" && index + 1 < argc) {
            options.filter = argv[++index];
        } else if (argument == "--repeat" && index + 1 < argc) {
            const std::string_view text = argv[++index];
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), options.repeat);
            if (error != std::errc{} || end != text.data() + text.size() || options.repeat < 1 ||
                options.repeat > max_repeat) {
                return false;
            }
        } else if (argument == "--fonts" && index + 1 < argc) {
            options.fonts = argv[++index];
        } else {
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse_options(argc, argv, options)) {
        std::fprintf(stderr, "usage: %s [--filter TEXT] [--repeat N (1 to %d)] [--fonts DIR]\n",
                     argv[0], max_repeat);
        return 2;
    }
    const Files files = base_files(options);
    const std::array<std::pair<std::string_view, std::function<Result()>>, 10> benchmarks = {{
        {"update_changed", [&] { return update_changed(files); }},
        {"update_unchanged", [&] { return update_unchanged(files); }},
        {"layout_flex", [&] { return layout_changed(files, "flex.html"); }},
        {"layout_grid", [&] { return layout_changed(files, "grid.html"); }},
        {"layout_unchanged", [&] { return update_unchanged(files, "grid.html"); }},
        {"parse", [&] { return parse(files, options); }},
        {"list_load", [&] { return list_load(files, options); }},
        {"list_change", [&] { return list_change(files); }},
        {"list_hover", [&] { return list_hover(files); }},
        {"list_read", [&] { return list_read(files); }},
    }};
    for (const auto& [name, run] : benchmarks) {
        if (name.find(options.filter) != std::string_view::npos) {
            print(name, run());
        }
    }
    return 0;
}
