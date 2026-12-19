// The chart is laid out and checked in terminal cells, as for the text drawing, so lines,
// boxes and words cannot run into each other; here those cells become pixels. The text is
// untrusted: it is given to Pango as plain text, never as markup.
#include "flowchart_picture.hpp"

#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

#include <ftxui/screen/string.hpp>

#include "cairo_bitmap.hpp"
#include "child.hpp"
#include "flowchart.hpp"

namespace {

constexpr int kMaxSide = 8000;
constexpr long long kMaxPixels = 16'000'000;
constexpr unsigned kSeconds = 5;

int cells_of(const std::string& text) {
    return static_cast<int>(ftxui::Utf8ToGlyphs(text).size());
}

// How much bigger than a box a shape must be to hold the same words, in cells.
FlowPoint grow_of(const FlowNode& node) {
    int text = 0;
    for (const std::string& line : node.text) text = std::max(text, cells_of(line));
    const int lines = static_cast<int>(node.text.size());
    if (node.shape == '{') return {text / 2 + 2, lines + 1};
    if (node.shape == 'o') return {4, 2};
    if (node.shape == 's') return {2, 0};
    if (node.shape == 'd') return {0, 2};
    return {};
}

// How far a shape reaches from its centre along one axis, `off` to the side of it. The box
// has half sizes `along` that axis and `side` across it.
double reach(char shape, bool vertical, double off, double along, double side, double round) {
    const double s = std::min(std::abs(off), side);
    const auto arc = [](double r, double x) {  // of a circle of radius r, x from its middle
        return std::sqrt(std::max(0.0, r * r - x * x));
    };
    if (shape == '{') return along * (1 - s / side);
    if (shape == 'o') return along * arc(1, s / side);
    if (shape == 'd') return vertical ? along - round + round * arc(1, s / side) : along;
    const double r = std::min({round, along, side});
    return s <= side - r ? along : along - r + arc(r, s - (side - r));
}

// The radius of corners, or of the caps of a database.
double round_of(const FlowShape& n, int cell_h) {
    const double w = n.box.x1 - n.box.x0, h = n.box.y1 - n.box.y0;
    if (n.shape == 's') return std::min(w, h) / 2;
    if (n.shape == '(') return std::min(cell_h * 0.6, std::min(w, h) / 2);
    if (n.shape == 'd') return std::min(cell_h * 0.35, h / 6);
    return 0;
}

// Carries the end of a line on from the box it was laid out to, to the outline of its shape.
void touch(FlowSpot& end, FlowSpot before, const FlowShape& n, int cell_h) {
    const double cx = (n.box.x0 + n.box.x1) / 2, cy = (n.box.y0 + n.box.y1) / 2;
    const double a = (n.box.x1 - n.box.x0) / 2, b = (n.box.y1 - n.box.y0) / 2;
    const double round = round_of(n, cell_h);
    if (end.x == before.x) {
        const double r = reach(n.shape, true, end.x - cx, b, a, round);
        end.y = end.y > before.y ? cy - r : cy + r;
    } else {
        const double r = reach(n.shape, false, end.y - cy, a, b, round);
        end.x = end.x > before.x ? cx - r : cx + r;
    }
}

// ---------------------------------------------------------------- painting

struct Ink {
    double r, g, b;
};

void use(cairo_t* cr, Ink ink, double alpha = 1) {
    cairo_set_source_rgba(cr, ink.r, ink.g, ink.b, alpha);
}

void rounded(cairo_t* cr, const FlowBox& b, double r) {
    const double pi = std::acos(-1.0);
    cairo_new_sub_path(cr);
    cairo_arc(cr, b.x1 - r, b.y0 + r, r, -pi / 2, 0);
    cairo_arc(cr, b.x1 - r, b.y1 - r, r, 0, pi / 2);
    cairo_arc(cr, b.x0 + r, b.y1 - r, r, pi / 2, pi);
    cairo_arc(cr, b.x0 + r, b.y0 + r, r, pi, 3 * pi / 2);
    cairo_close_path(cr);
}

// Half an ellipse across a database, `down` for the half towards the bottom.
void cap(cairo_t* cr, const FlowBox& b, double y, double r, bool down) {
    const double pi = std::acos(-1.0);
    cairo_save(cr);
    cairo_translate(cr, (b.x0 + b.x1) / 2, y);
    cairo_scale(cr, (b.x1 - b.x0) / 2, r);
    if (down) {
        cairo_arc(cr, 0, 0, 1, 0, pi);
    } else {
        cairo_arc(cr, 0, 0, 1, pi, 2 * pi);
    }
    cairo_restore(cr);
}

void outline(cairo_t* cr, const FlowShape& n, int cell_h) {
    const FlowBox& b = n.box;
    const double cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2, r = round_of(n, cell_h);
    cairo_new_path(cr);
    if (n.shape == '{') {
        cairo_move_to(cr, cx, b.y0);
        cairo_line_to(cr, b.x1, cy);
        cairo_line_to(cr, cx, b.y1);
        cairo_line_to(cr, b.x0, cy);
        cairo_close_path(cr);
    } else if (n.shape == 'o') {
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, (b.x1 - b.x0) / 2, (b.y1 - b.y0) / 2);
        cairo_arc(cr, 0, 0, 1, 0, 2 * std::acos(-1.0));
        cairo_restore(cr);
    } else if (n.shape == 'd') {
        cap(cr, b, b.y0 + r, r, false);
        cap(cr, b, b.y1 - r, r, true);
        cairo_close_path(cr);
    } else {
        rounded(cr, b, std::max(r, 2.0));
    }
}

