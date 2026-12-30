#ifdef __WXMSW__
// Draws on dc with GDI+, which blends and smooths, unlike GDI. It takes the scale from the HDC, but
// not the origin, which wx adds itself, in whole units. Null if dc has no HDC (PDF, SVG).
static unique_ptr<wxGraphicsContext> GDIPlusContext(const wxDC &dc) {
    auto hdc = dc.GetHDC();
    unique_ptr<wxGraphicsContext> gc(
        hdc != nullptr ? wxGraphicsContext::CreateFromNativeHDC(hdc) : nullptr);
    if (gc) {
        const auto origin = dc.GetDeviceOrigin();
        double sx, sy;
        dc.GetUserScale(&sx, &sy);
        gc->Translate(floor(origin.x / sx), floor(origin.y / sy));
    }
    return gc;
}
#endif

template<typename DC>
static void DrawRectangle(DC &dc, uint color, int x, int y, int xs, int ys, bool outline = false) {
    const wxColour col(color);
    if (outline) {
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
    } else {
        dc.SetBrush(wxBrush(col));
    }
    dc.SetPen(wxPen(col));
    dc.DrawRectangle(x, y, xs, ys);
}

// Draws a rounded rectangle filled and outlined in color. Cairo strokes the outline many times
// slower than it fills, so with a graphics context, fill the area the outline grows it to.
template<typename DC>
static void DrawRoundedRectangle(DC &dc, const wxColour &color, int x, int y, int xs, int ys,
                                 double radius) {
    dc.SetBrush(wxBrush(color));
    dc.SetPen(wxPen(color));
    auto *gc = dc.GetGraphicsContext();
    if (gc == nullptr || dc.AreAutomaticBoundingBoxUpdatesEnabled()) {
        dc.DrawRoundedRectangle(x, y, xs, ys, radius);
        return;
    }
    // The 1px outline is drawn half a pixel in, from the edge of the rectangle.
    gc->SetPen(wxNullGraphicsPen);
    gc->DrawRoundedRectangle(x, y, xs, ys, radius + 0.5);
    gc->SetPen(dc.GetPen());
}

// Draws n 1px rounded outlines in color, each 1px further out and rounder than the last. With a
// graphics context, fill the ring they make up instead of stroking each.
template<typename DC>
static void DrawRoundedOutlines(DC &dc, const wxColour &color, int x, int y, int xs, int ys,
                                double radius, int n) {
    if (n <= 0) { return; }
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.SetPen(wxPen(color));
    auto *gc = dc.GetGraphicsContext();
    if (gc == nullptr || dc.AreAutomaticBoundingBoxUpdatesEnabled()) {
        loop(i, n) dc.DrawRoundedRectangle(x - i, y - i, xs + i * 2, ys + i * 2, radius + i);
        return;
    }
    // From the outer edge of the outermost outline to the inner edge of the innermost one, each
    // drawn half a pixel in from its rectangle.
    auto ring = gc->CreatePath();
    ring.AddRoundedRectangle(x - n + 1, y - n + 1, xs + n * 2 - 2, ys + n * 2 - 2,
                             radius + n - 0.5);
    ring.AddRoundedRectangle(x + 1, y + 1, xs - 2, ys - 2, max(0.0, radius - 0.5));
    gc->SetPen(wxNullGraphicsPen);
    gc->SetBrush(wxBrush(color));
    gc->FillPath(ring, wxODDEVEN_RULE);
    gc->SetPen(dc.GetPen());
    gc->SetBrush(dc.GetBrush());
}

#if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
// wxGTK's graphics context creates, lays out (itemizes, breaks and shapes) and discards a new
// PangoLayout for every string it draws, which is most of the time spent drawing a screenful of
// cells. This keeps the layouts of the most recently drawn strings instead, and draws them the
// same way wxCairoContext::DoDrawText() would.
struct TextLayoutCache {
    struct Key {
        wxString text;
        size_t font;  // Hash of the font description, underline and strikethrough.
        bool operator==(const Key &o) const { return font == o.font && text == o.text; }
    };
    struct KeyHash {
        size_t operator()(const Key &k) const {
            return std::hash<wxString>()(k.text) ^ (k.font * 0x9E3779B97F4A7C15ULL);
        }
    };
    struct Entry {
        PangoLayout *layout;
        // To tell apart fonts with the same hash.
        PangoFontDescription *font;
        bool underlined;
        bool strikethrough;
        uint64_t lastuse;
    };
    enum { max_entries = 4096 };
    unordered_map<Key, Entry, KeyHash> entries;
    uint64_t uses {0};
    float fontscale {0};
    // The context of all layouts, and the parts of the cairo context it was last updated from
    // (see UpdateContext()).
    PangoContext *context {nullptr};
    cairo_font_options_t *surfaceoptions {nullptr};
    cairo_font_options_t *options {nullptr};
    double matrix[4] {};

    static TextLayoutCache &Get() {
        // Never destroyed: Pango may be gone by the time static destructors run.
        static auto *cache = new TextLayoutCache();
        return *cache;
    }

    static void Free(Entry &e) {
        g_object_unref(e.layout);
        pango_font_description_free(e.font);
    }

    void Clear() {
        for (auto &[k, e] : entries) { Free(e); }
        entries.clear();
    }

