struct Grid {
    // owning cell.
    Cell *cell;
    // subcells
    vector<unique_ptr<Cell>> cells;
    // widths for each column
    vector<int> colwidths;
    // The max cell width/height per column/row, as of the last full Layout(). Used by
    // Document::FastRelayoutAfterEdit() to tell, in O(1), whether a single edited
    // cell's new size still fits within its existing column/row -- if so, nothing
    // else in the grid could have moved and the full O(cells) Layout() rescan below
    // can be skipped. Only ever written here (Layout() always keeps it current);
    // readers must check its size against xs/ys since it starts empty.
    vector<int> colmaxcache;
    vector<int> rowmaxcache;
    // The offset (ox/oy) of each column/row, as of the last full Layout(), which gives every
    // cell in a column/row the same offset and size. Together with colmaxcache/rowmaxcache
    // this lets Render() and FindXY() binary search the few columns/rows that overlap a
    // region, instead of testing every cell in the grid. See HasCachedGeometry().
    vector<int> coloffsets;
    vector<int> rowoffsets;
    // Where the grid starts and ends in its cell, as of the last Layout(), and how far its cells
    // have been moved right and down since then by the alignment of the cell (see
    // Cell::AlignContent()).
    int start {0};
    int extent {0};
    int alignshift {0};
    int alignshifty {0};
    // xsize, ysize
    int xs;
    int ys;
    int view_margin {0};
    int view_grid_outer_spacing {0};
    int user_grid_outer_spacing {g_usergridouterspacing_default};
    int cell_margin {0};
    int bordercolor {g_bordercolor_default};
    bool horiz {false};
    bool tinyborder {false};
    bool folded {false};

    unique_ptr<Cell> &C(int x, int y) {
        ASSERT(x >= 0 && y >= 0 && x < xs && y < ys);
        return cells[x + y * xs];
    }

    Cell *C(int x, int y) const {
        ASSERT(x >= 0 && y >= 0 && x < xs && y < ys);
        return cells[x + y * xs].get();
    }

    #define foreachcell(c)                \
        for (int y = 0; y < ys; y++)      \
            for (int x = 0; x < xs; x++)  \
                for (bool _f = true; _f;) \
                    for (unique_ptr<Cell> &c = C(x, y); _f; _f = false)

    #define foreachcellconst(c)           \
        for (int y = 0; y < ys; y++)      \
            for (int x = 0; x < xs; x++)  \
                for (bool _f = true; _f;) \
                    for (Cell *c = C(x, y); _f; _f = false)

    #define foreachcellrev(c)                 \
        for (int y = ys - 1; y >= 0; y--)     \
            for (int x = xs - 1; x >= 0; x--) \
                for (bool _f = true; _f;)     \
                    for (unique_ptr<Cell> &c = C(x, y); _f; _f = false)
    #define foreachcelly(c)           \
        for (int y = 0; y < ys; y++)  \
            for (bool _f = true; _f;) \
                for (unique_ptr<Cell> &c = C(0, y); _f; _f = false)
    #define foreachcellcolumn(c)          \
        for (int x = 0; x < xs; x++)      \
            for (int y = 0; y < ys; y++)  \
                for (bool _f = true; _f;) \
                    for (unique_ptr<Cell> &c = C(x, y); _f; _f = false)
    #define foreachcellinsel(c, s)                 \
        for (int y = s.y; y < s.y + s.ys; y++)     \
            for (int x = s.x; x < s.x + s.xs; x++) \
                for (bool _f = true; _f;)          \
                    for (unique_ptr<Cell> &c = C(x, y); _f; _f = false)
    #define foreachcellinselrev(c, s)                   \
        for (int y = s.y + s.ys - 1; y >= s.y; y--)     \
            for (int x = s.x + s.xs - 1; x >= s.x; x--) \
                for (bool _f = true; _f;)               \
                    for (unique_ptr<Cell> &c = C(x, y); _f; _f = false)
    #define foreachcellingrid(c, g)         \
        for (int y = 0; y < g->ys; y++)     \
            for (int x = 0; x < g->xs; x++) \
                for (bool _f = true; _f;)   \
                    for (unique_ptr<Cell> &c = g->C(x, y); _f; _f = false)

    Grid(int _xs, int _ys, Cell *_c = nullptr)
        : xs(_xs), ys(_ys), cell(_c), cells(_xs * _ys) {
        InitColWidths();
        SetOrient();
    }

    void InitCells(Cell *clonestylefrom = nullptr) {
        foreachcell(c) c = make_unique<Cell>(cell, clonestylefrom);
    }
    void CloneStyleFrom(Grid *o) {
        bordercolor = o->bordercolor;
        user_grid_outer_spacing = o->user_grid_outer_spacing;
        // TODO: what others?
    }

    void InitColWidths() {
        colwidths.clear();
        colwidths.resize(xs, cell != nullptr ? cell->ColWidth() : sys->defaultmaxcolwidth);
    }

    /* Clones g into this grid. This mutates the grid this function is called on. */
    void Clone(const shared_ptr<Grid> &g) {
        CloneFields(g.get());
        foreachcell(c) g->C(x, y) = c->Clone(g->cell);
    }

    // Everything of Clone() but the cells.
    void CloneFields(Grid *g) const {
        g->bordercolor = bordercolor;
        g->user_grid_outer_spacing = user_grid_outer_spacing;
        g->folded = folded;
        g->colwidths = colwidths;
    }

    unique_ptr<Cell> CloneSel(const Selection &sel) {
        auto cl = make_unique<Cell>(nullptr, sel.grid->cell, CT_DATA, make_shared<Grid>(sel.xs, sel.ys));
        foreachcellinsel(c, sel) cl->grid->C(x - sel.x, y - sel.y) = c->Clone(cl.get());
        loop(i, sel.xs) cl->grid->colwidths[i] = sel.grid->colwidths[sel.x + i];
        return cl;
    }

    size_t EstimatedMemoryUse() {
        size_t sum = 0;
        foreachcell(c) if (c) { sum += c->EstimatedMemoryUse(); }  // null in undo snapshots
        return sizeof(Grid) + xs * ys * sizeof(Cell *) + sum;
    }

    void SetOrient() {
        if (xs > ys) { horiz = true; }
        if (ys > xs) { horiz = false; }
    }

    template<typename DC>
    bool Layout(Sheet *doc, DC &dc, int depth, int &sx, int &sy, int startx, int starty,
                bool forcetiny) {
        vector<int> xa(xs, 0);
        vector<int> ya(ys, 0);
        tinyborder = true;
        foreachcell(c) {
            c->LazyLayout(doc, dc, depth + 1, colwidths[x], forcetiny);
            tinyborder = c->tiny && tinyborder;
            xa[x] = max(xa[x], c->sx);
            ya[y] = max(ya[y], c->sy);
        }
        colmaxcache = xa;
        rowmaxcache = ya;
        view_grid_outer_spacing =
            tinyborder || cell->drawstyle != DS_GRID ? 0 : user_grid_outer_spacing;
        view_margin = tinyborder || cell->drawstyle != DS_GRID ? 0 : g_grid_margin;
        cell_margin = tinyborder ? 0 : (cell->drawstyle == DS_GRID ? 0 : g_cell_margin);
        sx = (xs + 1) * g_line_width + xs * cell_margin * 2 +
             2 * (view_grid_outer_spacing + view_margin) + startx;
        sy = (ys + 1) * g_line_width + ys * cell_margin * 2 +
             2 * (view_grid_outer_spacing + view_margin) + starty;
        loop(i, xs) sx += xa[i];
        loop(i, ys) sy += ya[i];
        int cx = view_grid_outer_spacing + view_margin + g_line_width + cell_margin + startx;
        int cy = view_grid_outer_spacing + view_margin + g_line_width + cell_margin + starty;
        // Without a header, the cell is tiny exactly when its grid is, see Cell::Layout().
        bool celltiny = cell->HasHeader() ? cell->tiny : tinyborder;
        if (!celltiny) {
            cx += g_margin_extra;
            cy += g_margin_extra;
        }
        coloffsets.resize(xs);
        rowoffsets.resize(ys);
        foreachcell(c) {
            if (y == 0) { coloffsets[x] = cx; }
            if (x == 0) { rowoffsets[y] = cy; }
            c->ox = cx;
            c->oy = cy;
            c->sx = xa[x];
            c->sy = ya[y];
            c->AlignContent(doc);
            cx += xa[x] + g_line_width + cell_margin * 2;
            if (x == xs - 1) {
                cy += ya[y] + g_line_width + cell_margin * 2;
                cx = view_grid_outer_spacing + view_margin + g_line_width + cell_margin + startx;
                if (!celltiny) { cx += g_margin_extra; }
            }
        }
        start = startx;
        extent = sx;
        alignshift = 0;
        alignshifty = 0;
        return tinyborder;
    }