// One line of plain text in the middle of `box` (at its start if `left`), made smaller if it
// does not fit. `clear` rubs out what lies behind it, so a label on a line breaks the line.
void print(cairo_t* cr, PangoLayout* layout, const std::string& text, const FlowBox& box,
           Ink ink, bool clear, bool left = false) {
    pango_layout_set_text(layout, text.data(), static_cast<int>(text.size()));
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (w <= 0 || h <= 0 || box.x1 <= box.x0) return;  // no cells: scaling by 0 is an error
    const double room = box.x1 - box.x0, scale = std::min(1.0, room / w);
    const double x = left ? box.x0 : (box.x0 + box.x1 - w * scale) / 2, y = (box.y0 + box.y1 - h * scale) / 2;
    cairo_save(cr);
    // stacked accents stay near their own line
    cairo_rectangle(cr, box.x0 - 2, box.y0 - 2, room + 4, box.y1 - box.y0 + 4);
    cairo_clip(cr);
    if (clear) {
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_rectangle(cr, x - 3, box.y0, w * scale + 6, box.y1 - box.y0);
        cairo_fill(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    }
    use(cr, ink);
    cairo_translate(cr, std::round(x), std::round(y));
    cairo_scale(cr, scale, scale);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
}

void head(cairo_t* cr, FlowSpot tip, FlowSpot from, double length) {
    const double d = std::hypot(tip.x - from.x, tip.y - from.y);
    if (d <= 0) return;
    const double dx = (tip.x - from.x) / d, dy = (tip.y - from.y) / d;
    const double x = tip.x - dx * length, y = tip.y - dy * length, half = length * 0.5;
    cairo_move_to(cr, tip.x, tip.y);
    cairo_line_to(cr, x - dy * half, y + dx * half);
    cairo_line_to(cr, x + dy * half, y - dx * half);
    cairo_close_path(cr);
    cairo_fill(cr);
}

void paint(cairo_t* cr, const FlowScene& scene, int cell_w, int cell_h, bool dark) {
    const Ink text = dark ? Ink{0.92, 0.92, 0.92} : Ink{0.10, 0.10, 0.10};
    const Ink line = dark ? Ink{0.70, 0.72, 0.75} : Ink{0.30, 0.32, 0.35};
    const Ink edge = dark ? Ink{0.55, 0.70, 0.95} : Ink{0.20, 0.35, 0.65};  // of nodes
    const double pen = std::max(1.0, cell_h / 13.0);
    const std::unique_ptr<PangoLayout, void (*)(void*)> layout(pango_cairo_create_layout(cr),
                                                               g_object_unref);
    const std::unique_ptr<PangoFontDescription, void (*)(PangoFontDescription*)> font(
        pango_font_description_from_string("Sans"), pango_font_description_free);
    pango_font_description_set_absolute_size(font.get(), cell_h * 0.72 * PANGO_SCALE);
    pango_layout_set_font_description(layout.get(), font.get());
    pango_layout_set_single_paragraph_mode(layout.get(), TRUE);

    cairo_set_line_width(cr, pen);
    for (const FlowBox& f : scene.frames) {
        rounded(cr, f, cell_h * 0.3);
        use(cr, line, 0.6);
        cairo_stroke(cr);
    }
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (const FlowStroke& s : scene.edges) {
        const double dashes[] = {pen * 2, pen * 2.5};
        cairo_set_dash(cr, dashes, s.line == '.' ? 2 : 0, 0);
        cairo_set_line_width(cr, s.line == '=' ? pen * 2.5 : pen);
        use(cr, line);
        const double length = std::min(cell_h * 0.5, cell_w * 1.1);
        std::vector<FlowSpot> p = s.points;
        // a thick line must not poke out beyond the point of its arrow
        const auto pull = [&](FlowSpot& end, FlowSpot next) {
            const double d = std::hypot(next.x - end.x, next.y - end.y);
            const double by = std::min(length * 0.8, d);
            if (d > 0) end = {end.x + (next.x - end.x) * by / d, end.y + (next.y - end.y) * by / d};
        };
        if (s.head_start) pull(p.front(), p[1]);
        if (s.head_end) pull(p.back(), p[p.size() - 2]);
        cairo_move_to(cr, p[0].x, p[0].y);
        for (std::size_t i = 1; i < p.size(); ++i) cairo_line_to(cr, p[i].x, p[i].y);
        cairo_stroke(cr);
        const std::vector<FlowSpot>& at = s.points;
        if (s.head_start) head(cr, at.front(), at[1], length);
        if (s.head_end) head(cr, at.back(), at[at.size() - 2], length);
    }
    cairo_set_dash(cr, nullptr, 0, 0);
    cairo_set_line_width(cr, pen);
    for (const FlowShape& n : scene.nodes) {
        outline(cr, n, cell_h);
        use(cr, edge, 0.13);
        cairo_fill_preserve(cr);
        use(cr, edge);
        cairo_stroke(cr);
        double shift = 0;
        if (n.shape == 'd') {  // the rim of the lid, and the words below it
            const double r = round_of(n, cell_h);
            cairo_new_path(cr);
            cap(cr, n.box, n.box.y0 + r, r, true);
            cairo_stroke(cr);
            shift = r / 2;
        }
        const double lines = static_cast<double>(n.text.size());
        double y = (n.box.y0 + n.box.y1 - lines * cell_h) / 2 + shift;
        int cells = 0;
        for (const std::string& words : n.text) cells = std::max(cells, cells_of(words));
        const double mid = (n.box.x0 + n.box.x1) / 2, half = (cells + 1) * cell_w / 2.0;
        for (const std::string& words : n.text) {
            print(cr, layout.get(), words, {mid - half, y, mid + half, y + cell_h}, text, false);
            y += cell_h;
        }
    }
    for (const FlowWords& w : scene.labels) {
        if (!w.text.empty()) print(cr, layout.get(), w.text, w.box, text, true, w.left);
    }
    for (const FlowWords& w : scene.titles) {
        if (!w.text.empty()) print(cr, layout.get(), w.text, w.box, line, true);
    }
}

}  // namespace