    // Drops the least recently used half of the entries.
    void Evict() {
        vector<uint64_t> lastuses;
        lastuses.reserve(entries.size());
        for (auto &[k, e] : entries) { lastuses.push_back(e.lastuse); }
        auto mid = lastuses.begin() + lastuses.size() / 2;
        nth_element(lastuses.begin(), mid, lastuses.end());
        auto cutoff = *mid;
        for (auto it = entries.begin(); it != entries.end();) {
            if (it->second.lastuse < cutoff) {
                Free(it->second);
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Makes the context match cr, like pango_cairo_create_layout() does for every layout it
    // creates. But unlike pango_cairo_update_context(), only touches the context when that
    // changes anything: it always marks the context as changed, so every layout would be laid
    // out again.
    void UpdateContext(cairo_t *cr) {
        auto *newsurfaceoptions = cairo_font_options_create();
        cairo_surface_get_font_options(cairo_get_target(cr), newsurfaceoptions);
        auto *newoptions = cairo_font_options_create();
        cairo_get_font_options(cr, newoptions);
        cairo_matrix_t m;
        cairo_get_matrix(cr, &m);
        // Pango ignores the translation.
        double newmatrix[4] {m.xx, m.yx, m.xy, m.yy};
        if (context == nullptr) {
            context = pango_cairo_create_context(cr);
        } else if (!cairo_font_options_equal(newsurfaceoptions, surfaceoptions) ||
                   !cairo_font_options_equal(newoptions, options) ||
                   memcmp(newmatrix, matrix, sizeof(matrix)) != 0) {
            pango_cairo_update_context(cr, context);
        } else {
            cairo_font_options_destroy(newsurfaceoptions);
            cairo_font_options_destroy(newoptions);
            return;
        }
        if (surfaceoptions != nullptr) { cairo_font_options_destroy(surfaceoptions); }
        if (options != nullptr) { cairo_font_options_destroy(options); }
        surfaceoptions = newsurfaceoptions;
        options = newoptions;
        memcpy(matrix, newmatrix, sizeof(matrix));
    }

    // Draws the text like gc->DrawText() does, with the DC's font and text color.
    void Draw(wxGraphicsContext *gc, const wxFont &font, const wxColour &color,
              const wxString &text, int x, int y) {
        auto *cr = static_cast<cairo_t *>(gc->GetNativeContext());
        UpdateContext(cr);
        // The system font scaling that wxCairoContext applies to every font.
        auto *screen = gdk_screen_get_default();
        auto scale = screen != nullptr ? float(gdk_screen_get_resolution(screen) / 96.0) : 1.0f;
        if (scale != fontscale) {
            Clear();
            fontscale = scale;
        }
        auto *desc = font.GetNativeFontInfo()->description;
        auto underlined = font.GetUnderlined();
        auto strikethrough = font.GetStrikethrough();
        Key key {text, pango_font_description_hash(desc) ^ (underlined ? 1U << 30 : 0U) ^
                           (strikethrough ? 1U << 31 : 0U)};
        auto it = entries.find(key);
        if (it != entries.end() && (!pango_font_description_equal(it->second.font, desc) ||
                                    it->second.underlined != underlined ||
                                    it->second.strikethrough != strikethrough)) {
            Free(it->second);
            entries.erase(it);
            it = entries.end();
        }
        if (it == entries.end()) {
            if (entries.size() >= max_entries) { Evict(); }
            auto *layout = pango_layout_new(context);
            pango_layout_set_font_description(
                layout, (scale == 1.0f ? font : font.Scaled(scale)).GetNativeFontInfo()->description);
            auto utf8 = text.utf8_str();
            pango_layout_set_text(layout, utf8, static_cast<int>(utf8.length()));
            font.GTKSetPangoAttrs(layout);
            it = entries
                     .emplace(std::move(key), Entry {layout, pango_font_description_copy(desc),
                                                     underlined, strikethrough, 0})
                     .first;
        }
        it->second.lastuse = ++uses;
        cairo_set_source_rgba(cr, color.Red() / 255.0, color.Green() / 255.0,
                              color.Blue() / 255.0, color.Alpha() / 255.0);
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, it->second.layout);
    }
};
#endif

// Same as dc.DrawText(). But wxGTK's DrawText() first lays out and measures the text with Pango,
// only to update the DC's bounding box and to mirror the text in right-to-left layouts, and then
// lays it out a second time to draw it. Where neither applies, draw it with the DC's graphics
// context directly, which lays it out only once, and with wxGTK 3 reuses the layout of an
// earlier call with the same text and font (see TextLayoutCache).
template<typename DC> static void DrawText(DC &dc, const wxString &text, int x, int y) {
    auto *gc = dc.GetGraphicsContext();
    if (gc != nullptr && !dc.AreAutomaticBoundingBoxUpdatesEnabled() &&
        dc.GetLayoutDirection() != wxLayout_RightToLeft &&
        dc.GetBackgroundMode() == wxBRUSHSTYLE_TRANSPARENT) {
        #if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
            if (!text.empty() && dc.GetFont().IsOk()) {
                TextLayoutCache::Get().Draw(gc, dc.GetFont(), dc.GetTextForeground(), text, x, y);
                return;
            }
        #endif
        gc->DrawText(text, x, y);
    } else {
        dc.DrawText(text, x, y);
    }
}

// What a paint event has to repaint. wxGTK 3 only tells the box around it, but the clipping of the
// cairo context it paints with still has the rectangles.
template<typename DC> static wxRegion UpdateRegion(DC &dc, const wxWindow *window) {
    #if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
        wxRegion region;
        if (auto *gc = dc.GetGraphicsContext(); gc != nullptr) {
            auto *rects =
                cairo_copy_clip_rectangle_list(static_cast<cairo_t *>(gc->GetNativeContext()));
            if (rects->status == CAIRO_STATUS_SUCCESS) {
                for (auto &r : span(rects->rectangles, rects->num_rectangles)) {
                    const wxPoint topleft(floor(r.x), floor(r.y));
                    region.Union(wxRect(topleft, wxPoint(ceil(r.x + r.width) - 1,
                                                         ceil(r.y + r.height) - 1)));
                }
            }
            cairo_rectangle_list_destroy(rects);
        }
        if (!region.IsEmpty()) { return region; }
    #endif
    return window->GetUpdateRegion();
}

// What the cells (Cell, Grid, Text) draw and measure with, in their own terms rather than wx's:
// colors as drawn (LightColor() already applied), and int coordinates. Lines, shapes and text use
// the pen, brush, text color and font set last. It wraps a wx DC of the type D, so what depends
// on the kind of DC (PDF, SVG) stays as it is, and it costs no more than calling the DC itself.
template<typename D> struct Painter {
    Document *doc;
    D &dc;
    // wxSVGFileDC writes coordinates and the scale with two decimals.
    static constexpr bool svg = is_same_v<D, wxSVGFileDC>;
    static constexpr int textunits = TextUnits<D>();
    // The part of the document that is drawn, in document coordinates, right and bottom
    // exclusive: Grid::Render() skips what is outside of it.
    int left, top, right, bottom;

    Painter(Document *doc, D &dc)
        : doc(doc),
          dc(dc),
          left(doc->scrollx),
          top(doc->scrolly),
          right(doc->maxx),
          bottom(doc->maxy) {}

    // Selects the font of text at depth, relsize and stylebits. True if that's the smallest size.
    bool PickFont(int depth, int relsize, int stylebits) {
        return doc->PickFont(dc, depth, relsize, stylebits);
    }
    // Calls f with the scale that text is measured and drawn in, see TextUnits().
    template<typename F> auto InTextUnits(F f) const {
        if constexpr (textunits == 1) {
            return f();
        } else {
            double sx, sy;
            dc.GetUserScale(&sx, &sy);
            dc.SetUserScale(sx / textunits, sy / textunits);
            auto r = f();
            dc.SetUserScale(sx, sy);
            return r;
        }
    }
    static int FromTextUnits(int i) {
        return textunits == 1 ? i : wxRound(static_cast<double>(i) / textunits);
    }
    int CharHeight() {
        return FromTextUnits(InTextUnits([&] { return doc->CharHeight(dc); }));
    }
    int Ascent() const {
        return FromTextUnits(InTextUnits([&] { return dc.GetFontMetrics().ascent; }));
    }
    int TextWidth(const wxString &s) const {
        return FromTextUnits(InTextUnits([&] {
            auto w = 0;
            dc.GetTextExtent(s, &w, nullptr);
            return w;
        }));
    }
    void TextExtent(const wxString &s, int &w, int &h) const {
        auto size = InTextUnits([&] { return doc->TextExtent(dc, s); });
        w = FromTextUnits(size.x);
        h = FromTextUnits(size.y);
    }
    void Text(const wxString &s, int x, int y) {
        InTextUnits([&] {
            DrawText(dc, s, x * textunits, y * textunits);
            return 0;
        });
    }
    void TextColor(uint c) { dc.SetTextForeground(wxColour(c)); }
    void TextBackground(uint c) { dc.SetTextBackground(wxColour(c)); }
    uint TextBackground() const { return dc.GetTextBackground().GetRGB(); }

    void Pen(uint c, int width = 1, int style = LINES_SOLID) {
        wxPen pen(wxColour(c), width);
        if (style != LINES_SOLID) {
            static const wxDash dotted[] = {1, 3};
            static const wxDash dashed[] = {2, 4};
            pen.SetDashes(2, style == LINES_DOTTED ? dotted : dashed);
            pen.SetStyle(wxPENSTYLE_USER_DASH);
        }
        dc.SetPen(pen);
    }
    void NoPen() { dc.SetPen(*wxTRANSPARENT_PEN); }
    void Brush(uint c) { dc.SetBrush(wxBrush(wxColour(c))); }
    void NoBrush() { dc.SetBrush(*wxTRANSPARENT_BRUSH); }
    void Line(int x1, int y1, int x2, int y2) { dc.DrawLine(x1, y1, x2, y2); }
    static vector<wxPoint> WxPoints(int n, const Point points[]) {
        vector<wxPoint> v;
        loop(i, n) v.emplace_back(points[i].x, points[i].y);
        return v;
    }
    // Calls f with what draws smooth lines and curves with the pen and brush: GDI doesn't, so with
    // GDI+ on Windows, except on a printer.
    template<typename F> void Smooth(F f) {
        #ifdef __WXMSW__
            if (auto gc = doc->while_printing ? nullptr : GDIPlusContext(dc); gc != nullptr) {
                gc->EnableOffset();  // Lines of an odd width on whole pixels, as on GTK.
                gc->SetPen(dc.GetPen());
                gc->SetBrush(dc.GetBrush());
                f(*gc);
                return;
            }
        #endif
        f(dc);
    }
    void Lines(int n, const Point points[]) {
        Smooth([&](auto &d) {
            if constexpr (is_base_of_v<wxGraphicsContext, decay_t<decltype(d)>>) {
                vector<wxPoint2DDouble> v;
                loop(i, n) v.emplace_back(points[i].x, points[i].y);
                d.StrokeLines(n, v.data());
            } else {
                d.DrawLines(n, WxPoints(n, points).data());
            }
        });
    }
    void Polygon(int n, const Point points[]) { dc.DrawPolygon(n, WxPoints(n, points).data()); }
    void Rect(int x, int y, int w, int h) { dc.DrawRectangle(x, y, w, h); }
    void RoundedRect(int x, int y, int w, int h, double r) {
        dc.DrawRoundedRectangle(x, y, w, h, r);
    }
    void Ellipse(int x, int y, int w, int h) {
        Smooth([&](auto &d) { d.DrawEllipse(x, y, w, h); });
    }

    // These set the pen and brush themselves.
    void FillRect(uint c, int x, int y, int w, int h, bool outline = false) {
        DrawRectangle(dc, c, x, y, w, h, outline);
    }
    void FillRoundedRect(uint c, int x, int y, int w, int h, double r) {
        DrawRoundedRectangle(dc, wxColour(c), x, y, w, h, r);
    }
    void RoundedOutlines(uint c, int x, int y, int w, int h, double r, int n) {
        DrawRoundedOutlines(dc, wxColour(c), x, y, w, h, r, n);
    }

    // What a cell shows before its text: the icon of its folded grid at text size foldsize, unless
    // 0, or else its image, if any.
    wxBitmap *Picture(Image *image, int foldsize) const {
        return foldsize != 0      ? sys->frame->GetFoldIcon(foldsize)
               : image != nullptr ? &sys->Display(*image)
                                  : nullptr;
    }
    // A PDF is laid out for a display that isn't scaled.
    double PictureScale() const { return doc->while_exporting_pdf ? 1 / sys->dipscale : 1; }
    void PictureSize(Image *image, int foldsize, int &xs, int &ys) const {
        treesheets::System::ImageSize(Picture(image, foldsize), xs, ys);
        xs = static_cast<int>(ceil(xs * PictureScale()));
        ys = static_cast<int>(ceil(ys * PictureScale()));
    }
    void DrawPicture(Image *image, int foldsize, int x, int y) {
        const auto scaled = doc->while_exporting_pdf || doc->while_printing;
        // A PDF or SVG may be zoomed in, and a printer has more pixels than the display.
        auto bm = !scaled && !svg ? *Picture(image, foldsize)
                  : foldsize != 0 ? *sys->frame->GetFoldIcon(foldsize, 8)
                                  : sys->Original(*image);
        if (scaled) {
            bm.SetScaleFactor(bm.GetScaleFactor() / PictureScale());
            treesheets::System::DrawScaled(dc, bm, x, y);
        } else {
            dc.DrawBitmap(bm, x, y);
        }
    }
    // Where text is typed, for the input method: the text cursor or the selected range.
    void HintIME(int x, int y, int h, int stylebits) { HintIMELocation(doc, x, y, h, stylebits); }
    // The bend at x, y where the line from a cell goes up (or down) and turns right to a child.
    void Bend(int x, int y, bool up) {
        const int from = up ? y + 8 : y, to = up ? y : y + 7;
        const wxPoint points[] = {{x, from}, {x, up ? to + 4 : to - 4}, {x + 4, to}, {x + 8, to}};
        #ifdef __WXMSW__
            // GDI doesn't smooth curves.
            if (auto gc = doc->while_printing ? nullptr : GDIPlusContext(dc); gc != nullptr) {
                double sx, sy;
                dc.GetUserScale(&sx, &sy);
                gc->Translate(0.5 / sx, 0.5 / sy);  // GDI draws lines on the centers of pixels.
                gc->SetPen(dc.GetPen());
                auto path = gc->CreatePath();
                path.MoveToPoint(points[0]);
                path.AddCurveToPoint(points[1], points[2], points[3]);
                gc->StrokePath(path);
                return;
            }
        #endif
        dc.DrawSpline(WXSIZEOF(points), points);
    }

    void GetScale(double &x, double &y) const { dc.GetUserScale(&x, &y); }
    void SetScale(double x, double y) { dc.SetUserScale(x, y); }
};

struct DropTarget : wxDropTarget {
    DropTarget(wxDataObject *data) : wxDropTarget(data) {};

    wxDragResult OnDragOver(wxCoord x, wxCoord y, wxDragResult def) override {
        auto *canvas = sys->frame->GetCurrentTab();
        wxInfoDC dc(canvas);
        canvas->doc->UpdateHover(dc, x, y);
        return canvas->doc->hover.grid ? wxDragCopy : wxDragNone;
    }

    bool OnDrop(wxCoord x, wxCoord y) override {
        return sys->frame->GetCurrentTab()->doc->hover.grid != nullptr;
    }
    wxDragResult OnData(wxCoord x, wxCoord y, wxDragResult def) override {
        GetData();
        auto *canvas = sys->frame->GetCurrentTab();
        auto *doc = canvas->doc.get();
        wxInfoDC dc(canvas);
        doc->UpdateHover(dc, x, y);
        if (!doc->hover.grid) { return wxDragNone; }
        // Unlike a click, which there could drag the selection's knob, open a note, tick a
        // checkbox or unfold a grid instead.
        doc->ClearMultiSel();
        doc->SelectHover();
        doc->Drop();
        doc->UpdateLayout();
        canvas->Refresh();
        return wxDragCopy;
    }
};

struct ThreeChoiceDialog : public wxDialog {
    ThreeChoiceDialog(wxWindow *parent, const wxString &title, const wxString &msg,
                      const wxString &ch1, const wxString &ch2, const wxString &ch3)
        : wxDialog(parent, wxID_ANY, title) {
        auto *bsv = new wxBoxSizer(wxVERTICAL);
        bsv->Add(new wxStaticText(this, -1, msg), 0, wxALL, 5);
        auto *bsb = new wxBoxSizer(wxHORIZONTAL);
        auto *first = new wxButton(this, 0, ch1);
        bsb->Add(first, 0, wxALL, 5);
        bsb->AddStretchSpacer(1);
        bsb->Add(new wxButton(this, 1, ch2), 0, wxALL, 5);
        bsb->AddStretchSpacer(1);
        bsb->Add(new wxButton(this, 2, ch3), 0, wxALL, 5);
        bsv->Add(bsb, 1, wxEXPAND);
        SetSizer(bsv);
        bsv->SetSizeHints(this);
        // Without a default button, Windows takes the one with id 1 (IDOK), e.g. for the
        // "Snap To" mouse setting. Escape chooses the last choice like a click on it.
        first->SetDefault();
        first->SetFocus();
        SetEscapeId(2);

        Bind(wxEVT_BUTTON, [this](wxCommandEvent &ce) { EndModal(ce.GetId()); }, wxID_ANY);
    }
    int Run() { return ShowModal(); }
};

// Asks for the number of rows and columns of a new grid. The columns follow the rows, so that
// a square grid only needs one number, until the user changes the columns.
struct GridSizeDialog : public wxDialog {
    wxSpinCtrl *rows {nullptr};
    wxSpinCtrl *columns {nullptr};
    bool columnschanged {false};
    bool syncing {false};

    GridSizeDialog(wxWindow *parent, const wxString &title, const wxString &message, int size,
                   int maxsize)
        : wxDialog(parent, wxID_ANY, title) {
        rows = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                              wxSP_ARROW_KEYS, 1, maxsize, size);
        columns = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                 wxSP_ARROW_KEYS, 1, maxsize, size);
        auto *grid = new wxFlexGridSizer(2, wxSize(10, 5));
        grid->Add(new wxStaticText(this, wxID_ANY, _("Rows:")), 0, wxALIGN_CENTER_VERTICAL);
        grid->Add(rows);
        grid->Add(new wxStaticText(this, wxID_ANY, _("Columns:")), 0, wxALIGN_CENTER_VERTICAL);
        grid->Add(columns);
        auto *sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new wxStaticText(this, wxID_ANY, message), 0, wxALL, 10);
        sizer->Add(grid, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);
        sizer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
        SetSizerAndFit(sizer);

