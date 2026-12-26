// Draws each document given with a font of fixed measures, and compares what the cells record (see
// Core::ops in src/core.h) with the file of its name in the folder given first, or writes that with
// -u. Also checks that a document draws the same once it was saved and opened again.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

struct Core;
extern "C" {
void ts_init(void (*font)(int, int, int *, int *), int (*textwidth)(const int *, int));
Core *ts_open(const char *filename, const char *password, const char **status);
const char *ts_backup(Core *doc, const char *filename);
void ts_size(Core *doc, int *width, int *height);
const int *ts_render(Core *doc, int left, int top, int right, int bottom, int *n);
const uint8_t *ts_image(int i, int *size, int *jpeg);
void ts_close(Core *doc);
}

static int size, bold;

static void Font(int s, int stylebits, int *height, int *ascent) {
    size = s;
    bold = stylebits & 1;
    *height = s * 3 / 2;
    *ascent = s * 6 / 5;
}

// Letters differ in width, and wide ones are as wide as they are high.
static int TextWidth(const int *text, int len) {
    int w = 0;
    for (int i = 0; i < len; i++) { w += text[i] < 0x1100 ? size * (4 + text[i] % 4) / 10 : size; }
    return w + bold * len;
}

static void Utf8(std::ostream &out, unsigned c) {
    if (c < 0x80) {
        out << static_cast<char>(c);
        return;
    }
    int n = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out << static_cast<char>((0xF00 >> n & 0xFF) | c >> 6 * n);
    while (n-- > 0) { out << static_cast<char>(0x80 | (c >> 6 * n & 0x3F)); }
}

// A line for each op.
static std::string Draw(Core *doc) {
    // The name and number of arguments of each OP_*, in order.
    static const struct {
        const char *name;
        int args;
    } ops[] = {{"pen", 3},     {"nopen", 0},  {"brush", 1},   {"nobrush", 0},
               {"textcolor", 1}, {"font", 2}, {"text", 3},    {"line", 4},
               {"lines", 1},   {"polygon", 1}, {"rect", 4},   {"roundedrect", 5},
               {"ellipse", 4}, {"picture", 6}, {"bend", 3},   {"scale", 2}};
    int width, height, n;
    ts_size(doc, &width, &height);
    std::ostringstream out;
    out << "size " << width << ' ' << height << '\n';
    auto *p = ts_render(doc, 0, 0, width, height, &n);
    for (auto *end = p + n; p < end;) {
        auto op = *p++;
        if (op < 0 || op >= static_cast<int>(std::size(ops))) { return "unknown op"; }
        std::string name = ops[op].name;
        out << name;
        auto color = name == "pen" || name == "brush" || name == "textcolor";
        for (int i = 0; i < ops[op].args; i++, p++) {
            if (i == 0 && color) {
                char hex[8];
                snprintf(hex, sizeof hex, "%06x", *p);
                out << ' ' << hex;
            } else if (i == 0 && name == "picture" && *p >= 0) {
                int bytes, jpeg;  // rather than its index, which depends on the other documents
                ts_image(*p, &bytes, &jpeg);
                out << (jpeg ? " jpeg:" : " png:") << bytes;
            } else {
                out << ' ' << *p;
            }
        }
        if (name == "text") {
            out << ' ';
            for (int i = p[-1]; i > 0; i--) { Utf8(out, *p++); }
        } else if (name == "lines" || name == "polygon") {
            for (int i = p[-1] * 2; i > 0; i--) { out << ' ' << *p++; }
        }
        out << '\n';
    }
    return out.str();
}

static bool Same(const std::string &name, const std::string &expected, const std::string &drawn) {
    if (expected == drawn) { return true; }
    std::istringstream e(expected), d(drawn);
    std::string el, dl;
    int line = 0;
    do {
        line++;
        if (!std::getline(e, el)) { el = "(end)"; }
        if (!std::getline(d, dl)) { dl = "(end)"; }
    } while (el == dl);
    std::cerr << name << ':' << line << ": expected " << el << "\n    but drawn " << dl << '\n';
    return false;
}

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    auto update = argc > 1 && std::string(argv[1]) == "-u";
    auto first = update ? 2 : 1;
    if (argc < first + 2) {
        std::cerr << "usage: " << argv[0] << " [-u] <folder> <document.cts>...\n";
        return 2;
    }
    ts_init(Font, TextWidth);
    int failed = 0;
    for (int i = first + 1; i < argc; i++) {
        auto open = [](const std::string &file) {
            const char *status;
            auto *doc = ts_open(file.c_str(), nullptr, &status);
            if (doc == nullptr) { std::cerr << file << ": " << status << '\n'; }
            return doc;
        };
        auto *doc = open(argv[i]);
        if (doc == nullptr) {
            failed++;
            continue;
        }
        auto drawn = Draw(doc);
        auto file = fs::path(argv[first]) / fs::path(argv[i]).stem();
        file += ".txt";
        auto name = file.string();
        if (update) {
            std::ofstream(file, std::ios::binary) << drawn;
        } else {
            std::ifstream in(file, std::ios::binary);
            std::string expected {std::istreambuf_iterator<char>(in), {}};
            failed += !Same(name, expected, drawn);
        }
        auto copy = fs::temp_directory_path() / "treesheets-render-test.cts";
        std::string error = ts_backup(doc, copy.string().c_str());
        ts_close(doc);
        if (auto *again = error.empty() ? open(copy.string()) : nullptr; again != nullptr) {
            failed += !Same(name + " (saved and opened again)", drawn, Draw(again));
            ts_close(again);
        } else {
            std::cerr << name << ": not saved: " << error << '\n';
            failed++;
        }
        fs::remove(copy);
    }
    std::cout << argc - first - 1 << " documents, " << failed << " failures\n";
    return failed != 0;
}
