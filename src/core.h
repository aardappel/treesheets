// A document for a frontend other than wxWidgets' (see mobile/), which the C functions in capi.h
// call. It lays out and draws its cells with the fonts of the frontend: Painter measures text
// through the frontend's functions in Measure, and records what is drawn in ops, for the frontend
// to draw.
struct Core : Sheet {
    // What the frontend measures with. Text comes as Unicode code points.
    struct Measure {
        // Selects the font of size and stylebits (STYLE_*) and gives its line height and ascent.
        void (*font)(int size, int stylebits, int *height, int *ascent);
        int (*textwidth)(const int *text, int len);  // in the font selected last
    };
    static inline Measure measure {};

    // What is drawn, as ints: an OP_* and its arguments. Colors are 0xBBGGRR, as in the file.
    enum {
        OP_PEN,          // color width style (LINES_*)
        OP_NOPEN,        //
        OP_BRUSH,        // color
        OP_NOBRUSH,      //
        OP_TEXTCOLOR,    // color
        OP_FONT,         // size stylebits
        OP_TEXT,         // x y n, then n code points
        OP_LINE,         // x1 y1 x2 y2
        OP_LINES,        // n, then n points x y
        OP_POLYGON,      // n, then n points x y
        OP_RECT,         // x y w h
        OP_ROUNDEDRECT,  // x y w h radius*100
        OP_ELLIPSE,      // x y w h
        OP_PICTURE,      // image foldsize x y w h: an image of imagelist, or else a fold icon
        OP_BEND,         // x y up
        OP_SCALE,        // x*1000 y*1000
    };
    vector<int> ops;

    struct Painter {
        Core *doc;
        static constexpr bool svg = true;  // likewise shown at any size, see DrawCheckBox()
        int left, top, right, bottom;
        uint textbackground {0xFFFFFF};
        double scalex {1}, scaley {1};

        void Op(std::initializer_list<int> args) { doc->ops.insert(doc->ops.end(), args); }
        void Points(int op, int n, const Point points[]) {
            Op({op, n});
            loop(i, n) Op({points[i].x, points[i].y});
        }

        bool PickFont(int depth, int relsize, int stylebits) {
            auto size = doc->TextSize(depth, relsize);
            stylebits &=
                STYLE_BOLD | STYLE_ITALIC | STYLE_FIXED | STYLE_UNDERLINE | STYLE_STRIKETHRU;
            if (doc->font != pair {size, stylebits}) {
                doc->font = {size, stylebits};
                measure.font(size, stylebits, &doc->fontmetrics.first, &doc->fontmetrics.second);
                Op({OP_FONT, size, stylebits});
            }
            return false;  // never tiny: the frontend enlarges the smallest text as well
        }
        int CharHeight() const { return doc->fontmetrics.first; }
        int Ascent() const { return doc->fontmetrics.second; }
        static vector<int> CodePoints(const wxString &s) {
            vector<int> v;
            for (auto c : s) { v.push_back(static_cast<int>(c.GetValue())); }
            return v;
        }
        int TextWidth(const wxString &s) const {
            auto v = CodePoints(s);
            return measure.textwidth(v.data(), static_cast<int>(v.size()));
        }
        void TextExtent(const wxString &s, int &w, int &h) const {
            w = TextWidth(s);
            h = CharHeight();
        }
        void Text(const wxString &s, int x, int y) {
            auto v = CodePoints(s);
            Op({OP_TEXT, x, y, static_cast<int>(v.size())});
            doc->ops.insert(doc->ops.end(), v.begin(), v.end());
        }
        void TextColor(uint c) { Op({OP_TEXTCOLOR, static_cast<int>(c)}); }
        void TextBackground(uint c) { textbackground = c; }
        uint TextBackground() const { return textbackground; }
        void Pen(uint c, int width = 1, int style = LINES_SOLID) {
            Op({OP_PEN, static_cast<int>(c), width, style});
        }
        void NoPen() { Op({OP_NOPEN}); }
        void Brush(uint c) { Op({OP_BRUSH, static_cast<int>(c)}); }
        void NoBrush() { Op({OP_NOBRUSH}); }
        void Line(int x1, int y1, int x2, int y2) { Op({OP_LINE, x1, y1, x2, y2}); }
        void Lines(int n, const Point points[]) { Points(OP_LINES, n, points); }
        void Polygon(int n, const Point points[]) { Points(OP_POLYGON, n, points); }
        void Rect(int x, int y, int w, int h) { Op({OP_RECT, x, y, w, h}); }
        void RoundedRect(int x, int y, int w, int h, double r) {
            Op({OP_ROUNDEDRECT, x, y, w, h, static_cast<int>(r * 100)});
        }
        void Ellipse(int x, int y, int w, int h) { Op({OP_ELLIPSE, x, y, w, h}); }
        void FillRect(uint c, int x, int y, int w, int h, bool outline = false) {
            if (outline) {
                NoBrush();
            } else {
                Brush(c);
            }
            Pen(c);
            Rect(x, y, w, h);
        }
        void FillRoundedRect(uint c, int x, int y, int w, int h, double r) {
            Brush(c);
            Pen(c);
            RoundedRect(x, y, w, h, r);
        }
        void RoundedOutlines(uint c, int x, int y, int w, int h, double r, int n) {
            NoBrush();
            Pen(c);
            loop(i, n) RoundedRect(x - i, y - i, w + i * 2, h + i * 2, r + i);
        }
        void PictureSize(Image *image, int foldsize, int &xs, int &ys) const {
            if (foldsize != 0) {
                xs = ys = foldsize;
            } else if (image != nullptr) {
                auto [w, h] = PixelSize(*image);
                xs = static_cast<int>(w / image->display_scale);
                ys = static_cast<int>(h / image->display_scale);
            }
        }
        void DrawPicture(Image *image, int foldsize, int x, int y) {
            int w = 0;
            int h = 0;
            PictureSize(image, foldsize, w, h);
            int index = -1;
            if (foldsize == 0) {
                // The first with this data, for the frontend to decode it once for all scales.
                loopvrev(i, sys->imagelist) {
                    auto &other = *sys->imagelist[i];
                    if (other.hash == image->hash && other.type == image->type) { index = i; }
                }
            }
            Op({OP_PICTURE, index, foldsize, x, y, w, h});
        }
        void HintIME(int x, int y, int h, int stylebits) {}
        void Bend(int x, int y, bool up) { Op({OP_BEND, x, y, up}); }
        void GetScale(double &x, double &y) const {
            x = scalex;
            y = scaley;
        }
        void SetScale(double x, double y) {
            scalex = x;
            scaley = y;
            Op({OP_SCALE, static_cast<int>(x * 1000), static_cast<int>(y * 1000)});
        }
    };