        // Typing only sends text events, whose value the control doesn't have yet.
        auto onrows = [this](const wxString &text) {
            long n = 0;
            if (columnschanged || !text.ToLong(&n) || n < 1 || n > rows->GetMax()) { return; }
            syncing = true;
            columns->SetValue(static_cast<int>(n));
            syncing = false;
        };
        rows->Bind(wxEVT_TEXT, [=](wxCommandEvent &ce) { onrows(ce.GetString()); });
        rows->Bind(wxEVT_SPINCTRL, [=](wxSpinEvent &se) {
            onrows(wxString::Format("%d", se.GetPosition()));
        });
        auto oncolumns = [this](wxCommandEvent &) {
            if (!syncing) { columnschanged = true; }
        };
        columns->Bind(wxEVT_TEXT, oncolumns);
        columns->Bind(wxEVT_SPINCTRL, oncolumns);

        rows->SetFocus();
        rows->SetSelection(-1, -1);
    }
};

// Shows the menus as a tree with the key of each item, and changes the keys of those that can have
// one (see TSFrame::SetKey()).
struct KeyBindingDialog : wxDialog {
    wxTreeListCtrl *tree {nullptr};
    vector<pair<wxTreeListItem, const wxMenuItem *>> items;  // Whose keys can be changed.