    // Moves the cells right, to `shift` from where Layout() put them.
    void ShiftX(int shift) {
        auto delta = shift - alignshift;
        if (delta == 0) { return; }
        foreachcell(c) c->ox += delta;
        for (auto &o : coloffsets) { o += delta; }
        alignshift = shift;
    }

    // Moves the cells down, to `shift` from where Layout() put them.
    void ShiftY(int shift) {
        auto delta = shift - alignshifty;
        if (delta == 0) { return; }
        foreachcell(c) c->oy += delta;
        for (auto &o : rowoffsets) { o += delta; }
        alignshifty = shift;
    }

    // Whether coloffsets/rowoffsets/colmaxcache/rowmaxcache describe the current layout: any
    // change to this grid goes through a ResetLayout() of its cell, which clears the cell's sx
    // until the next Layout() (or FastRelayoutAfterEdit(), which only applies when nothing in
    // the grid moved).
    bool HasCachedGeometry() const {
        return cell->sx != 0 && coloffsets.size() == static_cast<size_t>(xs) &&
               rowoffsets.size() == static_cast<size_t>(ys) &&
               colmaxcache.size() == static_cast<size_t>(xs) &&
               rowmaxcache.size() == static_cast<size_t>(ys);
    }

    // The range [first, last) of the columns/rows whose span (offset, offset + size) overlaps
    // [lo, hi). Relies on both offsets and offsets + sizes increasing, as Layout() makes them.
    static pair<int, int> OverlappingRange(const vector<int> &offsets, const vector<int> &sizes,
                                           int lo, int hi) {
        int first = 0;
        int last = static_cast<int>(offsets.size());
        for (int n = last; first < n;) {
            int m = (first + n) / 2;
            if (offsets[m] + sizes[m] <= lo) first = m + 1; else n = m;
        }
        for (int f = first; f < last;) {
            int m = (f + last) / 2;
            if (offsets[m] < hi) f = m + 1; else last = m;
        }
        return {first, last};
    }

    // The columns [x0, x1) and rows [y0, y1) that may overlap the region [lx, hx) x [ly, hy)
    // (relative to this grid's cell), or all of them if the cached geometry isn't current.
    tuple<int, int, int, int> OverlappingCells(int lx, int hx, int ly, int hy) const {
        if (!HasCachedGeometry()) { return {0, xs, 0, ys}; }
        auto [x0, x1] = OverlappingRange(coloffsets, colmaxcache, lx, hx);
        auto [y0, y1] = OverlappingRange(rowoffsets, rowmaxcache, ly, hy);
        return {x0, x1, y0, y1};
    }

    // Cuts a grid line from lo to hi down to the drawn area [clo, chi), with its ends outside
    // of it and its start moved by whole dash periods only, so that drawing part of the view
    // gives the same pixels as drawing all of it.
    static pair<int, int> LineSpan(int lo, int hi, int clo, int chi) {
        const int slack = 8;  // a multiple of the dash period of the grid lines
        if (clo - slack > lo) { lo += (clo - slack - lo) / slack * slack; }
        return {lo, min(hi, chi + slack)};
    }

    template<typename DC>
    void Render(Sheet *doc, int bx, int by, DC &dc, int depth, int sx, int sy, int xoff, int yoff) {
        auto [x0, x1, y0, y1] =
            OverlappingCells(dc.left - bx, dc.right - bx, dc.top - by, dc.bottom - by);
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            auto &c = C(x, y);
            int cx = bx + c->ox;
            int cy = by + c->oy;
            if (cx < dc.right && cx + c->sx > dc.left && cy < dc.bottom && cy + c->sy > dc.top) {
                c->Render(doc, cx, cy, dc, depth + 1, x == 0 ? view_margin : g_line_width,
                          x == xs - 1 ? view_margin : 0, y == 0 ? view_margin : g_line_width,
                          y == ys - 1 ? view_margin : 0, colwidths[x], cell_margin);
            }
        }

        xoff = C(0, 0)->ox - view_margin - view_grid_outer_spacing - 1;
        yoff = C(0, 0)->oy - view_margin - view_grid_outer_spacing - 1;
        int maxx = C(xs - 1, 0)->ox + C(xs - 1, 0)->sx;
        int maxy = C(0, ys - 1)->oy + C(0, ys - 1)->sy;
        if (tinyborder || cell->drawstyle == DS_GRID) {
            int ldelta = static_cast<int>(view_grid_outer_spacing != 0);
            auto drawlines = [&]() {
                for (int x = ldelta; x <= xs - ldelta; x++) {
                    int xl = (x == xs ? maxx : C(x, 0)->ox - g_line_width) + bx;
                    if (xl >= dc.left && xl < dc.right) {
                        // Extend by ldelta so the line overlaps the rounded outer border
                        // (drawn afterwards) instead of leaving a 1px gap where the
                        // exclusive-endpoint line and the inclusive rounded-rect edge meet.
                        auto [top, bottom] = LineSpan(
                            by + yoff + view_grid_outer_spacing - ldelta,
                            by + maxy + g_line_width + view_margin + ldelta, dc.top, dc.bottom);
                        loop(line, g_line_width) dc.Line(xl + line, top, xl + line, bottom);
                    }
                }
                for (int y = ldelta; y <= ys - ldelta; y++) {
                    int yl = (y == ys ? maxy : C(0, y)->oy - g_line_width) + by;
                    if (yl >= dc.top && yl < dc.bottom) {
                        auto [left, right] =
                            LineSpan(bx + xoff + view_grid_outer_spacing + g_line_width - ldelta,
                                     bx + maxx + view_margin + ldelta, dc.left, dc.right);
                        loop(line, g_line_width) dc.Line(left, yl + line, right, yl + line);
                    }
                }
            };
            bool dashed = !sys->fastrender && view_grid_outer_spacing != 0;
            if (dashed && cell->cellcolor != 0xFFFFFF) {
                dc.Pen(LightColor(0xFFFFFF));
                drawlines();
            }
            // dotted lines result in very expensive drawline calls
            dc.Pen(LightColor(sys->innerbordercolor ? bordercolor
                              : dashed              ? 0xe5b7b0
                                                    : 0xf2dcd8),
                   1, dashed ? LINES_DOTTED : LINES_SOLID);
            drawlines();
        }

