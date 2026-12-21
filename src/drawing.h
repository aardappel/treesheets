// What the cells draw with, apart from the GUI (see Painter).

// A point and a rectangle in document coordinates, which work as wxPoint and wxRect (part of the
// GUI) do, and convert to and from them in the GUI.
struct Point {
    int x {0};
    int y {0};
};

struct Rect {
    int x {0};
    int y {0};
    int width {0};
    int height {0};

    Rect() = default;
    Rect(int x, int y, int width, int height) : x(x), y(y), width(width), height(height) {}
    #if wxUSE_GUI
        Rect(const wxRect &r) : Rect(r.x, r.y, r.width, r.height) {}
        operator wxRect() const { return {x, y, width, height}; }
    #endif

    bool operator==(const Rect &) const = default;
    bool IsEmpty() const { return width <= 0 || height <= 0; }
    int GetRight() const { return x + width - 1; }
    int GetBottom() const { return y + height - 1; }
    bool Contains(int cx, int cy) const {
        return cx >= x && cy >= y && cy - y < height && cx - x < width;
    }
    bool Contains(const Rect &r) const {
        return Contains(r.x, r.y) && Contains(r.GetRight(), r.GetBottom());
    }
    void Offset(int dx, int dy) {
        x += dx;
        y += dy;
    }

    // A deflate can't make the size negative, it stops at 0 in the middle.
    Rect &Inflate(int d) {
        if (-2 * d > width) {
            x += width / 2;
            width = 0;
        } else {
            x -= d;
            width += 2 * d;
        }
        if (-2 * d > height) {
            y += height / 2;
            height = 0;
        } else {
            y -= d;
            height += 2 * d;
        }
        return *this;
    }
    Rect &Deflate(int d) { return Inflate(-d); }

    // An empty rectangle doesn't extend the other one.
    Rect Union(const Rect &r) const {
        if (width == 0 || height == 0) { return r; }
        if (r.width == 0 || r.height == 0) { return *this; }
        auto x1 = min(x, r.x);
        auto y1 = min(y, r.y);
        return {x1, y1, max(x + width, r.x + r.width) - x1, max(y + height, r.y + r.height) - y1};
    }
};

enum { LINES_SOLID, LINES_DOTTED, LINES_DASHED };

// A color 0xBBGGRR as 0xRRGGBB, and back.
static uint SwapColor(uint c) { return ((c & 0xFF) << 16) | (c & 0xFF00) | ((c & 0xFF0000) >> 16); }

// A color as drawn, in the light or dark colors of the view.
static uint LightColor(uint color) { return color ^ sys->colormask; }