    KeyBindingDialog(wxWindow *parent)
        : wxDialog(parent, wxID_ANY, _("Key binding"), wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
        tree = new wxTreeListCtrl(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(650, 600)));
        tree->AppendColumn(_("Menu item"), FromDIP(430));
        tree->AppendColumn(_("Key binding"), FromDIP(180));
        const auto *menubar = sys->frame->GetMenuBar();
        loop(i, static_cast<int>(menubar->GetMenuCount())) {
            AddMenu(tree->GetRootItem(), menubar->GetMenuLabelText(i), menubar->GetMenu(i));
        }
        ShowKeys();
        auto *sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new wxStaticText(this, wxID_ANY,
                                    _("Please pick a menu item to change the key binding for")),
                   0, wxALL, 10);
        sizer->Add(tree, 1, wxEXPAND | wxLEFT | wxRIGHT, 10);
        auto *edit = new wxButton(this, wxID_EDIT);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->Add(edit);
        buttons->AddStretchSpacer();
        buttons->Add(new wxButton(this, wxID_CLOSE));
        sizer->Add(buttons, 0, wxEXPAND | wxALL, 10);
        SetSizerAndFit(sizer);
        edit->SetDefault();
        SetEscapeId(wxID_CLOSE);
        Centre();
        tree->Select(tree->GetFirstItem());
        tree->SetFocus();

        edit->Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent &ue) {
            ue.Enable(GetMenuItem() != nullptr);
        });
        edit->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { ChangeKey(); });
        tree->Bind(wxEVT_TREELIST_ITEM_ACTIVATED, [this](wxTreeListEvent &) { ChangeKey(); });
    }

    void AddMenu(wxTreeListItem parent, const wxString &label, const wxMenu *menu) {
        auto node = tree->AppendItem(parent, label);
        for (const auto *mi : menu->GetMenuItems()) {
            if (mi->IsSubMenu()) {
                AddMenu(node, mi->GetItemLabelText(), mi->GetSubMenu());
            } else if (mi->IsSeparator()) {
                tree->AppendItem(node, wxString(wxUniChar(0x2500), 20));
            } else {
                auto item = tree->AppendItem(node, mi->GetItemLabelText());
                if (sys->frame->menustrings.contains(mi->GetItemLabel().BeforeFirst('\t'))) {
                    items.emplace_back(item, mi);
                }
            }
        }
        tree->Expand(node);
    }

    void ShowKeys() {
        for (auto &[item, mi] : items) {
            tree->SetItemText(item, 1, mi->GetItemLabel().AfterFirst('\t'));
        }
    }

    // The selected item, if its key can be changed.
    const wxMenuItem *GetMenuItem() const {
        auto selected = tree->GetSelection();
        for (auto &[item, mi] : items) {
            if (item == selected) { return mi; }
        }
        return nullptr;
    }

    // Puts key into its usual form, and returns whether it can be used in a menu.
    static bool ParseKey(wxString &key, wxAcceleratorEntry &accel) {
        if (!accel.FromString(key)) { return false; }
        // wxWidgets skips modifiers it doesn't know. The last character can be the key + or -.
        auto modifiers = key.Left(key.length() - 1);
        if (modifiers.Freq('+') + modifiers.Freq('-') !=
            std::bitset<32>(accel.GetFlags()).count()) {
            return false;
        }
        // Without CTRL or ALT, it is needed for typing.
        auto code = accel.GetKeyCode();
        if (!(accel.GetFlags() & ~wxACCEL_SHIFT) && code >= WXK_SPACE && code != WXK_DELETE &&
            code < WXK_START) {
            return false;
        }
        key = accel.ToRawString().Upper();
        // GTK removes keys it doesn't support from the label.
        wxMenu menu;
        return menu.Append(wxID_ANY, "-\t" + key)->GetItemLabel().Contains("\t");
    }

    void ChangeKey() {
        const auto *mi = GetMenuItem();
        if (mi == nullptr) { return; }
        wxString key;
        auto name = mi->GetItemLabel().BeforeFirst('\t', &key);
        for (;;) {
            wxTextEntryDialog textentry(this, _("Please enter the new key binding string"),
                                        _("Key binding"), key);
            if (textentry.ShowModal() != wxID_OK) { return; }
            key = textentry.GetValue().Trim().Trim(false);
            if (key.IsEmpty()) { break; }
            wxAcceleratorEntry accel;
            if (!ParseKey(key, accel)) {
                wxMessageBox(wxString::Format(_("%s can't be used as key binding. Possible are for "
                                                "example F9, CTRL+K or SHIFT+ALT+HOME."),
                                              key),
                             _("Key binding"), wxOK | wxICON_WARNING, this);
                continue;
            }
            auto others = sys->frame->FindKey(accel, mi->GetId());
            if (others.empty()) { break; }
            auto message = wxString::Format(_("%s is already used for \"%s\"."), key,
                                            others[0].first->GetItemLabelText());
            if (std::any_of(others.begin(), others.end(), [](auto &o) { return !o.second; })) {
                wxMessageBox(message, _("Key binding"), wxOK | wxICON_WARNING, this);
                continue;
            }
            auto choice = ThreeChoiceDialog(
                              this, _("Key binding"), message, _("Choose another key binding"),
                              wxString::Format(_("Use it for \"%s\""),
                                               wxControl::EscapeMnemonics(mi->GetItemLabelText())),
                              _("Cancel"))
                              .Run();
            if (choice == 0) { continue; }
            if (choice != 1) { return; }
            for (auto &[other, changeable] : others) {
                sys->frame->SetKey(other->GetItemLabel().BeforeFirst('\t'), "");
            }
            break;
        }
        sys->frame->SetKey(name, key);
        ShowKeys();
    }
};