bool flowchart_scene(const std::string& source, int cell_w, int cell_h, FlowScene& scene) {
    scene = {};
    if (cell_w < 1 || cell_h < 1 || cell_w > 64 || cell_h > 128) return false;
    Flowchart chart;
    if (!parse_flowchart(source, chart)) return false;
    std::vector<FlowPoint> grow;
    for (const FlowNode& node : chart.nodes) grow.push_back(grow_of(node));
    FlowDrawing drawing;
    if (!draw_chart(chart, grow, drawing)) return false;

    const FlowLayout& layout = drawing.layout;
    const bool upright = chart.way == "TD" || chart.way == "BT";
    const bool flipped = chart.way == "BT" || chart.way == "RL";
    const long long width = static_cast<long long>(upright ? layout.across : layout.along) * cell_w;
    const long long height =
        static_cast<long long>(upright ? layout.along : layout.across) * cell_h;
    if (width > kMaxSide || height > kMaxSide || width * height > kMaxPixels) return false;
    scene.width = static_cast<int>(width);
    scene.height = static_cast<int>(height);

    // the middle of a cell
    const auto spot = [&](FlowPoint p) {
        const int v = flipped ? layout.along - 1 - p.v : p.v;
        return FlowSpot{((upright ? p.u : v) + 0.5) * cell_w, ((upright ? v : p.u) + 0.5) * cell_h};
    };
    const auto box = [&](const FlowRect& r) {
        const FlowSpot a = spot({r.u, r.v}), b = spot({r.u + r.across - 1, r.v + r.along - 1});
        return FlowBox{std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x),
                       std::max(a.y, b.y)};
    };
    const auto words = [&](const FlowCells& c, const std::string& text) {
        return FlowWords{{static_cast<double>(c.x) * cell_w, static_cast<double>(c.y) * cell_h,
                          static_cast<double>(c.x + c.width) * cell_w,
                          static_cast<double>(c.y + 1) * cell_h},
                         text};
    };

    std::vector<bool> looped(chart.nodes.size());
    for (const FlowEdge& e : chart.edges) {
        if (e.from == e.to) looped[e.from] = true;
    }
    for (std::size_t n = 0; n < chart.nodes.size(); ++n) {
        const FlowNode& node = chart.nodes[n];
        FlowShape shape{box(layout.boxes[n]), node.shape, node.text};
        // a rank is as deep as its biggest node: the others keep their own size. A loop needs
        // the whole box.
        if (!looped[n]) {
            int text = 0;
            for (const std::string& line : node.text) text = std::max(text, cells_of(line));
            const int own = upright ? static_cast<int>(node.text.size()) + 1 + grow[n].v
                                    : text + 3 + grow[n].u;
            FlowBox& b = shape.box;
            double &low = upright ? b.y0 : b.x0, &high = upright ? b.y1 : b.x1;
            const double spare = (high - low - own * (upright ? cell_h : cell_w)) / 2.0;
            if (spare > 0) low += spare, high -= spare;
        }
        scene.nodes.push_back(std::move(shape));
    }
    for (std::size_t e = 0; e < chart.edges.size(); ++e) {
        const FlowEdge& edge = chart.edges[e];
        FlowStroke stroke;
        for (const FlowPoint& p : layout.paths[e]) stroke.points.push_back(spot(p));
        // the path starts at the upper end, which closes a cycle when it is the target
        const FlowRect& first = layout.boxes[edge.from];
        const FlowPoint start = layout.paths[e][0];
        const bool forward = edge.from == edge.to ||
                             (start.v == first.v + first.along - 1 && start.u >= first.u &&
                              start.u < first.u + first.across);
        if (!forward) std::reverse(stroke.points.begin(), stroke.points.end());
        stroke.line = edge.line;
        stroke.head_start = edge.head_from;
        stroke.head_end = edge.head_to;
        touch(stroke.points.front(), stroke.points[1], scene.nodes[edge.from], cell_h);
        touch(stroke.points.back(), stroke.points[stroke.points.size() - 2], scene.nodes[edge.to],
              cell_h);
        scene.edges.push_back(std::move(stroke));
        scene.labels.push_back(words(drawing.labels[e], edge.label));
        // beside an upright line, start close to it
        scene.labels.back().left = upright && edge.from != edge.to;
    }
    for (std::size_t g = 0; g < chart.groups.size(); ++g) {
        scene.frames.push_back(box(layout.frames[g]));
        scene.titles.push_back(words(drawing.titles[g], chart.groups[g].title));
    }
    return true;
}