    pair<int, int> font {-1, -1};  // size and stylebits selected last
    pair<int, int> fontmetrics;    // its line height and ascent
    int width {0}, height {0};     // of the layout
    static constexpr int gutter = 6;

    // The pixel size of a PNG or JPEG, from its header.
    static pair<int, int> PixelSize(const Image &image) {
        auto &d = image.data;
        auto at = [&](size_t i) { return i + 1 < d.size() ? d[i] << 8 | d[i + 1] : 0; };
        if (image.type != 'J') { return {at(18), at(22)}; }
        for (size_t i = 2; i + 9 < d.size(); i += 2 + at(i + 2)) {
            if (d[i] != 0xFF) { break; }
            auto m = d[i + 1];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                return {at(i + 7), at(i + 5)};
            }
        }
        return {0, 0};
    }

    Painter MakePainter(int left = 0, int top = 0, int right = INT_MAX, int bottom = INT_MAX) {
        font = {-1, -1};
        return {this, left, top, right, bottom};
    }

    void UpdateLayout() override {
        if (!root) return;
        currentdrawroot = WalkPath(drawpath);
        int psb = currentdrawroot == root.get() ? 0 : currentdrawroot->MinRelsize();
        if (psb < 0 || psb == INT_MAX) { psb = 0; }
        if (psb != pathscalebias) { currentdrawroot->ResetChildren(); }
        pathscalebias = psb;
        auto painter = MakePainter();
        currentdrawroot->LazyLayout(this, painter, 0, currentdrawroot->ColWidth(), false);
        currentdrawroot->AlignContent(this);
        painter.PickFont(0, 0, 0);
        hierarchysize = 0;
        for (Cell *p = currentdrawroot->parent; p != nullptr; p = p->parent) {
            if (!p->text.t.IsEmpty()) { hierarchysize += painter.CharHeight(); }
        }
        hierarchysize += gutter;
        width = currentdrawroot->sx + hierarchysize + gutter;
        height = currentdrawroot->sy + hierarchysize + gutter;
    }

    // The app scrolls, see ts_follow().
    bool follow {false};
    void ScrollIfSelectionOutOfView() override { follow = true; }

    // The text for the clipboard of the frontend, after wxID_COPY or wxID_CUT, see ts_copied().
    std::optional<wxString> copied;
    void Copy(int action) override { copied = CopyCells(); }

    // The URLs for the frontend to open, see ts_launched().
    vector<wxString> launched;
    bool Launch(const wxString &target, bool file) override {
        if (target.IsEmpty()) { return false; }
        launched.push_back(file                         ? wxFileName::FileNameToURL(target)
                           : Text::HasURLScheme(target) ? target
                                                        : "http://" + target);
        return true;
    }

    // Records the drawing of the part of the document from left, top to right, bottom.
    void Render(int left, int top, int right, int bottom) {
        ops.clear();
        if (!root) return;
        auto painter = MakePainter(left, top, right, bottom);
        painter.FillRect(Background(), left, top, right - left, bottom - top);
        painter.PickFont(0, 0, 0);
        painter.TextColor(0xC0C0C0);
        int i = 0;
        for (auto *p = currentdrawroot->parent; p != nullptr; p = p->parent) {
            if (p->text.t.IsEmpty()) { continue; }
            int off = hierarchysize - painter.CharHeight() * ++i;
            auto s = p->text.Shown(this, 0, p->text.t);
            if (static_cast<int>(s.Len()) > sys->defaultmaxcolwidth) {
                s = s.Left(sys->defaultmaxcolwidth) + "...";
            }
            painter.Text(s, off, off);
            if (p->text.CheckBox() != 0 && !p->text.HasRightToLeft()) {
                p->text.DrawCheckBox(this, painter, off, off, painter.TextWidth(s.Left(1)),
                                     painter.CharHeight(), 0xC0C0C0, LightColor(Background()));
            }
        }
        painter.TextColor(sys->rubberbandcolor);
        currentdrawroot->Render(this, hierarchysize, hierarchysize, painter, 0, 0, 0, 0, 0,
                                currentdrawroot->ColWidth(), 0);
        if (selected.grid != nullptr) { selected.grid->DrawSelect(this, painter, selected); }
    }

    // What is at x, y of the layout.
    Hit HitAt(int x, int y) {
        Hit hit;
        auto *drawroot = WalkPath(drawpath);
        if (drawroot->grid) {
            auto painter = MakePainter();
            drawroot->grid->FindXY(this, x - hierarchysize, y - hierarchysize, painter, hit);
        }
        return hit;
    }

    // The cell with a grid at x, y of the layout that is level levels inside of the view, if any.
    Cell *GridAt(int x, int y, int level) {
        auto hit = HitAt(x, y).sel;
        if (hit.grid == nullptr) { return nullptr; }
        auto *c = hit.GetCell();
        return GridAround(c != nullptr ? c : hit.grid->cell, level);
    }

    // The same for the grid of c, or else the one it is in.
    Cell *GridAround(Cell *c, int level) {
        if (!c->GridShown(this) && c != currentdrawroot) { c = c->parent; }
        int inside = c->Depth() - static_cast<int>(drawpath.size());
        return level >= 1 && level <= inside ? c->Parent(inside - level) : nullptr;
    }

    // The innermost cell at x, y of the layout, for the frontend to find again once the view shows
    // another grid and the layout differs.
    vector<Selection> anchorpath;
    void Anchor(int x, int y) {
        auto *c = currentdrawroot;
        for (Cell *in = c; in != nullptr;) {
            c = in;
            in = nullptr;
            if (!c->GridShown(this)) { break; }
            for (auto &cell : c->grid->cells) {
                int cx = cell->GetX(this);
                int cy = cell->GetY(this);
                if (x >= cx && x < cx + cell->sx && y >= cy && y < cy + cell->sy) {
                    in = cell.get();
                    break;
                }
            }
        }
        CreatePath(c, anchorpath);
    }

    // That cell, if it still exists and shows.
    Cell *Anchored() {
        auto *c = root.get();
        bool shown = c == currentdrawroot;
        loopvrev(i, anchorpath) {
            auto &s = anchorpath[i];
            if (!c->grid || s.x >= c->grid->xs || s.y >= c->grid->ys) { return nullptr; }
            if (shown && !c->GridShown(this)) { return nullptr; }
            c = c->grid->C(s.x, s.y).get();
            if (c == currentdrawroot) { shown = true; }
        }
        return shown ? c : nullptr;
    }

    // Zooms the view into the grid of c, wherever the selection is, which moves there.
    void Enter(Cell *c) {
        if (selected.grid == nullptr ||
            (selected.grid->cell != c && !c->IsParentOf(selected.grid->cell))) {
            SetSelect(Selection(c->grid, 0, 0, 1, 1));
        }
        CreatePath(c, drawpath);
        DrawPathChanged();
    }

    // The cell to fold or unfold at x, y of the layout: the one there if it has a grid, or else the
    // one whose grid it is in, unless the view shows just that.
    Cell *FoldAt(int x, int y) {
        auto hit = HitAt(x, y).sel;
        if (hit.grid == nullptr) { return nullptr; }
        auto *c = hit.GetCell();
        if (c == nullptr || !c->grid) { c = hit.grid->cell; }
        return c != currentdrawroot ? c : nullptr;
    }

    // Takes hold of the knob of the selection, if it is within radius of x, y of the layout, to
    // drag it with DragKnob(): this extends the selection from its first cell to the cell at the
    // inner corner of the knob, wherever the knob was grabbed.
    Point knobgrab;
    bool GrabKnob(int x, int y, int radius) {
        if (selected.grid == nullptr || selected.Thin()) { return false; }
        auto g = selected.grid->GetRect(this, selected);
        auto inner = selected.grid->cell_margin + g_selmargin + 1;  // not on its border, see FindXY
        knobgrab = {g.x + g.width - inner - x, g.y + g.height - inner - y};
        if (abs(knobgrab.x) > radius + inner || abs(knobgrab.y) > radius + inner) { return false; }
        begindrag = Selection(selected.grid, selected.x, selected.y, 1, 1);
        return true;
    }

    bool DragKnob(int x, int y) {
        auto hover = HitAt(x + knobgrab.x, y + knobgrab.y).sel;
        hover.ExitEdit();
        return DragTo(hover);
    }

    // A tap at x, y of the layout: once selects, or edits the text of the selected cell there,
    // twice edits the word there, or selects all of a grid between cells.
    wxString Tap(int x, int y, bool twice) {
        auto hit = HitAt(x, y);
        auto hover = hit.sel;
        if (hover.grid == nullptr) { return wxEmptyString; }
        if (!hit.check.IsEmpty() || !hit.foldicon.IsEmpty()) {
            hover.ExitEdit();
            SetSelect(hover);
            return hit.check.IsEmpty() ? Action(A_FOLD) : ToggleCheck(true);
        }
        if (!hit.note.IsEmpty()) {
            hover.ExitEdit();
            SetSelect(hover);
        } else if (twice) {
            SetSelect(hover);
            if (selected.Thin()) {
                selected.SelAll();
            } else if (Cell *c = selected.GetCell()) {
                selected.EnterEditOnly();
                c->text.SelectWord(selected);
                begindrag = selected;
            }
        } else if (hover.GetCell() != nullptr && selected.GetCell() == hover.GetCell()) {
            hover.EnterEditOnly();
            SetSelect(hover);
        } else {
            hover.ExitEdit();
            SetSelect(hover);
        }
        return wxEmptyString;
    }

    // The color of the first selected cell that SetColor() changes, or -1.
    int ColorOf(int which) {
        if (selected.grid == nullptr || selected.Thin()) { return -1; }
        if (which == A_BORDCOLOR) { return static_cast<int>(selected.grid->bordercolor); }
        auto *c = selected.GetFirst();
        auto [cellcolor, textcolor] =
            c->IsTag(this) ? tags[c->text.t] : pair {c->cellcolor, c->textcolor};
        return static_cast<int>(which == A_CELLCOLOR ? cellcolor : textcolor);
    }

    // Puts a PNG or JPEG into the selected cell, shown at most maxwidth wide.
    wxString SetImage(vector<uint8_t> &&data, int maxwidth) {
        if (selected.grid == nullptr) { return NoSel(); }
        auto *c = selected.GetCell();
        if (c == nullptr && !selected.Thin()) { return OneCell(); }
        Image image(0, 1, std::move(data), data.size() > 1 && data[0] == 0xFF ? 'J' : 'I');
        auto w = PixelSize(image).first;
        if (w == 0) { return _("Cannot open file."); }
        if (c == nullptr) {
            c = selected.ThinExpand(this);
        } else {
            c->AddUndo(this);
        }
        SetImageBM(c, std::move(image.data), image.type,
                   std::max(1.0, static_cast<double>(w) / maxwidth));
        c->Reset();
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        return wxEmptyString;
    }

    using Sheet::Write;
    wxString Write(const wxString &name) {
        wxMemoryOutputStream head, body;
        Write(head, body);
        return WriteSave(name, false, true, encryption.get(), Bytes(head), Bytes(body));
    }

    wxString Save(const wxString &name) {
        filename = name;
        auto error = Write(name);
        if (error.IsEmpty()) {
            undolistsizeatfullsave = undolist.size();
            modified = false;
        }
        return error;
    }

    // Types the text into the selection, as wxWidgets' TSCanvas does with each character.
    wxString Type(const wxString &text) {
        if (selected.grid == nullptr) { return NoSel(); }
        for (auto ch : text) {
            auto *c = selected.ThinExpand(this);
            if (c == nullptr) {
                selected.Wrap(this);
                c = selected.GetCell();
            }
            c->AddUndo(this, true);
            c->text.Key(this, static_cast<int>(ch.GetValue()), selected);
        }
        UpdateLayout();
        return wxEmptyString;
    }
};