struct DateTimeRangeDialog : public wxDialog {
    wxStaticText introtext {this, wxID_ANY, _("Please select the datetime range.")};
    wxStaticText starttext {this, wxID_ANY, _("Start date and time")};
    wxDatePickerCtrl startdate {this, wxID_ANY};
    wxTimePickerCtrl starttime {this, wxID_ANY};
    wxStaticText endtext {this, wxID_ANY, _("End date and time")};
    wxDatePickerCtrl enddate {this, wxID_ANY};
    wxTimePickerCtrl endtime {this, wxID_ANY};
    wxButton okbtn {this, wxID_OK, _("Filter")};
    wxButton cancelbtn {this, wxID_CANCEL, _("Cancel")};
    wxDateTime begin;
    wxDateTime end;
    // Remembers the last chosen range across dialog instances so reopening starts
    // from where the user left off instead of resetting to "now".
    static inline wxDateTime lastbegin;
    static inline wxDateTime lastend;
    DateTimeRangeDialog(wxWindow *parent) : wxDialog(parent, wxID_ANY, _("Date and time range")) {
        if (lastbegin.IsValid() && lastend.IsValid()) {
            startdate.SetValue(lastbegin);
            starttime.SetValue(lastbegin);
            enddate.SetValue(lastend);
            endtime.SetValue(lastend);
        }
        // Lays out two controls side by side, e.g. a date picker next to its time picker.
        auto MakePairSizer = [](wxWindow *first, wxWindow *second) {
            auto *sizer = new wxFlexGridSizer(2, wxSize(5, 5));
            sizer->Add(first, 0, wxALL, 5);
            sizer->Add(second, 0, wxALL, 5);
            return sizer;
        };

        auto *topsizer = new wxFlexGridSizer(1);
        topsizer->Add(&introtext, 0, wxALL, 5);
        topsizer->Add(&starttext, 0, wxALL, 5);
        topsizer->Add(MakePairSizer(&startdate, &starttime), wxSizerFlags(1));
        topsizer->Add(&endtext, 0, wxALL, 5);
        topsizer->Add(MakePairSizer(&enddate, &endtime), wxSizerFlags(1));
        topsizer->Add(MakePairSizer(&okbtn, &cancelbtn), wxSizerFlags(1));
        SetSizerAndFit(topsizer);
        topsizer->SetSizeHints(this);

        Bind(wxEVT_BUTTON, &DateTimeRangeDialog::OnButton, this, wxID_ANY);
    }
    void OnButton(wxCommandEvent &ce) {
        if (ce.GetId() == wxID_OK) {
            auto CombineDateAndTime = [](wxDatePickerCtrl &date, wxTimePickerCtrl &time) {
                int hour = 0;
                int min = 0;
                int sec = 0;
                time.GetTime(&hour, &min, &sec);
                return date.GetValue().Add(wxTimeSpan(hour, min, sec));
            };
            begin = CombineDateAndTime(startdate, starttime);
            end = CombineDateAndTime(enddate, endtime);
            lastbegin = begin;
            lastend = end;
        }
        EndModal(ce.GetId());
    }
    int Run() { return ShowModal(); }
};