Bitmap render_flowchart(const std::string& source, int cell_w, int cell_h, bool dark,
                        std::string& error) {
    Bitmap out;
    const auto draw = [&](std::string& why) -> Bitmap {
        FlowScene scene;
        if (!flowchart_scene(source, cell_w, cell_h, scene)) return {};
        // Fontconfig everywhere: macOS's own font system cannot be used after fork().
        setenv("PANGOCAIRO_BACKEND", "fc", 1);
        const std::unique_ptr<cairo_surface_t, void (*)(cairo_surface_t*)> surface(
            cairo_image_surface_create(CAIRO_FORMAT_ARGB32, scene.width, scene.height),
            cairo_surface_destroy);
        const std::unique_ptr<cairo_t, void (*)(cairo_t*)> context(cairo_create(surface.get()),
                                                                   cairo_destroy);
        if (cairo_status(context.get()) == CAIRO_STATUS_SUCCESS) {
            paint(context.get(), scene, cell_w, cell_h, dark);
        }
        if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS) {
            why = "flowchart could not be drawn";
            return {};
        }
        return bitmap_from(surface.get());
    };
    const ChildResult result = draw_in_child(draw, kSeconds, out, error);
    if (result != ChildResult::ok) {
        error = result == ChildResult::timed_out ? "flowchart took too long"
                                                 : "flowchart could not be drawn";
    }
    return out;
}