        if (cell->drawstyle == DS_BLOBLINE && !tinyborder && cell->HasHeader() && !cell->tiny) {
            const int arcsize = 8;
            int srcy = by + cell->ycenteroff +
                       (cell->verticaltextandgrid ? cell->tys + 2 : cell->tys / 2) + g_margin_extra;
            // fixme: the 8 is chosen to fit the smallest text size, not very portable
            int srcx = bx + (cell->verticaltextandgrid ? 8 : cell->txs + 4) + g_margin_extra;
            int destyfirst = -1;
            int destylast = -1;
            dc.Pen(0x808080);
            foreachcelly(c) if (c->HasContent() && !c->tiny) {
                int desty = c->ycenteroff + by + c->oy + c->tys / 2 + g_margin_extra;
                int destx = bx + c->ox - 2 + g_margin_extra;
                bool visible = srcx < dc.right && destx > dc.left && desty - arcsize < dc.bottom &&
                               desty + arcsize > dc.top;
                if (abs(srcy - desty) < arcsize && !cell->verticaltextandgrid) {
                    if (destyfirst < 0) { destyfirst = desty; }
                    destylast = desty;
                    if (visible) { dc.Line(srcx, desty, destx, desty); }
                } else {
                    if (desty < srcy) {
                        if (destyfirst < 0) { destyfirst = desty + arcsize; }
                        destylast = desty + arcsize;
                        if (visible) { dc.Bend(srcx, desty, true); }
                    } else {
                        destylast = desty - arcsize;
                        if (visible) { dc.Bend(srcx, desty - arcsize, false); }
                        desty--;
                    }
                    if (visible) { dc.Line(srcx + arcsize, desty, destx, desty); }
                }
            }
            if (cell->verticaltextandgrid) {
                if (destylast > 0) { dc.Line(srcx, srcy, srcx, destylast); }
            } else {
                if (destyfirst >= 0 && destylast >= 0 && destyfirst < destylast) {
                    destyfirst = min(destyfirst, srcy);
                    destylast = max(destylast, srcy);
                    dc.Line(srcx, destyfirst, srcx, destylast);
                }
            }
        }
        if (view_grid_outer_spacing != 0 && cell->drawstyle == DS_GRID) {
            Rect r(bx + xoff + view_grid_outer_spacing, by + yoff + view_grid_outer_spacing,
                   maxx - xoff - view_grid_outer_spacing + 1 + view_margin,
                   maxy - yoff - view_grid_outer_spacing + 1 + view_margin);
            // Not when only cells inside of it are drawn (Copy as SVG). The rounded corners reach
            // in by less than a third of their radius.
            if (!Rect(r)
                     .Deflate(1 + sys->roundness / 3)
                     .Contains(Rect(dc.left, dc.top, dc.right - dc.left, dc.bottom - dc.top))) {
                dc.RoundedOutlines(LightColor(bordercolor), r.x, r.y, r.width, r.height,
                                   sys->roundness, view_grid_outer_spacing - 1);
            }
        }
    }

    template<typename DC> void FindXY(Sheet *doc, int px, int py, DC &dc, Hit &hit) {
        // Each cell reacts to a point up to g_line_width + g_selmargin outside of it (see below).
        int m = g_line_width + g_selmargin;
        auto [x0, x1, y0, y1] = OverlappingCells(px - m, px + m + 1, py - m, py + m + 1);
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            auto &c = C(x, y);
            int bx = px - c->ox;
            int by = py - c->oy;
            // The note triangle sits on the top-right corner, with the margins Render() gives.
            if (auto r = Cell::NoteRect(c->sx + (x == xs - 1 ? view_margin : 0),
                                        -(y == 0 ? view_margin : g_line_width));
                c->ShowsNote(doc) && r.Contains(bx, by)) {
                hit.sel = Selection(cell->grid, x, y, 1, 1);
                r.Offset(c->GetX(doc), c->GetY(doc));
                hit.note = r;
                return;
            }
            if (bx >= 0 && by >= -g_line_width - g_selmargin && bx < c->sx && by < g_selmargin) {
                hit.sel = Selection(cell->grid, x, y, 1, 0);
                return;
            }
            if (bx >= 0 && by >= c->sy - g_selmargin && bx < c->sx &&
                by < c->sy + g_line_width + g_selmargin) {
                hit.sel = Selection(cell->grid, x, y + 1, 1, 0);
                return;
            }
            if (bx >= -g_line_width - g_selmargin && by >= 0 && bx < g_selmargin && by < c->sy) {
                hit.sel = Selection(cell->grid, x, y, 0, 1);
                return;
            }
            if (bx >= c->sx - g_selmargin && by >= 0 && bx < c->sx + g_line_width + g_selmargin &&
                by < c->sy) {
                hit.sel = Selection(cell->grid, x + 1, y, 0, 1);
                return;
            }
            if (c->IsInside(bx, by)) {
                if (c->GridShown(doc)) { c->grid->FindXY(doc, bx, by, dc, hit); }
                if (hit.sel.grid) { return; }
                hit.sel = Selection(cell->grid, x, y, 1, 1);
                if (auto r = c->text.FoldIconRect(doc, dc); r.Contains(bx, by)) {
                    r.Offset(c->GetX(doc), c->GetY(doc));
                    hit.foldicon = r;
                }
                if (c->HasText()) {
                    if (hit.cursor || !c->text.links.empty()) {
                        c->text.FindCursor(doc, bx, by - c->ycenteroff, dc, hit.sel, colwidths[x]);
                    }
                    if (auto *k = c->text.LinkAt(doc, dc, bx + c->GetX(doc), by + c->GetY(doc),
                                                 hit.sel.cursor, colwidths[x], hit.link)) {
                        hit.linkstart = k->start;
                    }
                    if (c->text.CheckBox() != 0) {
                        c->text.ForEachRangeRect(doc, dc, 0, 1, colwidths[x],
                                                 [&](int rx, int ry, int w, int rh) {
                                                     const auto r =
                                                         Text::CheckBoxCircle(rx, ry, w, rh);
                                                     if (r.Union({rx, ry, w, rh + 1})
                                                             .Contains(bx + c->GetX(doc),
                                                                       by + c->GetY(doc))) {
                                                         hit.check = r;
                                                     }
                                                 });
                    }
                }
                return;
            }
        }
    }

    Cell *FindLink(const Selection &sel, Cell *link, Cell *best, bool &lastthis, bool &stylematch,
                   bool forward, bool image) {
        if (forward) {
            foreachcell(c) best =
                c->FindLink(sel, link, best, lastthis, stylematch, forward, image);
        } else {
            foreachcellrev(c) best =
                c->FindLink(sel, link, best, lastthis, stylematch, forward, image);
        }
        return best;
    }

    Cell *FindNextSearchMatch(const wxString &search, Cell *best, Cell *selected,
                              bool &lastwasselected, bool reverse, bool restricted) {
        if (reverse) {
            foreachcellrev(c) {
                if (restricted && c->tiny) continue;
                best = c->FindNextSearchMatch(search, best, selected, lastwasselected, reverse,
                                              restricted);
            }
        } else {
            foreachcell(c) {
                if (restricted && c->tiny) continue;
                best = c->FindNextSearchMatch(search, best, selected, lastwasselected, reverse,
                                              restricted);
            }
        }
        return best;
    }

    Cell *FindNextFilterMatch(Cell *best, Cell *selected, bool &lastwasselected) {
        foreachcell(c) best = c->FindNextFilterMatch(best, selected, lastwasselected);
        return best;
    }

    void FindReplaceAll(const wxString &s, const wxString &ls, bool restricted) {
        foreachcell(c) {
            if (restricted && c->tiny) continue;
            c->FindReplaceAll(s, ls, restricted);
        }
    }

    Selection FindCell(Cell *o) {
        foreachcell(c) if (c.get() == o) { return {cell->grid, x, y, 1, 1}; }
        return {};
    }

    Selection SelectAll() const { return {cell->grid, 0, 0, xs, ys}; }
    void ImageRefCount() {
        foreachcell(c) if (c) { c->ImageRefCount(); }  // null in undo snapshots
    }

    template<typename DC>
    void DrawCursor(Sheet *doc, DC &dc, Selection &sel, bool full, uint color) {
        if (auto *c = sel.GetCell(); c != nullptr && !c->tiny && (c->HasText() || !c->grid)) {
            c->text.DrawCursor(doc, dc, sel, full, color, colwidths[sel.x]);
        }
    }

    // The piece of border along one cell that thin selection sel stands for.
    Rect InsertRect(Sheet *doc, const Selection &sel) {
        if (sel.xs == 0) {
            auto *c = C(sel.x - static_cast<int>(sel.x == xs), sel.y).get();
            int x = c->GetX(doc) +
                    (c->sx + g_line_width + cell_margin) * static_cast<int>(sel.x == xs) -
                    g_line_width - cell_margin;
            return {x - 1, c->GetY(doc), g_line_width + 2, c->sy};
        }
        auto *c = C(sel.x, sel.y - static_cast<int>(sel.y == ys)).get();
        int y = c->GetY(doc) + (c->sy + g_line_width + cell_margin) * static_cast<int>(sel.y == ys) -
                g_line_width - cell_margin;
        return {c->GetX(doc), y - 1, c->sx, g_line_width + 2};
    }

    // The line through the whole grid there.
    Rect InsertLine(Sheet *doc, const Selection &sel) {
        auto r = InsertRect(doc, sel);
        return sel.xs == 0 ? Rect(r.x + 1, cell->GetY(doc), g_line_width, cell->sy)
                           : Rect(cell->GetX(doc), r.y + 1, cell->sx, g_line_width);
    }

    // Draws it dashed, only where it's in view, as it may run far beyond it.
    template<typename DC> static void DrawInsertLine(DC &dc, const Rect &r) {
        if (r.x >= dc.right || r.y >= dc.bottom || r.x + r.width <= dc.left ||
            r.y + r.height <= dc.top) {
            return;
        }
        dc.Pen(0xC0C0C0, 1, LINES_DASHED);
        if (r.height > r.width) {
            loop(line, r.width)
                dc.Line(r.x + line, max(r.y, dc.top), r.x + line, min(r.y + r.height, dc.bottom));
        } else {
            loop(line, r.height)
                dc.Line(max(r.x, dc.left), r.y + line, min(r.x + r.width, dc.right), r.y + line);
        }
    }

    template<typename DC> void DrawInsert(Sheet *doc, DC &dc, Selection &sel, uint colour) {
        DrawInsertLine(dc, InsertLine(doc, sel));
        auto r = InsertRect(doc, sel);
        dc.FillRect(LightColor(colour), r.x, r.y, r.width, r.height);
    }

    Rect GetRect(Sheet *doc, const Selection &sel, bool minimal = false) {
        if (sel.Thin()) {
            if (sel.xs != 0) {
                if (sel.y < ys) {
                    auto *tl = C(sel.x, sel.y).get();
                    return {tl->GetX(doc), tl->GetY(doc), tl->sx, 0};
                } else {
                    auto *br = C(sel.x, ys - 1).get();
                    return {br->GetX(doc), br->GetY(doc) + br->sy, br->sx, 0};
                }
            } else {
                if (sel.x < xs) {
                    auto *tl = C(sel.x, sel.y).get();
                    return {tl->GetX(doc), tl->GetY(doc), 0, tl->sy};
                } else {
                    auto *br = C(xs - 1, sel.y).get();
                    return {br->GetX(doc) + br->sx, br->GetY(doc), 0, br->sy};
                }
            }
        } else {
            auto *tl = C(sel.x, sel.y).get();
            auto *br = C(sel.x + sel.xs - 1, sel.y + sel.ys - 1).get();
            Rect r(tl->GetX(doc) - cell_margin, tl->GetY(doc) - cell_margin,
                   br->GetX(doc) + br->sx - tl->GetX(doc) + cell_margin * 2,
                   br->GetY(doc) + br->sy - tl->GetY(doc) + cell_margin * 2);
            if (minimal && tl == br) {
                // The content moves along with the alignment (see Cell::AlignContent()).
                auto room = tl->sx - tl->minx;
                auto align = tl->TextAlign();
                r.x += align == TEXTALIGN_RIGHT ? room : align == TEXTALIGN_CENTER ? room / 2 : 0;
                r.width -= room;
            }
            return r;
        }
    }

    // Without primary, as for cells added with ctrl+click: no knob, nor IME position.
    template<typename DC> void DrawSelect(Sheet *doc, DC &dc, Selection &sel, bool primary = true) {
        if (sel.Thin()) {
            DrawInsert(doc, dc, sel, 0);
        } else {
            dc.Brush(sys->rubberbandcolor);
            dc.Pen(sys->rubberbandcolor);
            Rect g = GetRect(doc, sel);
            int lw = g_line_width;
            int te = static_cast<int>(sel.TextEdit());
            int knob = static_cast<int>(primary);
            dc.Rect(g.x - 1 - lw, g.y - 1 - lw, g.width + 2 + 2 * lw, 2 + lw - te);
            dc.Rect(g.x - 1 - lw, g.y - 1 + g.height + te, g.width + 2 + 2 * lw - 5 * knob,
                    2 + lw - te);

            dc.Rect(g.x - 1 - lw, g.y + 1 - te, 2 + lw - te, g.height - 2 + 2 * te);
            dc.Rect(g.x - 1 + g.width + te, g.y + 1 - te, 2 + lw - te,
                    g.height - 2 + 2 * te - (2 + te) * knob);

            if (primary) {
                dc.Rect(g.x + g.width, g.y + g.height - 2, lw + 2, lw + 4);
                dc.Rect(g.x + g.width - lw - 1, g.y + g.height - 2 + 2 * te, lw + 1,
                        lw + 4 - 2 * te);
            }
            if (sel.TextEdit()) {
                DrawCursor(doc, dc, sel, true, sys->cursorcolor);
            } else if (primary) {
                dc.HintIME(g.x, g.y, g_deftextsize * 1.333, 0);
            }
        }
    }

    void DeleteCells(int dx, int dy, int nxs, int nys) {
        vector<unique_ptr<Cell>> ncells;
        ncells.reserve((xs + nxs) * (ys + nys));
        foreachcell(c) if (x != dx && y != dy) { ncells.push_back(std::move(c)); }
        cells = std::move(ncells);
        xs += nxs;
        ys += nys;
        if (dx >= 0) { colwidths.erase(colwidths.begin() + dx); }
        SetOrient();
    }

    void MultiCellDelete(Sheet *doc, Selection &sel) {
        // The delete below may detach this grid from its cell, which would otherwise destroy it
        // while we are still running on it.
        shared_ptr<Grid> keepalive = cell->grid;
        cell->AddUndo(doc, sel, false);
        MultiCellDeleteSub(doc, sel);
    }

    // Returns false if the grid deleted itself, in which case it may not be used any further.
    bool MultiCellDeleteSub(Sheet *doc, Selection &sel) {
        foreachcellinsel(c, sel) c->Clear();
        bool delhoriz = true;
        bool delvert = true;
        foreachcell(c) {
            if (c->HasContent()) {
                if (y >= sel.y && y < sel.y + sel.ys) { delhoriz = false; }
                if (x >= sel.x && x < sel.x + sel.xs) { delvert = false; }
            }
        }
        // If both are possible, prefer the direction that does not delete the whole grid.
        if (delhoriz && delvert && (sel.xs == xs) != (sel.ys == ys)) {
            delhoriz = sel.xs == xs;
            delvert = !delhoriz;
        }
        if (delhoriz && (!delvert || sel.xs >= sel.ys)) {
            if (sel.ys == ys) {
                return !DelSelf(doc, sel);
            } else {
                loop(i, sel.ys) DeleteCells(-1, sel.y, 0, -1);
                sel.ys = 0;
                sel.xs = 1;
            }
        } else if (delvert) {
            if (sel.xs == xs) {
                return !DelSelf(doc, sel);
            } else {
                loop(i, sel.xs) DeleteCells(sel.x, -1, -1, 0);
                sel.xs = 0;
                sel.ys = 1;
            }
        } else {
            if (sel.GetCell() != nullptr) { sel.EnterEdit(); }
        }
        return true;
    }

    // Returns whether the grid detached itself from its cell, which destroys it unless the
    // caller holds a reference of its own.
    bool DelSelf(Sheet *doc, Selection &s) {
        // Detaching the grid from its cell at the end of this function is what destroys this
        // object, so it has to be kept alive until then.
        shared_ptr<Grid> keepalive = cell->grid;
        // The draw path runs from the deepest cell up to the root, so the entry that points
        // into the grid about to disappear is its first one.
        if (!doc->drawpath.empty() && doc->drawpath.front().grid == cell->grid) {
            doc->drawpath.erase(doc->drawpath.begin());
            doc->currentdrawroot = doc->WalkPath(doc->drawpath);
        }
        if (cell->parent == nullptr) {
            return false;  // FIXME: deletion of root cell, what would be better?
        }
        s = cell->parent->grid->FindCell(cell);
        cell->grid = nullptr;
        return true;
    }

    // New cells take the style of the cells before them, or with likenext (or at the start) of
    // the ones after them.
    void InsertCells(int dx, int dy, int nxs, int nys, unique_ptr<Cell> nc = nullptr,
                     bool likenext = false) {
        vector<unique_ptr<Cell>> ocells = std::move(cells);
        int oxs = xs;
        int oys = ys;
        xs += nxs;
        ys += nys;
        cells.resize(xs * ys);
        SetOrient();
        int opos = 0;
        foreachcell(c) {
            if (!(nxs > 0 && x >= dx && x < dx + nxs) && !(nys > 0 && y >= dy && y < dy + nys)) {
                c = std::move(ocells[opos++]);
            }
        }
        foreachcell(c) {
            if ((nxs > 0 && x >= dx && x < dx + nxs) || (nys > 0 && y >= dy && y < dy + nys)) {
                if (nc) {
                    c = std::move(nc);
                } else {
                    int sx = nxs == 0                                 ? x
                             : dx == 0 || (likenext && dx + nxs < xs) ? dx + nxs
                                                                      : max(0, min(dx - 1, xs - 1));
                    int sy = nys == 0                                 ? y
                             : dy == 0 || (likenext && dy + nys < ys) ? dy + nys
                                                                      : max(0, min(dy - 1, ys - 1));
                    Cell *colcell = C(sx, sy).get();
                    c = make_unique<Cell>(cell, colcell);
                    if (colcell != nullptr) { c->text.relsize = colcell->text.relsize; }
                }
            }
        }
        if (dx >= 0 && nxs > 0) { colwidths.insert(colwidths.begin() + dx, nxs, cell->ColWidth()); }
    }

    void Save(wxDataOutputStream &dos, Cell *ocs) const {
        dos.Write32(xs);
        dos.Write32(ys);
        dos.Write32(bordercolor);
        dos.Write32(user_grid_outer_spacing);
        dos.Write8(static_cast<wxUint8>(cell->verticaltextandgrid));
        dos.Write8(static_cast<wxUint8>(folded));
        loop(x, xs) dos.Write32(colwidths[x]);
        foreachcellconst(c) c->Save(dos, ocs);
    }

    bool LoadContents(wxDataInputStream &dis, int &numcells, int &textbytes, Cell *&ics) {
        if (sys->versionlastloaded >= 10) {
            bordercolor = dis.Read32() & 0xFFFFFF;
            user_grid_outer_spacing =
                std::clamp(static_cast<int>(dis.Read32()), 0, g_max_grid_outer_spacing);
            if (sys->versionlastloaded >= 11) {
                cell->verticaltextandgrid = dis.Read8() != 0;
                if (sys->versionlastloaded >= 13) {
                    if (sys->versionlastloaded >= 16) {
                        folded = dis.Read8() != 0;
                        if (folded && sys->versionlastloaded <= 17) {
                            // Before v18, folding would use the image slot. So if this cell
                            // contains an image, clear it.
                            cell->text.image = nullptr;
                        }
                    }
                    loop(x, xs) colwidths[x] =
                        std::max(static_cast<int>(dis.Read32()), g_min_colwidth);
                }
            }
        }
        foreachcell(c) {
            Cell *rc = Cell::LoadWhich(dis, cell, numcells, textbytes, ics);
            if (rc == nullptr) { return false; }
            c.reset(rc);
        }
        return true;
    }

    static void Formatter(wxString &r, int format, int indent, const wxString &xml,
                          const wxString &html, const wxString &htmlb) {
        if (format == A_EXPXML) {
            r.Append(' ', indent);
            r.Append(xml);
        } else if (format == A_EXPHTMLT || format == A_EXPHTMLTI || format == A_EXPHTMLTE) {
            r.Append(' ', indent);
            r.Append(html);
        } else if (format == A_EXPHTMLB && !htmlb.IsEmpty()) {
            r.Append(' ', indent);
            r.Append(htmlb);
        }
    }

    wxString ToText(int indent, const Selection &sel, int format, Sheet *doc, bool inheritstyle,
                    Cell *root) {
        return ConvertToText(SelectAll(), indent + 2, format, doc, inheritstyle, root);
    };

    wxString ConvertToText(const Selection &sel, int indent, int format, Sheet *doc,
                           bool inheritstyle, Cell *root, bool flat = false) {
        wxString r;
        const int root_grid_spacing = 2;  // Can't be adjusted in editor, so use a default.
        const int font_size = 14 - indent / 2;
        const int grid_border_width =
            cell == doc->root.get() ? root_grid_spacing : user_grid_outer_spacing - 1;

        vector<bool> tinycols(sel.xs, flat), tinyrows(sel.ys, flat);
        if (flat) {
            foreachcellinsel(c, sel) {
                tinycols[x - sel.x] = tinycols[x - sel.x] && c->TinyOrFiltered();
                tinyrows[y - sel.y] = tinyrows[y - sel.y] && c->TinyOrFiltered();
            }
        }

        wxString xmlstr("<grid");
        if (folded) { xmlstr.Append(wxString::Format(" folded=\"%d\"", folded)); }
        if (bordercolor != g_bordercolor_default) {
            xmlstr.Append(wxString::Format(" bordercolor=\"0x%06X\"", bordercolor));
        }
        if (user_grid_outer_spacing != g_usergridouterspacing_default) {
            xmlstr.Append(wxString::Format(" outerspacing=\"%d\"", user_grid_outer_spacing));
        }
        if (cell->drawstyle != DS_GRID) {
            xmlstr.Append(wxString::Format(" drawstyle=\"%d\"", cell->drawstyle));
        }
        if (!cell->verticaltextandgrid) { xmlstr.Append(" vertical=\"0\""); }
        wxString widths;
        loop(x, sel.xs) if (!tinycols[x]) { widths << " " << colwidths[sel.x + x]; }
        xmlstr.Append(" colwidths=\"" + widths.Mid(1) + "\"");
        xmlstr.Append(">\n");

        Formatter(r, format, indent, xmlstr,
                  wxString::Format(
                      "<table style=\"border: %dpt solid #%06X; border-collapse: collapse; "
                      "font-size: %dpt;\">\n",
                      grid_border_width, SwapColor(bordercolor), font_size),
                  wxString::Format("<ul style=\"font-size: %dpt;\">\n", font_size));
        foreachcellinsel(c, sel) {
            bool tinyrow = tinyrows[y - sel.y];
            if (x == sel.x && !tinyrow) { Formatter(r, format, indent, "<row>\n", "<tr>\n", ""); }
            if (!tinyrow && !tinycols[x - sel.x]) {
                r.Append(c->ToText(indent, sel, format, doc, inheritstyle, root, flat));
            }
            if (format == A_EXPCSV || format == A_EXPTSV) {
                if (!tinyrow && !tinycols[x - sel.x]) { r.Append(format == A_EXPCSV ? ',' : '\t'); }
                if (x == sel.x + sel.xs - 1 && !tinyrow) { r.Last() = '\n'; }
            }
            if (x == sel.x + sel.xs - 1 && !tinyrow) {
                Formatter(r, format, indent, "</row>\n", "</tr>\n", "");
            }
        }
        Formatter(r, format, indent, "</grid>\n", "</table>\n", "</ul>\n");
        return r;
    }

    void RelSize(int dir, int zoomdepth) { foreachcell(c) c->RelSize(dir, zoomdepth); }
    void RelSize(int dir, const Selection &sel, int zoomdepth, bool hierarchical) {
        foreachcellinsel(c, sel) c->RelSize(dir, zoomdepth, hierarchical);
    }
    // After RelSize(), ResizeColWidths() or SetGridTextLayout(): the cells inside a cell only
    // change if hierarchical, see Cell::Layout() for when they turn tiny.
    void ResetResized(const Selection &sel, bool hierarchical) {
        foreachcellinsel(c, sel) {
            if (hierarchical) {
                c->ResetChildren();
            } else {
                c->Reset();
            }
        }
    }
    // Of this grid, and with recursive also of all grids inside it.
    void SetBorder(int width, bool recursive) {
        if (recursive) { ResetChildren(); }
        cell->ForCells(recursive, [&](Cell *c) {
            if (c->grid) { c->grid->user_grid_outer_spacing = width; }
        });
    }

    void CollectTextSizes(TextSizes &sizes, int depth) {
        foreachcell(c) c->CollectTextSizes(sizes, depth);
    }

    void ResetChildren() {
        cell->Reset();
        foreachcell(c) c->ResetChildren();
    }

    // Swaps the cells past those next to them. If they fill the grid in that direction, this rotates
    // them, as those at the edge have nothing to swap with.
    void Move(int dx, int dy, const Selection &sel) {
        auto swap = [&](unique_ptr<Cell> &c, int x, int y) {
            if (x >= 0 && x < xs && y >= 0 && y < ys) { std::swap(c, C(x, y)); }
        };
        if (dx < 0 || dy < 0) {
            foreachcellinsel(c, sel) swap(c, x + dx, y + dy);
        } else {
            foreachcellinselrev(c, sel) swap(c, x + dx, y + dy);
        }
    }

    void Add(unique_ptr<Cell> c) {
        c->parent = cell;
        if (horiz) {
            InsertCells(xs, -1, 1, 0, std::move(c));
        } else {
            InsertCells(-1, ys, 0, 1, std::move(c));
        }
    }

    // These two and IsList() are for Nx1 and 1xN grids, with i along the cells.
    void Insert(int i, vector<unique_ptr<Cell>> v) {
        auto n = static_cast<int>(v.size());
        for (auto &c : v) { c->parent = cell; }
        cells.insert(cells.begin() + i, std::make_move_iterator(v.begin()),
                     std::make_move_iterator(v.end()));
        if (horiz) { colwidths.insert(colwidths.begin() + i, n, cell->ColWidth()); }
        (horiz ? xs : ys) += n;
        SetOrient();
    }

    vector<unique_ptr<Cell>> Take(int i, int n) {
        auto from = cells.begin() + i;
        vector<unique_ptr<Cell>> v(std::make_move_iterator(from),
                                   std::make_move_iterator(from + n));
        cells.erase(from, from + n);
        if (horiz) { colwidths.erase(colwidths.begin() + i, colwidths.begin() + i + n); }
        (horiz ? xs : ys) -= n;
        SetOrient();
        return v;
    }

    bool IsList() const { return xs == 1 || ys == 1; }

    // Pastes this grid into the parent at sel, never overwriting content. With PASTE_INSERTROWS
    // (or PASTE_INSERTCOLUMNS), sel is the row (column) just inserted at a thin selection, and the
    // grid goes into new rows (columns) there. With PASTE_FIT, cells it lands on that are empty
    // are reused (the cell being replaced doesn't count). If there is content in the way, the
    // first row with content, and all rows after it, are pushed past the grid, or the columns
    // likewise, whichever inserts fewer (on a tie, along the longer side of the grid). Otherwise
    // the parent only grows past its edges.
    void MergeWithParent(const shared_ptr<Grid> &p, Selection &sel, Sheet *doc,
                         int pastemode = PASTE_FIT, bool plain = false) {
        // The loop below overwrites the parent's slot for the cell owning this grid, which
        // destroys that cell, so detach from it before it can become a dangling pointer.
        ASSERT(p->C(sel.x, sel.y).get() == cell);
        shared_ptr<Grid> keepalive = cell->grid;
        cell->grid.reset();
        cell = nullptr;
        const Cell *self = p->C(sel.x, sel.y).get();
        auto isempty = [&](const Cell *c) {
            return c == self || (c && !c->HasText() && !c->grid && !c->text.image);
        };
        // The first row (or column) of this grid that would land on content in the parent.
        auto firstconflict = [&](bool columns) {
            int n = columns ? xs : ys;
            int m = columns ? ys : xs;
            for (int k = 0; k < n; k++) {
                for (int l = 0; l < m; l++) {
                    int tx = sel.x + (columns ? k : l);
                    int ty = sel.y + (columns ? l : k);
                    if (tx < p->xs && ty < p->ys && !isempty(p->C(tx, ty).get())) { return k; }
                }
            }
            return n;
        };
        int insertrows = 0;
        int insertcolumns = 0;
        if (pastemode == PASTE_INSERTROWS) {
            insertrows = ys - 1;
        } else if (pastemode == PASTE_INSERTCOLUMNS) {
            insertcolumns = xs - 1;
        } else {
            int rows = ys - firstconflict(false);
            int columns = xs - firstconflict(true);
            if (columns < rows || (columns == rows && xs > ys)) {
                insertcolumns = columns;
            } else {
                insertrows = rows;
            }
        }
        // Inserted rows (columns) end right after the grid, so a thin selection's new row
        // (column) stays at sel, and the cell being replaced with it.
        if (insertrows > 0) { p->InsertCells(-1, sel.y + ys - insertrows, 0, insertrows); }
        if (insertcolumns > 0) { p->InsertCells(sel.x + xs - insertcolumns, -1, insertcolumns, 0); }
        if (sel.x + xs > p->xs) { p->InsertCells(p->xs, -1, sel.x + xs - p->xs, 0); }
        if (sel.y + ys > p->ys) { p->InsertCells(-1, p->ys, 0, sel.y + ys - p->ys); }
        // Columns that are empty (such as those of a new grid, or inserted above) take the pasted
        // width, others keep the wider of their own and the pasted width. The cells already in a
        // column that gets wider then wrap their text anew.
        loop(x, xs) {
            auto &width = p->colwidths[sel.x + x];
            bool empty = true;
            loop(y, p->ys) empty = empty && isempty(p->C(sel.x + x, y).get());
            auto old = std::exchange(width, empty ? colwidths[x] : std::max(width, colwidths[x]));
            if (width != old) { p->ResetResized(Selection(p, sel.x + x, 0, 1, p->ys), false); }
        }
        foreachcell(c) {
            int tx = x + sel.x;
            int ty = y + sel.y;
            if (plain && c) { c->InheritStyle(p->C(tx, ty).get(), p.get()); }
            p->C(tx, ty) = std::move(c);
            if (p->C(tx, ty)) {
                p->C(tx, ty)->parent = p->cell;
            }
        }
        sel.grid = p;
        sel.xs += xs - 1;
        sel.ys += ys - 1;
        sel.ExitEdit();
    }

    // Whether the text of all selected cells, and with recursive all cells inside them, has the
    // style. Stops at the first cell that hasn't, as the toolbar asks this on every idle event.
    bool AllHaveStyle(const Selection &sel, int sb, bool recursive = false) {
        auto all = true;
        foreachcellinsel(c, sel) {
            c->ForCells(recursive, [&](Cell *d) { all = all && d->text.HasStyleAll(sb); });
            if (!all) { return false; }
        }
        return true;
    }

    void SetStyle(Sheet *doc, const Selection &sel, int sb, bool recursive) {
        cell->AddUndo(doc, sel, recursive);
        // Only a selected range of text gets the style; otherwise it applies to the whole cell,
        // or all selected cells (and with recursive all cells inside them): on, unless all of
        // them already have it (see Sheet::Checked(), which shows this state in the
        // menu).
        auto range = sel.TextEdit() && sel.cursor != sel.cursorend;
        auto set = range || !AllHaveStyle(sel, sb, recursive);
        // Underline and strikethrough don't change the size of text measured in one piece, which
        // text with runs isn't (see Text::TextSize()).
        auto keepsize = (sb & (STYLE_UNDERLINE | STYLE_STRIKETHRU)) != 0;
        foreachcellinsel(c, sel) {
            if (range) {
                c->text.ToggleStyle(sb, sel.cursor, sel.cursorend);
                c->text.WasEdited();
                c->ResetLayout();
            } else {
                c->ForCells(recursive, [&](Cell *d) {
                    if (!keepsize || d->text.Rich()) { d->ResetLayout(); }
                    d->text.SetStyleAll(sb, set);
                    d->text.WasEdited();
                });
            }
        }
    }

    bool AllHaveTextAlign(const Selection &sel, int align) {
        foreachcellinsel(c, sel) {
            if (c->textalign != align) { return false; }
        }
        return true;
    }

    bool AllHaveCellType(const Selection &sel, int celltype) {
        foreachcellinsel(c, sel) {
            if (c->celltype != celltype) { return false; }
        }
        return true;
    }

    // Alignment doesn't change the size of cells, but is only applied when the grid they are in
    // is laid out (see Cell::AlignContent()). This grid is laid out again anyway, the grids in
    // its cells only if reset.
    void ResetAligned(const Selection &sel, bool recursive) {
        if (recursive) { foreachcellinsel(c, sel) c->ResetChildren(); }
    }

    void SetTextAlign(Sheet *doc, const Selection &sel, int align, bool recursive) {
        cell->AddUndo(doc, sel, recursive);
        ResetAligned(sel, recursive);
        foreachcellinsel(c, sel) c->ForCells(recursive, [&](Cell *d) { d->textalign = align; });
    }

    bool AllHaveVertAlign(const Selection &sel, int align) {
        foreachcellinsel(c, sel) {
            if (c->vertalign != align) { return false; }
        }
        return true;
    }

    void SetVertAlign(Sheet *doc, const Selection &sel, int align, bool recursive) {
        cell->AddUndo(doc, sel, recursive);
        ResetAligned(sel, recursive);
        foreachcellinsel(c, sel) c->ForCells(recursive, [&](Cell *d) { d->vertalign = align; });
    }

    void ColorChange(Sheet *doc, int which, uint color, const Selection &sel, bool recursive) {
        cell->AddUndo(doc, sel, recursive);
        auto range = which == A_TEXTCOLOR && sel.TextEdit() && sel.cursor != sel.cursorend;
        foreachcellinsel(c, sel) {
            // Colors don't change the size of cells, except where the text color changes how text
            // is split into runs, each measured on its own (see Text::TextSize()).
            if (range) {
                c->text.SetRunColor(color, sel.cursor, sel.cursorend);
                c->text.WasEdited();
                c->ResetLayout();
            } else {
                if (which == A_TEXTCOLOR) {
                    c->ForCells(recursive, [](Cell *d) {
                        if (d->text.Rich()) { d->ResetLayout(); }
                    });
                }
                c->ColorChange(doc, which, color, recursive);
            }
        }
    }

    void ReplaceStr(Sheet *doc, const wxString &s, const wxString &ls, const Selection &sel) {
        cell->AddUndo(doc, sel, false);
        foreachcellinsel(c, sel) {
            c->text.ReplaceStr(s, ls);
            c->ResetLayout();
        }
    }

    void CSVImport(const wxArrayString &as, const wxString &sep) {
        int cy = 0;
        loop(y, as.size()) {
            auto s = as[y];
            wxString word;
            for (int x = 0; !s.empty(); x++) {
                if (s[0] == '\"') {
                    word = "";
                    for (int i = 1;; i++) {
                        if (i == static_cast<int>(s.size())) {
                            if (y < static_cast<int>(as.size()) - 1) {
                                // Cell text has no line breaks, so a quoted field that continues
                                // on the next line joins it with a space.
                                word += ' ';
                                s = as[++y];
                                i = -1;
                            } else {
                                s = L"";
                                break;
                            }
                        } else if (s[i] == '\"') {
                            if (s[i + 1] == '\"') {
                                word += s[++i];
                            } else {
                                s = s.size() == i + 1 ? wxString(L"") : s.Mid(i + 2);
                                break;
                            }
                        } else {
                            word += s[i];
                        }
                    }
                } else {
                    int pos = s.Find(sep);
                    if (pos < 0) {
                        word = s;
                        s = "";
                    } else {
                        word = s.Left(pos);
                        s = s.Mid(pos + 1);
                    }
                }
                if (x >= xs) { InsertCells(x, -1, 1, 0); }
                Cell *c = C(x, cy).get();
                c->text.SetText(word);
            }
            cy++;
        }

        ys = cy;
        cells.resize(xs * ys);
    }

    unique_ptr<Cell> EvalGridCell(Evaluator &ev, unique_ptr<Cell> &c, unique_ptr<Cell> acc, int &x,
                                  int &y, bool &alldata, bool vert) {
        int ct = c->celltype;  // Type of subcell being evaluated
        // Update alldata condition (variable reads and formulas act like data)
        alldata = alldata && (ct == CT_DATA || ct == CT_VARU || ct == CT_FORMULA);
        ev.vert = vert;  // Inform evaluatour of vert status. (?)
        switch (ct) {
            // Var assign
            case CT_VARD: {
                if (vert) {
                    return acc;  // (Reject vertical assignments)
                }
                // If we have no data, lets see if we can generate something useful from the
                // subgrid.
                if (!acc || (!acc->grid && acc->text.t.IsEmpty())) {
                    acc = c->Eval(ev);
                    if (!acc) { return nullptr; }
                }
                // Assign the current data temporary to the text
                ev.Assign(c.get(), acc.get());
                // Pass the original data onwards
                return acc;
            }
            // View
            case CT_VIEWV:
            case CT_VIEWH:
                if (vert ? ct == CT_VIEWH : ct == CT_VIEWV) { return c->Clone(nullptr); }
                c = acc ? acc->Clone(cell) : make_unique<Cell>(cell);
                c->celltype = ct;
                return acc;
            // Operation
            case CT_CODE: {
                auto *op = ev.FindOp(c->text.t);
                if (op == nullptr) {
                    return ev.Fail(treesheets::Evaluator::FAIL_UNKNOWNOP, c.get());
                }
                auto nargs = static_cast<int>(strlen(op->args));
                if (nargs == 0) { return treesheets::Evaluator::Execute(op); }
                if (!acc) { return ev.Fail(treesheets::Evaluator::FAIL_NOINPUT, c.get()); }
                if (nargs == 1) { return ev.Execute(op, std::move(acc)); }
                // The arguments follow the operation, to the right of it or below it.
                auto &i = vert ? y : x;
                if (i + nargs - 1 >= (vert ? ys : xs)) {
                    return ev.Fail(treesheets::Evaluator::FAIL_NOARGUMENT, c.get());
                }
                i += nargs - 1;
                auto arg = [&](int back) { return (vert ? C(x, y - back) : C(x - back, y)).get(); };
                return nargs == 2 ? ev.Execute(op, std::move(acc), arg(0))
                                  : ev.Execute(op, std::move(acc), arg(1), arg(0));
            }
            // Var read, Data
            default: return c->Eval(ev);
        }
    }

    unique_ptr<Cell> Eval(Evaluator &ev) {
        unique_ptr<Cell> acc;  // Actual/Accumulating data temporary
        bool alldata = true;   // Is the grid all data?
        // Do left to right processing
        if (xs > 1 || ys == 1) {
            foreachcell(c) {
                if (x == 0) { acc.reset(); }
                acc = EvalGridCell(ev, c, std::move(acc), x, y, alldata, false);
            }
        }
        // Do top to bottom processing
        if (ys > 1) {
            foreachcellcolumn(c) {
                if (y == 0) { acc.reset(); }
                acc = EvalGridCell(ev, c, std::move(acc), x, y, alldata, true);
            }
        }
        // If all data is true then we can exit now.
        if (alldata) {
            auto result = cell->Clone(nullptr);  // Potential result if all data.
            foreachcellingrid(rc, result->grid) {
                // A cell whose evaluation failed keeps its original contents, since the rest of
                // the program can't deal with a grid that has holes in it.
                if (auto evaluated = rc->Eval(ev)) { rc = std::move(evaluated); }
            }
            return result;
        }
        return acc;
    }

    void Split(vector<shared_ptr<Grid>> &gs, bool vert) {
        loop(i, vert ? xs : ys) gs.push_back(make_unique<Grid>(vert ? 1 : xs, vert ? ys : 1));
        foreachcell(c) {
            auto *g = gs[vert ? x : y].get();
            c->SetParent(g->cell);
            g->cells[vert ? y : x] = std::move(c);
        }
    }

    unique_ptr<Cell> Sum() {
        double total = 0;
        foreachcell(c) {
            if (c->HasText()) { total += c->text.GetNum(); }
        }
        auto c = make_unique<Cell>();
        c->text.SetNum(total);
        return c;
    }

    // The numbers of the cells whose text is one (see Text::GetStrictNum), in grid order.
    // Sub-grids are not searched.
    vector<double> Numbers() {
        vector<double> numbers;
        double d;
        foreachcell(c) {
            if (c->text.GetStrictNum(d)) { numbers.push_back(d); }
        }
        return numbers;
    }

    // A cell holding the result of an aggregate:: function over Numbers().
    template<typename F> unique_ptr<Cell> Aggregate(F f) {
        auto c = make_unique<Cell>();
        c->text.SetNum(f(Numbers()));
        return c;
    }

    void Transpose() {
        vector<unique_ptr<Cell>> tr(xs * ys);
        foreachcell(c) tr[y + x * ys] = std::move(c);
        cells = std::move(tr);
        std::swap(xs, ys);
        SetOrient();
        // Columns that were rows have no width of their own, so they get the width of the last
        // column that did.
        auto width = colwidths.back();
        colwidths.resize(xs, width);
    }

    void Sort(Selection &sel, bool descending) {
        vector<int> row_indices(sel.ys);
        loop(i, sel.ys) row_indices[i] = i;

        std::stable_sort(row_indices.begin(), row_indices.end(), [&](int i, int j) {
            loop(k, xs) {
                int col = (k + sel.x) % xs;
                int cmp = C(col, sel.y + i)->text.t.CmpNoCase(C(col, sel.y + j)->text.t);
                if (cmp) { return descending ? cmp > 0 : cmp < 0; }
            }
            return false;
        });

        vector<unique_ptr<Cell>> new_cells;
        new_cells.reserve(sel.ys * xs);
        for (int i : row_indices) {
            loop(c, xs) {
                new_cells.push_back(std::move(C(c, sel.y + i)));
            }
        }

        loop(i, sel.ys * xs) {
            cells[sel.y * xs + i] = std::move(new_cells[i]);
        }
    }

    Cell *FindExact(const wxString &s) {
        foreachcell(c) {
            auto *f = c->FindExact(s);
            if (f != nullptr) { return f; }
        }
        return nullptr;
    }

    // The tag is a copy, since the cell it comes from may be merged into another and deleted.
    Selection HierarchySwap(wxString tag) {
        Cell *selcell = nullptr;
        bool done = false;
    lookformore:
        foreachcell(c) if (c->grid && !done) {
            auto *f = c->grid->FindExact(tag);
            if (f != nullptr) {
                // add all parent tags as extra hierarchy inside the cell
                for (auto *p = f->parent; p != cell; p = p->parent) {
                    // Special case check: if parents have same name, this would cause infinite
                    // swapping.
                    if (p->text.t == tag) { done = true; }
                    auto t = make_unique<Cell>(f, p);
                    t->text = p->text;
                    t->text.cell = t.get();
                    t->note = p->note;
                    t->grid = f->grid;
                    if (t->grid) { t->grid->ReParent(t.get()); }
                    f->grid = make_shared<Grid>(1, 1);
                    f->grid->cell = f;
                    f->grid->cells[0] = std::move(t);
                }
                // remove cell from parent, recursively if parent becomes empty
                for (auto *r = f; r != nullptr && r != cell;
                     r = r->parent->grid->DeleteTagParent(r, cell, f)) {};
                // merge newly constructed hierarchy at this level
                if (!cells[0]) {
                    cells[0].reset(f);
                    f->parent = cell;
                    selcell = f;
                } else {
                    MergeTagCell(unique_ptr<Cell>(f), selcell);
                }
                goto lookformore;
            }
        }
        ASSERT(selcell);
        return FindCell(selcell);
    }

    void ReParent(Cell *p) {
        cell = p;
        foreachcell(c) c->parent = p;
    }

    Cell *DeleteTagParent(Cell *tag, Cell *basecell, Cell *found) {
        shared_ptr<Grid> keepalive = cell->grid;
        Cell *next = tag->parent;
        unique_ptr<Cell> detached_tag;
        int found_x = -1;
        int found_y = -1;
        foreachcell(c) if (c.get() == tag) {
            detached_tag = std::move(c);
            found_x = x;
            found_y = y;
            break;
        }
        ASSERT(detached_tag);
        if (xs * ys == 1) {
            if (cell != basecell) {
                cell->grid = nullptr;
            }
            if (tag == found) { detached_tag.release(); }
            return next;
        } else {
            // In a 2D grid, deleting the row or column of the tag would take the cells next to it
            // along, so do that only if they are all empty, and otherwise leave an empty cell.
            auto empty = [&](int x, int y) {
                auto &c = C(x, y);
                return !c || (c->text.t.IsEmpty() && !c->text.image && !c->grid &&
                              c->note.IsEmpty());
            };
            auto rowempty = true;
            loop(x, xs) rowempty = rowempty && empty(x, found_y);
            auto colempty = true;
            loop(y, ys) colempty = colempty && empty(found_x, y);
            if (ys > 1 && (xs == 1 || rowempty)) {
                DeleteCells(-1, found_y, 0, -1);
            } else if (ys == 1 || colempty) {
                DeleteCells(found_x, -1, -1, 0);
            } else {
                C(found_x, found_y) = make_unique<Cell>(cell);
            }
            if (tag == found) { detached_tag.release(); }
            return nullptr;
        }
    }

    void MergeTagCell(unique_ptr<Cell> f, Cell *&selcell) {
        foreachcell(c) if (c->text.t == f->text.t) {
            if (selcell == nullptr) { selcell = c.get(); }

            // Like their children, the notes of the merged cells are all kept, separated by an
            // empty line. Each part only once: swapping back gives every copy of the cell the
            // merged note, and swapping again shouldn't repeat it.
            auto paragraphs = [](const wxString &note) {
                vector<wxString> v;
                for (size_t pos = 0; pos < note.Len();) {
                    auto end = note.find("\n\n", pos);
                    if (end == wxString::npos) { end = note.Len(); }
                    if (end > pos) { v.push_back(note.Mid(pos, end - pos)); }
                    pos = end + 2;
                }
                return v;
            };
            auto parts = paragraphs(c->note);
            for (const auto &part : paragraphs(f->note)) {
                if (std::find(parts.begin(), parts.end(), part) != parts.end()) { continue; }
                parts.push_back(part);
                c->note += (c->note.IsEmpty() ? "" : "\n\n") + part;
            }

            if (f->grid) {
                if (c->grid) {
                    f->grid->MergeTagAll(c.get());
                } else {
                    c->grid = f->grid;
                    c->grid->ReParent(c.get());
                    f->grid = nullptr;
                }
            }
            return;
        }
        if (selcell == nullptr) { selcell = f.get(); }
        Add(std::move(f));
    }

    void MergeTagAll(Cell *into) {
        foreachcell(c) {
            into->grid->MergeTagCell(std::move(c), into /*dummy*/);
        }
    }

    void SetGridTextLayout(int ds, bool vert, bool noset, const Selection &sel, bool recursive) {
        foreachcellinsel(c, sel) c->SetGridTextLayout(ds, vert, noset, recursive);
    }

    bool IsTable() {
        foreachcell(c) if (c->grid) { return false; }
        return true;
    }

    void Hierarchify(Sheet *doc) {
        loop(y, ys) {
            unique_ptr<Cell> rest;
            if (xs > 1) {
                Selection s(cell->grid, 1, y, xs - 1, 1);
                rest = CloneSel(s);
            }
            Cell *c = C(0, y).get();
            loop(prevy, y) {
                if (Cell *prev = C(0, prevy).get(); prev->text.t == c->text.t) {
                    if (rest) {
                        ASSERT(prev->grid);
                        prev->grid->MergeRow(rest->grid.get());
                        rest = nullptr;
                    }

                    Selection s(cell->grid, 0, y, xs, 1);
                    if (!MultiCellDeleteSub(doc, s)) { return; }
                    y--;

                    goto done;
                }
            }
            if (rest) {
                std::swap(c->grid, rest->grid);
                c->grid->ReParent(c);
            }
        done:;
        }
        Selection s(cell->grid, 1, 0, xs - 1, ys);
        if (!MultiCellDeleteSub(doc, s)) { return; }
        foreachcell(c) if (c->grid && c->grid->xs > 1) { c->grid->Hierarchify(doc); }
    }

    void MergeRow(Grid *tm) {
        ASSERT(xs == tm->xs && tm->ys == 1);
        InsertCells(-1, ys, 0, 1);
        loop(x, xs) {
            std::swap(C(x, ys - 1), tm->C(x, 0));
            C(x, ys - 1)->parent = cell;
        }
    }

    // The rows of a table with the cells of this grid and, in the columns after theirs, of their
    // sub-grids. Cells next to a sub-grid with several rows are repeated in each of them.
    vector<vector<const Cell *>> Flatten() {
        vector<vector<const Cell *>> rows;
        vector<vector<vector<const Cell *>>> parts;  // of each cell
        vector<size_t> widths(xs, 0);
        auto numgrids = 0;
        foreachcell(c) {
            auto part = c->grid ? c->grid->Flatten() : vector<vector<const Cell *>>(1);
            for (auto &row : part) {
                row.insert(row.begin(), c.get());
                widths[x] = std::max(widths[x], row.size());
            }
            parts.push_back(std::move(part));
            numgrids += static_cast<int>(c->grid != nullptr);
        }
        // A hierarchy laid out horizontally rather than a row of a table.
        if (ys == 1 && numgrids > 1) {
            for (auto &part : parts) { rows.insert(rows.end(), part.begin(), part.end()); }
            return rows;
        }
        loop(y, ys) {
            auto first = rows.size();
            loop(x, xs) { rows.resize(std::max(rows.size(), first + parts[x + y * xs].size())); }
            for (auto i = first; i < rows.size(); i++) {
                size_t width = 0;
                loop(x, xs) {
                    auto &part = parts[x + y * xs];
                    if (i - first < part.size()) {
                        rows[i].insert(rows[i].end(), part[i - first].begin(),
                                       part[i - first].end());
                    } else {
                        rows[i].push_back(C(x, y).get());
                    }
                    rows[i].resize(width += widths[x]);
                }
            }
        }
        return rows;
    }

    void ResizeColWidths(int dir, const Selection &sel, bool hierarchical) {
        for (int x = sel.x; x < sel.x + sel.xs; x++) {
            colwidths[x] += dir * 5;
            colwidths[x] = std::max(colwidths[x], g_min_colwidth);
            loop(y, ys) {
                if (C(x, y)->grid && hierarchical) {
                    C(x, y)->grid->ResizeColWidths(dir, C(x, y)->grid->SelectAll(), hierarchical);
                }
            }
        }
    }

    int GetColWidth(Cell *ct) {
        foreachcell(c) {
            if (c.get() == ct) { return colwidths[x]; }
        }
        return 0;
    }

    void SetColWidth(Cell *ct, int w) {
        foreachcell(c) {
            if (c.get() == ct) {
                colwidths[x] = w;
                return;
            }
        }
    }

    void CollectCells(vector<Cell *> &itercells) { foreachcell(c) c->CollectCells(itercells); }
    void CollectCellsSel(vector<Cell *> &itercells, const Selection &sel, bool recurse) {
        foreachcellinsel(c, sel) c->CollectCells(itercells, recurse);
    }

    void SetStyles(const Selection &sel, Cell *o) {
        foreachcellinsel(c, sel) {
            c->cellcolor = o->cellcolor;
            c->textcolor = o->textcolor;
            c->text.stylebits = o->text.stylebits;
            c->textalign = o->textalign;
            c->vertalign = o->vertalign;
            c->text.image = o->text.image;
            c->note = o->note;
        }
    }

    void ClearImages(const Selection &sel) { foreachcellinsel(c, sel) c->text.image = nullptr; }
};