// The list of a color or image dropdown. A click on the current value applies it, the button
// opens the list.
struct DropdownPopup : wxVListBoxComboPopup {
    DropdownPopup(wxWindow *combo) {
        combo->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &me) {
            if (m_combo->IsPopupShown() || !m_combo->GetTextRect().Contains(me.GetPosition())) {
                me.Skip();
                return;
            }
            Apply();
            sys->frame->ReFocus();
        });
    }

    virtual void Apply() = 0;
    void OnComboDoubleClick() override {}

    #ifdef __WXMSW__
        // Keys go to the menu accelerators of the frame first on Windows, even with the list
        // focused. Navigating it with the cursor keys, Page Up/Down, Home/End, Return and Escape
        // would then act on the document instead, so keep all keys for the list.
        bool MSWShouldPreProcessMessage(WXMSG *msg) override {
            return msg->message != WM_KEYDOWN &&
                   wxVListBoxComboPopup::MSWShouldPreProcessMessage(msg);
        }
    #endif
};

struct ColorPopup : DropdownPopup {
    using DropdownPopup::DropdownPopup;

    void Apply() override {
        sys->frame->GetCurrentTab()->doc->ColorChange(m_combo->GetId(), GetSelection());
    }
};

struct ColorDropdown : wxOwnerDrawnComboBox {
    ColorDropdown(wxWindow *parent, wxWindowID id, int sel) {
        wxArrayString as;
        as.Add("", celltextcolors.size());
        Create(parent, id, "", wxDefaultPosition, FromDIP(wxSize(44, 22)), as,
               wxCB_READONLY | wxCC_SPECIAL_DCLICK);
        SetPopupControl(new ColorPopup(this));
        SetSelection(sel);
        SetPopupMaxHeight(wxDisplay().GetGeometry().GetHeight() * 3 / 4);
    }

    wxCoord OnMeasureItem(size_t item) const override { return FromDIP(22); }
    wxCoord OnMeasureItemWidth(size_t item) const override { return FromDIP(40); }

    void OnDrawBackground(wxDC &dc, const wxRect &rect, int item, int flags) const override {
        DrawRectangle(
            dc,
            LightColor((flags & wxODCB_PAINTING_SELECTED) && !(flags & wxODCB_PAINTING_CONTROL)
                           ? 0xA9A9A9
                           : 0xFFFFFF),
            rect.x, rect.y, rect.width, rect.height);
    }

    void OnDrawItem(wxDC &dc, const wxRect &rect, int item, int flags) const override {
        DrawRectangle(dc,
                      LightColor(item == CUSTOMCOLORIDX ? sys->customcolor : celltextcolors[item]),
                      rect.x + 1, rect.y + 1, rect.width - 2, rect.height - 2);
        if (item == CUSTOMCOLORIDX) {
            dc.SetTextForeground(sys->rubberbandcolor);
            dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL,
                              false, ""));
            dc.DrawText(_("Custom"), rect.x + 1, rect.y + 1);
        }
    }
};

static uint PickColor(wxWindow *parent, uint defaultcolor) {
    auto color = wxGetColourFromUser(parent, wxColour(defaultcolor));
    if (color.IsOk()) { return (color.Blue() << 16) + (color.Green() << 8) + color.Red(); }
    return -1;
}

// The color settings of System::ColorSettings(), set with Apply().
struct ColorsDialog : wxDialog {
    vector<System::ColorSetting> settings {System::ColorSettings()};
    vector<wxColourPickerCtrl *> pickers;

    ColorsDialog(wxWindow *parent) : wxDialog(parent, wxID_ANY, _("Colors")) {
        auto *grid = new wxFlexGridSizer(2, wxSize(10, 5));
        for (const auto &cs : settings) {
            grid->Add(new wxStaticText(this, wxID_ANY, cs.label), 0, wxALIGN_CENTER_VERTICAL);
            pickers.push_back(
                new wxColourPickerCtrl(this, wxID_ANY, wxColour(sys.get()->*cs.color)));
            grid->Add(pickers.back());
        }
        auto *defaults = new wxButton(this, wxID_ANY, _("&Defaults"));
        defaults->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            loopv(i, settings) pickers[i]->SetColour(wxColour(settings[i].def));
        });
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->Add(defaults, 0, wxALIGN_CENTER_VERTICAL);
        buttons->AddStretchSpacer();
        buttons->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL));
        auto *sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(grid, 0, wxALL, 10);
        sizer->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
        SetSizerAndFit(sizer);
    }

    void Apply() {
        loopv(i, settings) {
            sys->cfg->Write(settings[i].key,
                            sys.get()->*settings[i].color = pickers[i]->GetColour().GetRGB());
        }
    }
};

static const EmbeddedFile *FindEmbeddedFile(std::span<const EmbeddedFile> files,
                                             const wxString &name) {
    for (const auto &file : files) {
        if (name == file.name) { return &file; }
    }
    return nullptr;
}

// Images compiled into the executable from TS/images, by their path relative to it.
static const EmbeddedFile *GetEmbeddedImage(const wxString &name) {
    return FindEmbeddedFile(embedded_images, name);
}

// The tutorials and operation references compiled into the executable from TS/examples, for when
// the file at path (from GetDocPath()) is not installed.
static const EmbeddedFile *GetEmbeddedExample(wxString path) {
    path.Replace("\\", "/");
    for (const auto &file : embedded_examples) {
        if (("/" + path).EndsWith(wxString("/") + file.name)) { return &file; }
    }
    return nullptr;
}

static wxBitmap LoadEmbeddedBitmap(const wxString &name) {
    auto *image = GetEmbeddedImage(name);
    return image != nullptr ? wxBitmap::NewFromPNGData(image->data, image->size) : wxNullBitmap;
}

static wxBitmapBundle LoadEmbeddedSVG(const wxString &name, const wxSize &size) {
    auto *image = GetEmbeddedImage(name);
    return image != nullptr ? wxBitmapBundle::FromSVG(image->data, image->size, size)
                            : wxBitmapBundle();
}

// Loads the translations compiled into the executable from TS/translations/<language>/<domain>.mo,
// and those of wxWidgets (domain wxstd) if they are embedded too, else the installed ones.
struct EmbeddedTranslationsLoader : wxFileTranslationsLoader {
    static constexpr std::span<const EmbeddedFile> catalogs[] = {
        embedded_translations,
        #ifdef TREESHEETS_EMBED_WXTRANSLATIONS
            embedded_wxtranslations,
        #endif
    };

    wxMsgCatalog *LoadCatalog(const wxString &domain, const wxString &lang) override {
        for (auto files : catalogs) {
            if (auto *file = FindEmbeddedFile(files, lang + "/" + domain + ".mo")) {
                return wxMsgCatalog::CreateFromData(
                    wxCharBuffer::CreateNonOwned(reinterpret_cast<const char *>(file->data),
                                                 file->size),
                    domain);
            }
        }
        return domain.StartsWith("wxstd") ? wxFileTranslationsLoader::LoadCatalog(domain, lang)
                                          : nullptr;
    }

    wxArrayString GetAvailableTranslations(const wxString &domain) const override {
        wxArrayString langs;
        for (auto files : catalogs) {
            for (const auto &file : files) {
                wxString name = file.name;
                if (name.AfterFirst('/') == domain + ".mo") { langs.Add(name.BeforeFirst('/')); }
            }
        }
        if (langs.empty() && domain.StartsWith("wxstd")) {
            return wxFileTranslationsLoader::GetAvailableTranslations(domain);
        }
        return langs;
    }
};

#define dd_icon_res_scale 3.0

struct ImagePopup : DropdownPopup {
    using DropdownPopup::DropdownPopup;

    void Apply() override {
        if (auto *image = GetEmbeddedImage(GetString(GetSelection()))) {
            sys->frame->GetCurrentTab()->doc->ImageChange(*image, dd_icon_res_scale);
        }
    }
};

struct ImageDropdown : wxOwnerDrawnComboBox {
    struct BitmapCacheKey {
        int item;
        int width;
        int height;

        bool operator==(const BitmapCacheKey &other) const {
            return item == other.item && width == other.width && height == other.height;
        }
    };

    struct BitmapCacheHash {
        std::size_t operator()(const BitmapCacheKey &key) const {
            return static_cast<std::size_t>(
                FNV1A64(reinterpret_cast<const uint8_t *>(&key), sizeof(BitmapCacheKey)));
        }
    };

    vector<unique_ptr<wxBitmap>> bitmaps_display;
    wxArrayString filenames;
    const int image_space = 22;
    mutable std::unordered_map<BitmapCacheKey, wxBitmap, BitmapCacheHash> scaled_bitmap_cache;

    ImageDropdown(wxWindow *parent, const wxString &directory) {
        FillBitmapVector(directory);
        Create(parent, A_DDIMAGE, "", wxDefaultPosition,
               FromDIP(wxSize(image_space * 2, image_space)), filenames,
               wxCB_READONLY | wxCC_SPECIAL_DCLICK);
        SetPopupControl(new ImagePopup(this));
        SetSelection(0);
        SetPopupMaxHeight(wxDisplay().GetGeometry().GetHeight() * 3 / 4);
    }

    wxCoord OnMeasureItem(size_t item) const override { return FromDIP(image_space); }
    wxCoord OnMeasureItemWidth(size_t item) const override { return FromDIP(image_space); }

    void OnDrawBackground(wxDC &dc, const wxRect &rect, int item, int flags) const override {
        DrawRectangle(
            dc,
            LightColor((flags & wxODCB_PAINTING_SELECTED) && !(flags & wxODCB_PAINTING_CONTROL)
                           ? 0xA9A9A9
                           : 0xFFFFFF),
            rect.x, rect.y, rect.width, rect.height, true);
    }

    void OnDrawItem(wxDC &dc, const wxRect &rect, int item, int flags) const override {
        BitmapCacheKey key {item, rect.width, rect.height};
        auto it = scaled_bitmap_cache.find(key);
        if (it == scaled_bitmap_cache.end()) {
            auto *bitmap = bitmaps_display[item].get();
            auto scale = min((static_cast<double>(rect.height) - FromDIP(6)) / bitmap->GetHeight(),
                             (static_cast<double>(rect.width) - FromDIP(6)) / bitmap->GetWidth());
            wxBitmap scaled_bitmap;
            ScaleBitmap(*bitmap, scale, scaled_bitmap);
            it = scaled_bitmap_cache.emplace(key, scaled_bitmap).first;
        }
        dc.DrawBitmap(it->second, rect.x + FromDIP(3), rect.y + FromDIP(3));
    }

    void FillBitmapVector(const wxString &directory) {
        bitmaps_display.clear();
        filenames.clear();
        scaled_bitmap_cache.clear();
        for (const auto &image : embedded_images) {
            wxString name = image.name;
            if (!name.StartsWith(directory) || !name.EndsWith(".png")) { continue; }
            auto bitmap = make_unique<wxBitmap>(wxBitmap::NewFromPNGData(image.data, image.size));
            if (bitmap->IsOk()) {
                bitmaps_display.push_back(std::move(bitmap));
                filenames.Add(name);
            }
        }
    }
};

// To at least a pixel: wx doesn't scale to nothing, and gives no bitmap at all.
static void ScaleBitmap(const wxBitmap &source, double scale, wxBitmap &destination) {
    destination = wxBitmap(source.ConvertToImage().Scale(
        max(1, static_cast<int>(source.GetWidth() * scale)),
        max(1, static_cast<int>(source.GetHeight() * scale)), wxIMAGE_QUALITY_HIGH));
}

static vector<uint8_t> ConvertWxImageToBuffer(const wxImage &image, wxBitmapType bitmaptype) {
    wxMemoryOutputStream imageoutputstream(nullptr, 0);
    image.SaveFile(imageoutputstream, bitmaptype);
    auto size = imageoutputstream.TellO();
    vector<uint8_t> buffer(size);
    imageoutputstream.CopyTo(buffer.data(), size);
    return buffer;
}

static wxImage ConvertBufferToWxImage(const vector<uint8_t> &buffer, wxBitmapType bitmaptype) {
    wxMemoryInputStream imageinputstream(buffer.data(), buffer.size());
    wxImage image(imageinputstream, bitmaptype);
    if (!image.IsOk()) {
        int size = 32;
        image.Create(size, size, false);
        image.SetRGB(wxRect(0, 0, size, size), 0xFF, 0, 0);
        // Set to red to indicate error.
    }
    return image;
}

static wxBitmap ConvertBufferToWxBitmap(const vector<uint8_t> &buffer, wxBitmapType bmt) {
    auto image = ConvertBufferToWxImage(buffer, bmt);
    wxBitmap bitmap(image, 32);
    return bitmap;
}

static void GetFilesFromUser(wxArrayString &filenames, wxWindow *parent, const wxString &title,
                             const wxString &filter, const wxString &defaultdir = "") {
    wxFileDialog filedialog(parent, title, defaultdir, "", filter,
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_CHANGE_DIR | wxFD_MULTIPLE);
    if (filedialog.ShowModal() == wxID_OK) { filedialog.GetPaths(filenames); }
}

static void HintIMELocation(Document *doc, int bx, int by, int bh, int stylebits) {
    int scrollx, scrolly;
    doc->canvas->GetViewStart(&scrollx, &scrolly);
    doc->canvas->UpdateInputMethodCursorRect(
        wxRect(doc->centerx + bx * doc->currentviewscale - scrollx,
               doc->centery + by * doc->currentviewscale - scrolly, 1,
               max(1, static_cast<int>(bh * doc->currentviewscale))));
    #ifdef __WXMSW__
        // wx positions the input method windows, but leaves the composition in the system font.
        HWND hwnd = doc->canvas->GetHandle();
        if (hwnd == 0) return;
        if (HIMC himc = ImmGetContext(hwnd)) {
            LOGFONT lf = {.lfHeight = static_cast<LONG>(-bh * doc->currentviewscale),
                          .lfWeight = stylebits & STYLE_BOLD ? FW_BOLD : FW_REGULAR,
                          .lfItalic = static_cast<BYTE>(stylebits & STYLE_ITALIC),
                          .lfUnderline = static_cast<BYTE>(stylebits & STYLE_UNDERLINE),
                          .lfStrikeOut = static_cast<BYTE>(stylebits & STYLE_STRIKETHRU),
                          .lfCharSet = DEFAULT_CHARSET,
                          .lfPitchAndFamily = static_cast<BYTE>(stylebits & STYLE_FIXED
                                                                    ? FIXED_PITCH | FF_MODERN
                                                                    : VARIABLE_PITCH | FF_SWISS)};
            const auto &face = stylebits & STYLE_FIXED ? sys->defaultfixedfont : sys->defaultfont;
            wxStrlcpy(lf.lfFaceName, face.wc_str(), LF_FACESIZE);
            ImmSetCompositionFont(himc, &lf);
            ImmReleaseContext(hwnd, himc);
        }
    #endif
}
