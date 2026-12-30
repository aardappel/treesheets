// What the cells of all documents share: the settings they are laid out and drawn with, their
// images, the search, and the file being loaded (see System).
struct Shared {
    wxString defaultfont {
        #ifdef WIN32
            "Lucida Sans Unicode"
        #else
            "Verdana"
        #endif
    };
    wxString defaultfixedfont {"Courier New"};
    wxString searchstring;
    // The cells copied last, and their text, by which Sheet::PasteText() recognizes them.
    unique_ptr<Cell> cellclipboard;
    int cellclipboardcolwidth {0};  // Column width of a single copied cell.
    wxString clipboardcopy;
    Evaluator evaluator;
    vector<unique_ptr<Image>> imagelist;
    double dipscale {1.0};  // DIPScale() of the frame, see Text::ToText()
    vector<int> loadimageids;
    uchar versionlastloaded {0};
    wxLongLong fakelasteditonload;
    uint rubberbandcolor {0};
    int roundness {3};
    int defaultmaxcolwidth {80};
    bool thinselc {true};
    bool formulasseen {false};  // whether any cell has been a formula, see Cell::SyncFormula()
    bool casesensitivesearch {true};
    bool restrictview {false};
    bool flatcopy {false};
    bool darkennonmatchingcells {false};
    bool fastrender {true};
    bool shrinktext {true};
    bool innerbordercolor {false};
    uint colormask {0};
    int lastcellcolor {0xFFFFFF};
    int lasttextcolor {0};
    int lastbordcolor {0xA0A0A0};
    Image *lastimage {nullptr};
    int cursorcolor {0};
    // The defaults of System::ColorSettings().
    int linkcolor {0xCC6600};
    int searchcolor {0x0000FF};
    int operationcolor {0x8080FF};
    int varassigncolor {0xFF8080};
    int varreadcolor {0xFFA0A0};
    int viewcolor {0x80FF80};
    // The global autoexport settings from before they became per document (file version 30),
    // for documents loaded from older files.
    int autohtmlexport {0};
    bool autopdfexport {false};

    static wxString BakName(const wxString &filename) { return ExtName(filename, ".bak"); }
    static wxString TmpName(const wxString &filename) { return ExtName(filename, ".tmp"); }
    static wxString NewName(const wxString &filename) { return filename + ".new"; }
    static wxString ExtName(const wxString &filename, const wxString &ext) {
        wxFileName fn(filename);
        return fn.GetPathWithSep() + fn.GetName() + ext;
    }

    int AddImageToList(double scale, vector<uint8_t> &&data, char type) {
        // A scale from a file can be anything, and a tiny one makes a huge bitmap.
        scale = isfinite(scale) ? std::clamp(scale, g_min_image_scale, g_max_image_scale) : 1.0;
        auto hash = CalculateHash(data);
        loopv(i, imagelist) {
            // The scale is part of an image's identity: cells showing the same picture at
            // different sizes must not be merged, here or when the document is loaded again.
            if (imagelist[i]->hash == hash && imagelist[i]->type == type &&
                imagelist[i]->display_scale == scale) {
                return i;
            }
        }
        imagelist.push_back(make_unique<Image>(hash, scale, std::move(data), type));
        return imagelist.size() - 1;
    }

    // Shows the cells with text s, or all if it's empty, and Sheet::SearchNext() finds them.
    void Search(const wxString &s) {
        darkennonmatchingcells = !s.IsEmpty();
        searchstring = casesensitivesearch ? s : s.Lower();
    }

    static int CountCol(const wxString &s) {
        auto col = 0;
        while (s[col] == ' ' || s[col] == '\t') { col++; }
        return col;
    }

    // Tab separated text, unlike indented text, has tabs after the indentation of a line.
    static bool IsTSV(const wxArrayString &as) {
        for (auto &s : as) {
            if (s.find('\t', CountCol(s)) != wxString::npos) { return true; }
        }
        return false;
    }

    int FillRows(Grid *g, const wxArrayString &as, int column, int startrow, int starty) {
        auto y = starty;
        for (int i = startrow, n = as.size(); i < n; i++) {
            auto s = as[i];
            auto col = CountCol(s);
            if (col < column && startrow != 0) { return i; }
            // Lines indented beyond the deepest nesting allowed become rows of that level.
            if (auto *c = col > column ? g->C(0, y - 1).get() : nullptr;
                c != nullptr && c->Depth() < g_max_depth) {
                auto *sg = c->grid.get();
                i = FillRows(sg != nullptr ? sg : c->AddGrid(), as, col, i,
                             sg != nullptr ? sg->ys : 0) -
                    1;
            } else {
                if (g->ys <= y) { g->InsertCells(-1, y, 0, 1); }
                auto &t = g->C(0, y)->text;
                t.SetText(s.Mid(col));
                y++;
            }
        }
        return static_cast<int>(as.size());
    }
};

struct UndoItem {
    vector<Selection> path;
    vector<Selection> selpath;
    Selection sel;
    unique_ptr<Cell> clone;
    bool textedit {false};  // A gridless snapshot; undo swaps only the Text state.
    // A partial snapshot (see Sheet::AddUndo()) leaves out the cells of its grid that are null,
    // and the grids of the cells there that have none: for each, reuse is the position of the
    // cell in the grid of the cell it replaces when undone that they are taken from, or -1.
    bool partial {false};
    vector<int> reuse;
    // Until Sheet::FinishUndo(), the left out cells are those of the document in pending
    // instead, where the cells left out (null for the others) are, and the grids are shared.
    vector<Cell *> pending;
    unordered_map<Cell *, int> pendingpos;  // made by Sheet::RescueForUndo()
    size_t estimated_size {0};
    uintptr_t cloned_from {};  // May be dead.
    int generation {0};

    ~UndoItem() { Sheet::ForgetPendingUndo(this); }
};

// Caches the result of locating the thin (non-range) text cursor within its cell's
// wrapped lines -- see Text::DrawCursor. That lookup is redrawn on every repaint while
// a cell is being edited, not just on edits, and its expensive part (scanning wrapped
// lines and measuring them with GetTextExtent) is a pure function of the text, cursor
// index, font, column width and alignment. The cell's actual screen position and row height are
// deliberately *not* cached here (they can shift for reasons unrelated to this cell)
// and are recomputed fresh on every use instead.
struct CursorPosCache {
    Cell *cell {nullptr};
    Image *image {nullptr};
    wxString text;
    std::vector<TextRun> runs;
    std::vector<TextLink<wxString>> links;
    int cursor {-1};
    int stylebits {-1};
    int relsize {INT_MIN};
    int maxcolwidth {-1};
    int align {-1};
    int alignwidth {-1};  // Cell::TextAlignWidth(), which aligned text depends on
    bool leading {false};  // drawn before the character at the cursor, see Selection
    bool found {false};
    int localdx {0};  // horizontal offset from the cell's own origin
    int line {0};      // which wrapped line the cursor is on
};

// The document as the cells know it, apart from how it is shown and edited (see Document): its
// cells, the selection, the tags, undo, and what is drawn of it.
struct Sheet {
    unique_ptr<Cell> root {nullptr};
    Selection selected;
    Selection begindrag;  // where a drag of the pointer began, see DragTo()
    map<wxString, pair<uint, uint>> tags;
    vector<unique_ptr<UndoItem>> undolist;
    vector<unique_ptr<UndoItem>> redolist;
    int undogroup {0};  // see Document::ForEachSelection()
    long undolistsizeatfullsave {0};
    long lastmodsinceautosave {0};  // when, or 0 if it has no changes since
    bool modified {false};
    unique_ptr<Encryption> encryption;  // Set if the document is saved with a password.
    // Exports made along with each save: A_AUTOEXPORT_HTML_* - A_AUTOEXPORT_HTML_NONE, and PDF.
    int autohtmlexport {0};
    bool autopdfexport {false};
    vector<Selection> drawpath;
    int pathscalebias {0};
    Cell *currentdrawroot {nullptr};  // for use during Render() calls
    int hierarchysize {0};
    CursorPosCache cursorposcache;
    bool while_exporting_pdf {false};
    vector<Cell *> itercells;
    // The variables that the last run assigned, for formulas (see Evaluator).
    std::unordered_map<wxString, unique_ptr<Cell>> vars;
    bool formulasdirty {true};  // see UpdateFormulas()
    // The cell whose text was being edited at the last UpdateFormulas(), and the cell that was
    // typed in last. Either may have been deleted since.
    Cell *editcell {nullptr};
    const Cell *textedited {nullptr};
    // How many undo items there were when the editing of editcell began, or at the last
    // UpdateFormulas() if there is none: those since are of the text typed, for A_CANCELEDIT.
    long undolistsizeatedit {0};
    // Identifies the last undo item added by AddResizeUndo(), so that further steps of a deferred
    // burst of Document::Wheel() (which the user can't see individually), or of column width
    // changes, don't each add another one, unless they change cells outside of its scope. While it
    // is the last one, nothing else changed the document since.
    Cell *pendingundocell {nullptr};
    UndoItem *pendingundoitem {nullptr};
    Selection pendingundoscope;
    bool pendingundorecursive {false};
    bool pendingundowidth {false};
    wxString filename;
    // While exporting to HTML, the anchors of the cells that internal links go to.
    std::map<const Cell *, int> htmlanchors;
    // While exporting to PDF or SVG, the parts of links that were drawn, and the triangles of notes
    // (without a link).
    struct DrawnLink {
        Rect rect;
        const Cell *cell;
        const TextLink<wxString> *link;
    };
    vector<DrawnLink> *drawnlinks {nullptr};

    virtual ~Sheet() = default;

    // What else changes before AddUndo() takes a snapshot of c for a change.
    virtual void Changing(Cell *c, bool textedit) {}

    // What the view does (see Document), which another one does its own way: it lays out and
    // redraws the cells, scrolls to the selection, zooms in or out (see drawpath), and shows the
    // file name. Selecting and undoing may change more of it.
    virtual void UpdateLayout() {}
    virtual void Refresh() {}
    virtual void ScrollIfSelectionOutOfView() {}
    virtual bool Zoom(int dir, bool fromroot = false, bool hoverpointer = true) {
        if (!ZoomSetDrawPath(dir, fromroot)) { return false; }
        DrawPathChanged();
        return true;
    }
    virtual void UpdateFileName(int page = -1) const {}
    virtual void SetSelect(const Selection &sel = Selection()) {
        selected = sel;
        begindrag = sel;
    }
    virtual void Undone() {}
    virtual void Copy(int action) {}  // puts CopyCells() into the clipboard of the system
    virtual void SelectionChanged() {}
    // Opens the URL, or else file, in the application for it.
    virtual bool Launch(const wxString &target, bool file) { return false; }
    virtual void Cursor(int action, bool ctrl, bool shift, bool exitedit = false) {
        selected.Cursor(this, action, ctrl, shift, exitedit);
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
        SelectionChanged();
    }

    #define loopcellsin(par, c) \
        CollectCells(par);      \
        loopv(_i, itercells) for (auto c = itercells[_i]; c; c = nullptr)
    #define loopallcells(c)     \
        CollectCells(root.get()); \
        for (auto c : itercells)
    #define loopallcellssel(c, rec) \
        CollectCellsSel(rec);     \
        for (auto c : itercells)

    uint Background() const { return root ? root->cellcolor : 0xFFFFFF; }

    int TextSize(int depth, int relsize) const {
        if (!sys->shrinktext) { depth = 0; }
        return std::clamp(g_deftextsize - depth - relsize + pathscalebias, g_mintextsize(),
                          g_maxtextsize());
    }

    // Where an external link to `target` goes in an export: a URL as is, and a file as a file
    // URL, or else relative to the export, which is usually next to the document.
    static wxString LinkURL(const wxString &target) {
        if (Text::HasURLScheme(target)) { return target; }
        wxFileName fn(target);
        return fn.IsAbsolute() ? wxFileName::FileNameToURL(fn) : fn.GetFullPath(wxPATH_UNIX);
    }

    // Where link k in cell c goes in HTML: its URL, the anchor of its target, or nowhere if that
    // isn't exported.
    wxString LinkHref(const Cell *c, const TextLink<wxString> &k) const {
        if (!k.internal) { return LinkURL(k.target); }
        auto it = htmlanchors.find(FormulaEvaluator::LinkTarget(c, k.target));
        return it != htmlanchors.end() ? wxString::Format("#cell%d", it->second) : wxString();
    }

    static void CreatePath(Cell *c, vector<Selection> &path) {
        path.clear();
        while (c->parent != nullptr) {
            const Selection &s = c->parent->grid->FindCell(c);
            ASSERT(s.grid != nullptr);
            path.push_back(s);
            c = c->parent;
        }
    }

    Cell *WalkPath(vector<Selection> &path) const {
        Cell *c = root.get();
        loopvrev(i, path) {
            Selection &s = path[i];
            Grid *g = c->grid.get();
            if (g == nullptr) { return c; }
            ASSERT(g && s.x < g->xs && s.y < g->ys);
            c = g->C(s.x, s.y).get();
        }
        return c;
    }

    // Whether the last undo item is of the current editing of a cell, not from before it.
    bool EditedSinceUndo() const { return static_cast<long>(undolist.size()) > undolistsizeatedit; }

    bool LastUndoSameCellTextEdit(Cell *c) {
        // hacky way to detect word boundaries to stop coalescing, but works, and
        // not a big deal if selected is not actually related to this cell
        return !undolist.empty() && undolist.back()->textedit &&
               undolist.back()->cloned_from == (uintptr_t)c && c->parent != nullptr &&
               undolist.size() != undolistsizeatfullsave && EditedSinceUndo() &&
               undolist.back()->sel.EqLoc(c->parent->grid->FindCell(c)) &&
               (!c->text.t.EndsWith(" ") || c->text.t.Len() != selected.cursor);
    }

    // With a scope, a selection in the grid of c, the snapshot is partial, for an action that
    // changes nothing but c, its grid (the order of its cells included) and the cells of scope,
    // and with recursive what is inside them: the other cells may be moved or deleted, and the
    // grids of the cells of scope dropped, but not changed. What isn't copied is shared with the
    // document, and taken back from it when this is undone.
    void AddUndo(Cell *c, bool newgeneration = true, bool textedit = false,
                 const Selection *scope = nullptr, bool recursive = false) {
        FinishUndo();
        formulasdirty = true;
        if (textedit) { textedited = c; }
        pendingundoitem = nullptr;  // it may be freed, see AddResizeUndo()
        Changing(c, textedit);
        redolist.clear();
        modified = true;
        if (textedit && LastUndoSameCellTextEdit(c)) { return; }
        auto ui = make_unique<UndoItem>();
        ui->textedit = textedit;
        if (textedit) {
            // Keep a cell snapshot so image lifetime accounting also sees its text image.
            // Text edits never modify the nested grid, which can be much larger than the text.
            ui->clone = make_unique<Cell>(nullptr, nullptr, c->celltype);
            ui->clone->text = c->text;
            ui->clone->text.cell = ui->clone.get();
            ui->clone->formula = c->formula;  // also restored, typing over a formula clears it
            ui->estimated_size = ui->clone->EstimatedMemoryUse();
        } else if (scope != nullptr && c->grid) {
            auto *g = c->grid.get();
            ui->partial = true;
            ui->clone = c->Clone(nullptr, true);
            ui->clone->grid = make_shared<Grid>(g->xs, g->ys, ui->clone.get());
            g->CloneFields(ui->clone->grid.get());
            ui->pending.resize(g->cells.size());
            ui->estimated_size = sizeof(Cell) + c->text.EstimatedMemoryUse() + sizeof(Grid);
            foreachcellingrid(gc, g) {
                if (x >= scope->x && x < scope->x + scope->xs && y >= scope->y &&
                    y < scope->y + scope->ys) {
                    auto &k = ui->clone->grid->C(x, y);
                    k = gc->Clone(ui->clone.get(), !recursive);
                    ui->estimated_size += recursive ? k->EstimatedMemoryUse()
                                                    : sizeof(Cell) + k->text.EstimatedMemoryUse();
                } else {
                    ui->pending[x + y * g->xs] = gc.get();
                    gc->reusedbyundo = true;
                }
            }
            pendingundo.push_back(ui.get());
        } else {
            ui->clone = c->Clone(nullptr);
            ui->estimated_size = ui->clone->EstimatedMemoryUse();
        }
        ui->sel = selected;
        ui->cloned_from = (uintptr_t)c;
        if (undogroup == 2) { newgeneration = false; }
        if (undogroup == 1) { undogroup = 2; }
        if (!undolist.empty()) {
            ui->generation = undolist.back()->generation + (newgeneration ? 1 : 0);
        }
        CreatePath(c, ui->path);
        if (selected.grid != nullptr) { CreatePath(selected.grid->cell, ui->selpath); }
        undolist.push_back(std::move(ui));
        size_t total_usage = 0;
        size_t old_list_size = undolist.size();
        // Cull undolist. Always at least keeps last item.
        for (auto i = static_cast<int>(undolist.size()) - 1; i >= 0; i--) {
            // Cull old items if using more than 100MB or 1000 items, whichever comes first.
            // TODO: make configurable?
            if (total_usage < 100 * 1024 * 1024 && undolist.size() - i < 1000) {
                total_usage += undolist[i]->estimated_size;
            } else {
                undolist.erase(undolist.begin(), undolist.begin() + i + 1);
                break;
            }
        }
        size_t items_culled = old_list_size - undolist.size();
        undolistsizeatfullsave -= items_culled;  // Allowed to go < 0
        undolistsizeatedit -= items_culled;
    }

    // The partial snapshots whose left out cells are still those of their document, see
    // FinishUndo().
    static inline vector<UndoItem *> pendingundo;

    // The cells that a partial snapshot leaves out may be deleted by the action it is for: then
    // they are copied before they are gone, as they weren't changed.
    static void RescueForUndo(Cell *c) {
        for (auto *ui : pendingundo) {
            if (ui->pendingpos.empty()) {
                loopv(i, ui->pending) if (ui->pending[i]) { ui->pendingpos[ui->pending[i]] = i; }
            }
            if (auto it = ui->pendingpos.find(c); it != ui->pendingpos.end()) {
                ui->clone->grid->cells[it->second] = c->Clone(ui->clone.get());
                ui->pending[it->second] = nullptr;
                return;
            }
        }
    }

    static void ForgetPendingUndo(UndoItem *ui) {
        if (std::erase(pendingundo, ui) == 0) { return; }
        for (auto *c : ui->pending) {
            if (c != nullptr) { c->reusedbyundo = false; }
        }
        ui->pending.clear();
        ui->pendingpos.clear();
    }

    // Once the action of a partial snapshot is done, before anything else can change the
    // document, what it shares with the document is looked up by position in the grid of the
    // cell it is for. What isn't in that grid anymore is copied, unless the action deleted it.
    void FinishUndo() {
        if (pendingundo.empty()) { return; }
        for (auto &ui : undolist) {
            if (std::ranges::find(pendingundo, ui.get()) == pendingundo.end()) { continue; }
            auto *g = WalkPath(ui->path)->grid.get();
            unordered_map<void *, int> pos;
            if (g != nullptr) {
                loopv(j, g->cells) {
                    pos[g->cells[j].get()] = j;
                    if (g->cells[j]->grid) { pos[g->cells[j]->grid.get()] = j; }
                }
            }
            auto *k = ui->clone.get();
            ui->reuse.assign(k->grid->cells.size(), -1);
            loopv(i, ui->reuse) {
                auto &kc = k->grid->cells[i];
                if (auto *c = ui->pending[i]) {
                    if (auto it = pos.find(c); it != pos.end()) {
                        ui->reuse[i] = it->second;
                    } else {
                        kc = c->Clone(k);
                    }
                } else if (kc->grid) {
                    if (auto it = pos.find(kc->grid.get()); it != pos.end()) {
                        ui->reuse[i] = it->second;
                        kc->grid = nullptr;
                    } else if (kc->grid.use_count() > 1) {
                        kc = kc->Clone(k);
                    } else {
                        Adopt(kc.get());
                    }
                }
            }
            ForgetPendingUndo(ui.get());
            ui->estimated_size = k->EstimatedMemoryUse() + ui->reuse.size() * sizeof(int);
        }
    }

    // Makes c the cell of the grid it got from another cell.
    static void Adopt(Cell *c) {
        c->grid->cell = c;
        for (auto &gc : c->grid->cells) gc->parent = c;
    }

    void RefreshImageRefCount() const {
        loopv(i, sys->imagelist) sys->imagelist[i]->trefc = 0;
        root->ImageRefCount();
    }

    // Writes what follows the header of a file: head is stored as it is, body compressed.
    void Write(wxOutputStream &head, wxOutputStream &body) {
        Cell *ocs = nullptr;
        if (selected.xs != 0 || selected.ys != 0) {
            ocs = selected.grid
                      ->C(selected.x != selected.grid->xs ? selected.x : selected.x - 1,
                          selected.y != selected.grid->ys ? selected.y : selected.y - 1)
                      .get();
        }
        wxDataOutputStream sos(head);
        sos.Write8(selected.xs);
        sos.Write8(selected.ys);
        sos.Write8(ocs != nullptr ? drawpath.size() : 0);  // zoom level
        sos.Write8(autohtmlexport | static_cast<int>(autopdfexport) << 2);
        RefreshImageRefCount();
        int realindex = 0;
        loopv(i, sys->imagelist) {
            if (auto &image = *sys->imagelist[i]; image.trefc) {
                head.PutC(image.type);
                sos.WriteDouble(image.display_scale);
                wxInt64 imagelen(image.data.size());
                sos.Write64(imagelen);
                head.Write(image.data.data(), imagelen);
                image.savedindex = realindex++;
            }
        }
        head.Write("D", 1);
        wxDataOutputStream dos(body);
        root->Save(dos, ocs);
        for (auto &[tag, colors] : tags) {
            auto &[cellcolor, textcolor] = colors;
            dos.WriteString(tag);
            dos.Write32(cellcolor);
            dos.Write32(textcolor);
        }
        dos.WriteString(wxEmptyString);
    }

    // A program that syncs files, such as that of Google Drive, or scans them for viruses may keep
    // a file from being written or renamed on Windows, but usually only for a moment.
    static bool RetryWhileLocked(const std::function<bool()> &action) {
        loop(i, 10) {
            {
                wxLogNull nolog;
                if (action()) { return true; }
            }
            wxMilliSleep(100);
        }
        return action();
    }

    // Writes what Write() put into memory, next to the file first, so that a write that is
    // cut short leaves the file as it was. Calls nothing of the GUI. Returns an error, or nothing.
    static wxString WriteSave(const wxString &filename, bool istempfile, bool makebak,
                              const Encryption *encryption, const vector<uint8_t> &head,
                              const vector<uint8_t> &body) {
        auto targetfilename = istempfile ? Shared::TmpName(filename) : filename;
        auto savefilename = Shared::NewName(targetfilename);
        auto written = false;
        {
            wxFFile file;
            RetryWhileLocked([&] { return file.Open(savefilename, "wb"); });
            wxFFileOutputStream fos(file);
            if (!file.IsOpened()) { return _("Error writing to file."); }
            fos.Write("TSFF", 4);
            char vers = TS_VERSION;
            fos.Write(&vers, 1);
            fos.PutC(encryption ? Encryption::method : 0);
            // With a password, the rest is encrypted as a whole once written.
            wxMemoryOutputStream mos;
            auto &os = encryption ? static_cast<wxOutputStream &>(mos) : fos;
            os.Write(head.data(), head.size());
            {
                wxZlibOutputStream zos(os, 9);
                if (!zos.IsOk()) { return _("Zlib error while writing file."); }
                zos.Write(body.data(), body.size());
            }
            if (encryption) {
                vector<uint8_t> encrypted(mos.GetLength());
                mos.CopyTo(encrypted.data(), encrypted.size());
                if (!encryption->Write(fos, encrypted)) { return _("Error encrypting file."); }
            }
            // On a full disk, the writes above fail, or only this one of what they buffered.
            written = fos.IsOk() && fos.GetFile()->Flush();
        }
        // The file as it was is worth more than part of the new one in its place.
        if (!written) {
            ::wxRemoveFile(savefilename);
            return _("Error writing to file.");
        }
        if (!istempfile && ::wxFileExists(filename)) {
            // On the first save with a password, a backup would keep the contents readable.
            if (encryption && !Encryption::IsEncrypted(filename)) {
                ::wxRemoveFile(Shared::BakName(filename));
            } else if (makebak) {
                ::wxRemoveFile(Shared::BakName(filename));
                RetryWhileLocked(
                    [&] { return ::wxRenameFile(filename, Shared::BakName(filename)); });
            }
        }
        if (!RetryWhileLocked([&] { return ::wxRenameFile(savefilename, targetfilename, true); })) {
            return _("Error renaming temporary file.");
        }
        if (!istempfile && ::wxFileExists(Shared::TmpName(filename))) {
            ::wxRemoveFile(Shared::TmpName(filename));
        }
        return {};
    }

    // What Read() found besides the cells: the cell selected when saved, the size of the selection,
    // the zoom level, and how much was read.
    struct Loaded {
        Cell *selected {nullptr};
        int xs {1}, ys {1}, zoomlevel {0}, numcells {0}, textbytes {0};
        bool imagesfailed {false};  // shown as red squares
    };

    // Reads a TreeSheets file. Of an encrypted one, without password, askpassword asks for it,
    // again after a wrong one (with again), until it returns false. Returns an error, or nothing.
    wxString Read(wxInputStream &ffis, const wxString *password,
                  const std::function<bool(bool again, wxString &password)> &askpassword,
                  Loaded &loaded) {
        auto &version = sys->versionlastloaded;
        char buf[4] {};
        ffis.Read(buf, 4);
        if (strncmp(buf, "TSFF", 4) != 0) { return _("Not a TreeSheets file."); }
        ffis.Read(&version, 1);
        if (version > TS_VERSION) { return _("File of newer version."); }
        vector<uint8_t> body;
        if (version >= 30) {
            auto method = ffis.GetC();
            if (method == Encryption::method) {
                encryption = make_unique<Encryption>();
                if (!encryption->Read(ffis, version, body)) { return _("File corrupted!"); }
                if (password && !encryption->Decrypt(*password, body)) {
                    return _("Wrong password (or the file is corrupted).");
                }
                for (auto again = false; !password; again = true) {
                    wxString entered;
                    if (!askpassword(again, entered)) { return _("Open file cancelled."); }
                    if (encryption->Decrypt(entered, body)) { break; }
                }
            } else if (method != 0) {
                return _("File corrupted!");
            }
        }
        // Of an encrypted file, the decrypted rest.
        wxMemoryInputStream mis(body.data(), body.size());
        auto &fis = encryption ? static_cast<wxInputStream &>(mis) : ffis;
        wxDataInputStream dis(fis);
        loaded.xs = version >= 21 ? dis.Read8() : 1;
        loaded.ys = version >= 21 ? dis.Read8() : 1;
        loaded.zoomlevel = version >= 23 ? dis.Read8() : 0;
        auto autoexport = version >= 30
                              ? dis.Read8()
                              : sys->autohtmlexport | static_cast<int>(sys->autopdfexport) << 2;
        sys->fakelasteditonload = wxDateTime::Now().GetValue();
        sys->loadimageids.clear();
        for (;;) {
            fis.Read(buf, 1);
            // Read() leaves buf untouched at EOF, so without this a truncated file would keep
            // seeing the previous block header and loop forever.
            if (fis.LastRead() != 1) { return _("File corrupted!"); }
            switch (*buf) {
                case 'I':
                case 'J': {
                    char iti = *buf;
                    if (version < 9) { dis.ReadString(); }
                    auto sc = version >= 19 ? dis.ReadDouble() : 1.0;
                    vector<uint8_t> image_data;
                    if (version >= 22) {
                        auto imagelen = static_cast<size_t>(dis.Read64());
                        auto filelen = fis.GetLength();
                        if (filelen == wxInvalidOffset || imagelen > static_cast<size_t>(filelen)) {
                            return _("File corrupted!");
                        }
                        image_data.resize(imagelen);
                        fis.Read(image_data.data(), imagelen);
                    } else {
                        off_t beforeimage = fis.TellI();

                        if (iti == 'I') {
                            uchar header[8];
                            fis.Read(header, 8);
                            uchar expected[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
                            if (memcmp(header, expected, 8) != 0) {
                                return _("Corrupt PNG header.");
                            }
                            dis.BigEndianOrdered(true);
                            for (;;) {  // Skip all chunks.
                                wxInt32 len = dis.Read32();
                                char fourcc[4];
                                fis.Read(fourcc, 4);
                                // Else a truncated or corrupt file would loop forever.
                                if (fis.LastRead() != 4 || len < 0) {
                                    return _("Corrupt PNG header.");
                                }
                                fis.SeekI(len, wxFromCurrent);  // skip data
                                dis.Read32();                   // skip CRC
                                if (memcmp(fourcc, "IEND", 4) == 0) { break; }
                            }
                        } else if (iti == 'J') {
                            // Where the JPEG ends, only its decoder (of the GUI) knows.
                            #if wxUSE_GUI
                                wxImage im;
                                im.LoadFile(fis);
                                if (!im.IsOk()) { return _("JPEG file is corrupted!"); }
                            #else
                                return _(
                                    "Found an image type that is not defined in this program.");
                            #endif
                        }

                        off_t afterimage = fis.TellI();
                        fis.SeekI(beforeimage);
                        auto sz = afterimage - beforeimage;
                        image_data.resize(sz);
                        fis.Read(image_data.data(), sz);
                        fis.SeekI(afterimage);
                    }
                    if (!fis.IsOk()) {
                        image_data.clear();
                        loaded.imagesfailed = true;
                    }

                    sys->loadimageids.push_back(
                        sys->AddImageToList(sc, std::move(image_data), iti));
                    break;
                }

                case 'D': {
                    wxZlibInputStream zis(fis);
                    if (!zis.IsOk()) { return _("Cannot decompress file."); }
                    wxDataInputStream dis(zis);
                    root.reset(Cell::LoadWhich(dis, nullptr, loaded.numcells, loaded.textbytes,
                                               loaded.selected));
                    // The rest of the program assumes the root cell has a grid. Where the data
                    // is cut off or damaged, the cells from there on read as empty ones. Not
                    // checked after the tags: files exist whose list of them has no end.
                    if (!root || !root->grid || !zis.IsOk()) { return _("File corrupted!"); }
                    autohtmlexport = autoexport & 3;
                    autopdfexport = (autoexport & 4) != 0;
                    if (version >= 11) {
                        for (;;) {
                            auto tag = dis.ReadString();
                            if (tag.IsEmpty()) { break; }
                            Text::FilterControls(tag);
                            tags[tag] = {version >= 24 ? dis.Read32() : g_cellcolor_default,
                                         version >= 24 ? dis.Read32() : g_tagtextcolor_default};
                        }
                    }
                    return {};
                }

                default: return _("Corrupt block header.");
            }
        }
    }

    // The actions on the cells (A_* and the like), apart from those of the GUI (see
    // Document::Action()), by what they need: nothing, a selection, a cell or a whole grid, one
    // cell, editing its text. Returns what to tell the user, or nothing.
    virtual wxString Action(int action, bool recursive = false) {
        switch (action) {
            case wxID_EXECUTE: {
                root->AddUndo(this);
                auto &ev = sys->evaluator;
                vars = ev.Eval(root.get());
                formulasdirty = true;
                root->ResetChildren();
                SetSelect();
                // Select the cell where the first error happened, if it is still there.
                loopallcells(c) if (c == ev.failedcell) {
                    SetSelect(c->parent->grid->FindCell(c));
                    break;
                }
                UpdateLayout();
                if (selected.grid) { ScrollOrZoom(); }
                Refresh();
                switch (ev.failure) {
                    case treesheets::Evaluator::FAIL_UNKNOWNOP:
                        return wxString::Format(_("Evaluation error: unknown operation \"%s\""),
                                                ev.failedname);
                    case treesheets::Evaluator::FAIL_NOINPUT:
                        return wxString::Format(
                            _("Evaluation error: nothing for \"%s\" to work on"), ev.failedname);
                    case treesheets::Evaluator::FAIL_NOARGUMENT:
                        return wxString::Format(
                            _("Evaluation error: \"%s\" is missing an argument"), ev.failedname);
                    case treesheets::Evaluator::FAIL_NOVARIABLE:
                        return wxString::Format(
                            _("Evaluation error: the variable \"%s\" has no value"), ev.failedname);
                    default: return _("Evaluation finished.");
                }
            }

            case A_CLRVIEW: {
                root->AddUndo(this);
                CollectCells(root.get());
                // Views in views first, as clearing the outer ones deletes them.
                loopvrev(i, itercells) {
                    auto *c = itercells[i];
                    if (c->celltype != CT_VIEWH && c->celltype != CT_VIEWV) { continue; }
                    if (selected.grid && c->parent != nullptr &&
                        (selected.GetCell() == c || selected.grid->cell == c ||
                         c->IsParentOf(selected.grid->cell))) {
                        SetSelect(c->parent->grid->FindCell(c));
                    }
                    c->Clear();
                }
                root->ResetChildren();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case A_SEARCHNEXT:
            case A_SEARCHPREV: return SearchNext(true, action == A_SEARCHPREV);

            case wxID_UNDO:
                if (!undolist.empty()) {
                    Undo(undolist, redolist);
                    return wxEmptyString;
                } else {
                    return _("Nothing more to undo.");
                }

            case wxID_REDO:
                if (!redolist.empty()) {
                    Undo(redolist, undolist, true);
                    return wxEmptyString;
                } else {
                    return _("Nothing more to redo.");
                }
        }

        if (selected.grid == nullptr) { return NoSel(); }

        auto *cell = selected.GetCell();

        switch (action) {
            case wxID_CUT:
            case wxID_COPY:
            case A_COPYWI:
            case A_COPYCT:
                if (selected.Thin()) { return NoThin(); }
                if (selected.TextEdit() && selected.cursor == selected.cursorend) {
                    return _("No text selected.");
                }
                Copy(action);
                if (action == wxID_CUT) {
                    if (!selected.TextEdit()) {
                        selected.grid->MultiCellDelete(this, selected);
                        SetSelect(selected);
                    } else if (cell != nullptr) {
                        cell->AddUndo(this, true);
                        cell->text.Backspace(selected);
                    }
                    UpdateLayout();
                    Refresh();
                }
                ZoomOutIfNoGrid();
                return wxEmptyString;

            case wxID_SELECTALL:
                selected.SelAll();
                Refresh();
                SelectionChanged();
                return wxEmptyString;

            case A_PASTESTYLE:
                if (!sys->cellclipboard) { return _("No style to paste."); }
                selected.grid->cell->AddUndo(this, selected, false);
                selected.grid->SetStyles(selected, sys->cellclipboard.get());
                loopallcellssel(c, false) c->ResetLayout();
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_UP:
            case A_DOWN:
            case A_LEFT:
            case A_RIGHT:
                // Left on the top thin line or Up on the leftmost one, at its start, goes to the
                // parent, as there's nowhere else to go.
                if (selected.Thin() && selected.x == 0 && selected.y == 0 &&
                    selected.grid->cell->parent != nullptr &&
                    (action == A_LEFT ? selected.ys == 0 : action == A_UP && selected.xs == 0)) {
                    return Action(A_CANCELEDIT);
                }
                Cursor(action, false, false);
                return wxEmptyString;

            case A_MUP:
            case A_MDOWN:
            case A_MLEFT:
            case A_MRIGHT:
                Cursor(action - A_MUP + A_UP, true, false);
                return wxEmptyString;

            case A_SUP:
            case A_SDOWN:
            case A_SLEFT:
            case A_SRIGHT:
                Cursor(action - A_SUP + A_UP, false, true);
                return wxEmptyString;

            case A_SCLEFT:
            case A_SCRIGHT:
            case A_SCUP:
            case A_SCDOWN:
                if (!selected.TextEdit()) {
                    bool horiz = (action == A_SCLEFT || action == A_SCRIGHT);
                    bool ismin = (action == A_SCLEFT || action == A_SCUP);

                    int &pos = horiz ? selected.x : selected.y;
                    int &ext = horiz ? selected.xs : selected.ys;
                    int gridmax = horiz ? selected.grid->xs : selected.grid->ys;

                    if (ismin) {
                        // Keep the far end of the selection where it is, and leave a thin
                        // selection at the first row/column alone: it has nothing to extend
                        // over, and would end up pointing at no cells at all.
                        if (auto newext = pos + ext; newext > 0) {
                            ext = newext;
                            pos = 0;
                        }
                    } else {
                        ext = gridmax - pos;
                    }

                    SelectionChanged();
                    Refresh();
                } else if (action == A_SCLEFT || action == A_SCRIGHT) {
                    Cursor(action - A_SCUP + A_UP, true, true);
                }
                return wxEmptyString;

            case A_CANCELEDIT:
                if (selected.TextEdit()) { break; }
                if (selected.grid->cell->parent != nullptr) {
                    SetSelect(selected.grid->cell->parent->grid->FindCell(selected.grid->cell));
                } else {
                    selected.SelAll();
                }
                ScrollOrZoom();
                return wxEmptyString;

            case A_ENTERGRID:
                if ((cell = selected.ThinExpand(this)) == nullptr) { return OneCell(); }
                return EnterGrid(cell);

            case A_ENTERCELL:
            case A_ENTERCELL_JUMPTOEND:
            case A_ENTERCELL_JUMPTOSTART:
            case A_PROGRESSCELL: {
                if ((cell = selected.ThinExpand(this, action == A_ENTERCELL_JUMPTOSTART)) ==
                    nullptr) {
                    return OneCell();
                }
                if (selected.TextEdit()) {
                    Cursor(action == A_PROGRESSCELL ? A_RIGHT : A_DOWN, false, false, true);
                } else {
                    selected.EnterEdit(
                        action == A_ENTERCELL_JUMPTOEND ? static_cast<int>(cell->text.t.Len()) : 0,
                        static_cast<int>(cell->text.t.Len()));
                    UpdateLayout();
                    ScrollIfSelectionOutOfView();
                    Refresh();
                }
                return wxEmptyString;
            }

            case A_HOME:
            case A_END:
            case A_CHOME:
            case A_CEND:
                if (selected.TextEdit()) { break; }
                selected.HomeEnd(action == A_HOME || action == A_CHOME);
                ScrollIfSelectionOutOfView();
                Refresh();
                return wxEmptyString;

            case A_BACKSPACE:
                if (selected.Thin()) {
                    if (selected.xs != 0) {
                        DelRowCol(selected.y, 0, selected.grid->ys, 1, -1, selected.y - 1, 0, -1);
                    } else {
                        DelRowCol(selected.x, 0, selected.grid->xs, 1, selected.x - 1, -1, -1, 0);
                    }
                } else if (cell != nullptr && selected.TextEdit()) {
                    if (selected.cursorend == 0) { return wxEmptyString; }
                    cell->AddUndo(this, true);
                    cell->text.Backspace(selected);
                    UpdateLayout();
                    Refresh();
                } else {
                    selected.grid->MultiCellDelete(this, selected);
                    SetSelect(selected);
                    UpdateLayout();
                    Refresh();
                }
                ZoomOutIfNoGrid();
                return wxEmptyString;

            case A_DELETE:
                if (selected.Thin()) {
                    if (selected.xs != 0) {
                        DelRowCol(selected.y, selected.grid->ys, selected.grid->ys, 0, -1,
                                  selected.y, 0, -1);
                    } else {
                        DelRowCol(selected.x, selected.grid->xs, selected.grid->xs, 0, selected.x,
                                  -1, -1, 0);
                    }
                } else if (cell != nullptr && selected.TextEdit()) {
                    if (selected.cursor == cell->text.t.Len()) { return wxEmptyString; }
                    cell->AddUndo(this, true);
                    cell->text.Delete(selected);
                    UpdateLayout();
                    Refresh();
                } else {
                    selected.grid->MultiCellDelete(this, selected);
                    SetSelect(selected);
                    UpdateLayout();
                    Refresh();
                }
                ZoomOutIfNoGrid();
                return wxEmptyString;

            case A_DELETE_WORD:
                if (cell != nullptr && selected.TextEdit()) {
                    if (selected.cursor == cell->text.t.Len()) { return wxEmptyString; }
                    cell->AddUndo(this, true);
                    cell->text.DeleteWord(selected);
                    UpdateLayout();
                    Refresh();
                }
                ZoomOutIfNoGrid();
                return wxEmptyString;

            case A_COLLAPSE: {
                if (selected.Thin()) { return NoThin(); }
                if (selected.xs * selected.ys == 1) {
                    return _("More than one cell must be selected.");
                }
                auto *fc = selected.GetFirst();
                wxString ct = "";
                loopallcellssel(ci, true) if (ci != fc && !ci->text.t.IsEmpty()) {
                    ct += " " + ci->text.t;
                }
                if (!fc->HasContent() && ct.IsEmpty()) {
                    return _("There is no content to collapse.");
                }
                fc->parent->AddUndo(this);
                fc->text.t += ct;
                loopallcellssel(ci, false) if (ci != fc) { ci->Clear(); }
                Selection deletesel(
                    selected.grid,
                    selected.x + static_cast<int>(selected.xs > 1),  // sidestep is possible?
                    selected.y + static_cast<int>(selected.ys > 1),
                    selected.xs - static_cast<int>(selected.xs > 1),
                    selected.ys - static_cast<int>(selected.ys > 1));
                selected.grid->MultiCellDeleteSub(this, deletesel);
                SetSelect(Selection(selected.grid, selected.x, selected.y, 1, 1));
                fc->ResetLayout();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case wxID_BOLD:
            case wxID_ITALIC:
            case A_TT:
            case wxID_UNDERLINE:
            case wxID_STRIKETHROUGH:
                selected.grid->SetStyle(this, selected, ActionStyle(action), recursive);
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_INCSIZE:
            case A_DECSIZE: return ResizeText(action == A_INCSIZE ? 1 : -1, true);
            case A_INCSIZENH:
            case A_DECSIZENH: return ResizeText(action == A_INCSIZENH ? 1 : -1, false);
            case A_INCWIDTH:
            case A_DECWIDTH: return ResizeColumns(action == A_INCWIDTH ? 1 : -1, true);
            case A_INCWIDTHNH:
            case A_DECWIDTHNH: return ResizeColumns(action == A_INCWIDTHNH ? 1 : -1, false);

            case A_RESETSIZE:
            case A_RESETWIDTH:
            case A_RESETSTYLE:
            case A_RESETCOLOR:
            case A_LASTIMAGE:
                selected.grid->cell->AddUndo(this, selected, true);
                loopallcellssel(c, true) switch (action) {
                    case A_RESETSIZE: c->text.relsize = 0; break;
                    case A_RESETWIDTH:
                        for (int x = selected.x; x < selected.x + selected.xs; x++) {
                            selected.grid->colwidths[x] = sys->defaultmaxcolwidth;
                        }
                        if (recursive && c->grid) {
                            ranges::fill(c->grid->colwidths, sys->defaultmaxcolwidth);
                        }
                        selected.grid->cell->ResetLayout();
                        break;
                    case A_RESETSTYLE:
                        c->text.ResetStyle();
                        c->textalign = TEXTALIGN_AUTO;
                        c->vertalign = VERTALIGN_AUTO;
                        break;
                    case A_RESETCOLOR:
                        if (c->IsTag(this)) {
                            tags[c->text.t] = {g_cellcolor_default, g_tagtextcolor_default};
                        } else {
                            c->textcolor = g_textcolor_default;
                            c->text.ClearRunColors();
                        }
                        c->cellcolor = g_cellcolor_default;
                        if (c->grid) { c->grid->bordercolor = g_bordercolor_default; }
                        break;
                    case A_LASTIMAGE:
                        if (sys->lastimage != nullptr) { c->text.image = sys->lastimage; }
                        break;
                }
                // A width applies to all cells of the column.
                if (action == A_RESETWIDTH) {
                    selected.grid->ResetResized(
                        Selection(selected.grid, selected.x, 0, selected.xs, selected.grid->ys),
                        recursive);
                } else {
                    loopallcellssel(c, false) c->ResetChildren();
                }
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_IMAGESCN: {
                ReplaceSelectedImages([](const Image &image) {
                    return NewImage(sys->dipscale, vector<uint8_t>(image.data),
                                    image.type);
                });
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            // Like picking the color from the dropdown.
            case A_LASTCELLCOLOR: return SetColor(A_CELLCOLOR, sys->lastcellcolor, recursive);
            case A_LASTTEXTCOLOR: return SetColor(A_TEXTCOLOR, sys->lasttextcolor, recursive);
            case A_LASTBORDCOLOR: return SetColor(A_BORDCOLOR, sys->lastbordcolor, recursive);

            case A_BROWSE: {
                // The link at the cursor, or the first one of the selected cell, if any.
                if (auto *c = selected.GetCell(); c != nullptr && !c->text.links.empty()) {
                    auto *k = selected.TextEdit() ? c->text.links.At(selected.cursor)
                                                  : &c->text.links.v[0];
                    if (k == nullptr && selected.cursor > 0) {
                        k = c->text.links.At(selected.cursor - 1);
                    }
                    if (k != nullptr) { return FollowLink(c, *k); }
                }
                wxString returnmessage = "";
                int counter = 0;
                loopallcellssel(c, false) {
                    if (counter >= g_max_launches) {
                        returnmessage = _("Maximum number of launches reached.");
                        break;
                    }
                    if (!Launch(c->text.ToText(0, selected, A_EXPTEXT), false)) {
                        returnmessage = _("The browser could not open at least one link.");
                    } else {
                        counter++;
                    }
                }
                return returnmessage;
            }

            case A_BROWSEF: {
                wxString returnmessage = "";
                int counter = 0;
                loopallcellssel(c, false) {
                    if (counter >= g_max_launches) {
                        returnmessage = _("Maximum number of launches reached.");
                        break;
                    }
                    if (!OpenFile(c->text.ToText(0, selected, A_EXPTEXT))) {
                        returnmessage = _("At least one file could not be opened.");
                    } else {
                        counter++;
                    }
                }
                return returnmessage;
            }

            case A_TOGGLECHECK: return ToggleCheck(false);

            case A_ALIGNAUTO:
            case A_ALIGNLEFT:
            case A_ALIGNCENTER:
            case A_ALIGNRIGHT:
                selected.grid->SetTextAlign(this, selected, action - A_ALIGNAUTO + TEXTALIGN_AUTO,
                                            recursive);
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_VALIGNAUTO:
            case A_ALIGNTOP:
            case A_ALIGNMIDDLE:
            case A_ALIGNBOTTOM:
                selected.grid->SetVertAlign(this, selected, action - A_VALIGNAUTO + VERTALIGN_AUTO,
                                            recursive);
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_MARKDATA:
            case A_MARKVARD:
            case A_MARKVARU:
            case A_MARKVIEWH:
            case A_MARKVIEWV:
            case A_MARKCODE:
            case A_MARKFORMULA: {
                int newcelltype = MarkCellType(action);
                selected.grid->cell->AddUndo(this);
                loopallcellssel(c, false) {
                    c->celltype = (newcelltype == CT_CODE) ? sys->evaluator.InferCellType(c->text)
                                                           : newcelltype;
                    c->SyncFormula();
                }
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case A_IMAGER: {
                selected.grid->cell->AddUndo(this, selected, false);
                selected.grid->ClearImages(selected);
                loopallcellssel(c, false) c->ResetLayout();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case A_SORTD: return Sort(true);
            case A_SORT: return Sort(false);

            case A_SCOLS:
                selected.ExitEdit();
                selected.y = 0;
                selected.ys = selected.grid->ys;
                Refresh();
                return wxEmptyString;

            case A_SROWS:
                selected.ExitEdit();
                selected.x = 0;
                selected.xs = selected.grid->xs;
                Refresh();
                return wxEmptyString;

            case A_BORD0:
            case A_BORD1:
            case A_BORD2:
            case A_BORD3:
            case A_BORD4:
            case A_BORD5:
                selected.grid->cell->AddUndo(
                    this, recursive ? selected.grid->SelectAll() : Selection(), recursive);
                selected.grid->SetBorder(action - A_BORD0 + 1, recursive);
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_WRAP:
                if (selected.Thin()) { return NoThin(); }
                selected.Wrap(this);
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_INDENT: return Indent(false);
            case A_OUTDENT: return Indent(true);

            case A_MINISIZE: {
                selected.grid->cell->AddUndo(this, selected, true);
                CollectCellsSel(false);
                vector<Cell *> outer;
                outer.insert(outer.end(), itercells.begin(), itercells.end());
                for (auto *o : outer) {
                    if (o->grid) {
                        loopcellsin(o, c) if (_i != 0) {
                            c->text.relsize =
                                g_deftextsize - g_mintextsize() - (sys->shrinktext ? c->Depth() : 0);
                        }
                    }
                }
                outer.clear();
                loopallcellssel(c, false) c->ResetChildren();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case A_FOLD:
            case A_FOLDALL:
            case A_UNFOLDALL: {
                // Toggling folds all of the selected grids, unless they are all folded already.
                auto fold = action == A_FOLDALL || (action == A_FOLD && AnyUnfoldedInSelection());
                loopallcellssel(c, action != A_FOLD) if (c->grid) {
                    c->AddUndo(this, Selection(), false);
                    c->grid->folded = fold;
                }
                UpdateLayout();
                ScrollIfSelectionOutOfView();
                Refresh();
                return wxEmptyString;
            }

            case A_DELGRID: {
                CollectCellsSel(false);
                if (std::ranges::none_of(itercells, [](Cell *c) { return c->grid != nullptr; })) {
                    return NoGrid();
                }
                selected.grid->cell->AddUndo(this, selected, false);
                for (auto c : itercells) {
                    c->grid = nullptr;
                    c->ResetLayout();
                }
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }

            case A_TAGADD: {
                loopallcellssel(c, false) {
                    if (c->text.t.IsEmpty()) { continue; }
                    tags[c->text.t] = {c->cellcolor, c->textcolor};
                }
                Refresh();
                return wxEmptyString;
            }

            case A_TAGREMOVE: {
                loopallcellssel(c, false) tags.erase(c->text.t);
                Refresh();
                return wxEmptyString;
            }

            case A_TRANSPOSE: {
                if (selected.Thin()) { return NoThin(); }
                auto *ac = selected.grid->cell;
                ac->AddUndo(this);
                if (selected.IsAll()) {
                    ac->grid->Transpose();
                    SetSelect(ac->parent != nullptr ? ac->parent->grid->FindCell(ac) : Selection());
                } else {
                    loopallcellssel(c, false) if (c->grid) { c->grid->Transpose(); }
                }
                ac->ResetChildren();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }
        }

        if (cell != nullptr || (cell == nullptr && selected.IsAll())) {
            auto *ac = cell != nullptr ? cell : selected.grid->cell;
            switch (action) {
                case A_HIFY:
                    if (!ac->grid) { return NoGrid(); }
                    if (!ac->grid->IsTable()) {
                        return _(
                            "Selected grid is not a table: cells must not already have sub-grids.");
                    }
                    ac->AddUndo(this);
                    ac->grid->Hierarchify(this);
                    ac->ResetChildren();
                    SetSelect();
                    UpdateLayout();
                    Refresh();
                    return wxEmptyString;

                case A_FLATTEN: {
                    if (!ac->grid) { return NoGrid(); }
                    ac->AddUndo(this);
                    auto rows = ac->grid->Flatten();
                    size_t width = 0;
                    for (auto &row : rows) { width = max(width, row.size()); }
                    auto g =
                        make_shared<Grid>(static_cast<int>(width), static_cast<int>(rows.size()));
                    g->InitCells();
                    loopv(y, rows) loopv(x, rows[y]) if (auto *from = rows[y][x]) {
                        auto *c = g->C(x, y).get();
                        c->CloneStyleFrom(from);
                        c->drawstyle = DS_GRID;
                        c->text = from->text;
                        c->text.cell = c;
                        c->note = from->note;
                    }
                    ac->grid = g;
                    g->ReParent(ac);
                    ac->ResetChildren();
                    SetSelect();
                    UpdateLayout();
                    Refresh();
                    return wxEmptyString;
                }
            }
        }

        if (cell == nullptr) { return OneCell(); }

        switch (action) {
            case A_LINK:
            case A_LINKIMG:
            case A_LINKREV:
            case A_LINKIMGREV: {
                if ((action == A_LINK || action == A_LINKREV) && cell->text.t.IsEmpty()) {
                    return _("No text in this cell.");
                }
                if ((action == A_LINKIMG || action == A_LINKIMGREV) &&
                    cell->text.image == nullptr) {
                    return _("No image in this cell.");
                }
                bool t1 = false;
                bool t2 = false;
                auto *link = root->FindLink(selected, cell, nullptr, t1, t2,
                                            action == A_LINK || action == A_LINKIMG,
                                            action == A_LINKIMG || action == A_LINKIMGREV);
                if (link == nullptr || link->parent == nullptr) {
                    return _("No matching cell found!");
                }
                SetSelect(link->parent->grid->FindCell(link));
                ScrollOrZoom(true);
                return wxEmptyString;
            }

            case A_HSWAP: {
                auto *pp = cell->parent->parent;
                if (pp == nullptr) { return _("Cannot move this cell up in the hierarchy."); }
                // Moving an empty cell up can leave an empty one in its place, which would be found
                // and moved up again, forever.
                if (cell->text.t.IsEmpty()) { return _("Can only swap a cell that has text."); }
                if (pp->grid->xs != 1 && pp->grid->ys != 1) {
                    return _("Can only move this cell into a Nx1 or 1xN grid.");
                }
                if (cell->parent->grid->xs != 1 && cell->parent->grid->ys != 1) {
                    return _("Can only move this cell from a Nx1 or 1xN grid.");
                }
                pp->AddUndo(this);
                SetSelect(pp->grid->HierarchySwap(cell->text.t));
                pp->ResetChildren();
                pp->ResetLayout();
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }
        }

        if (!selected.TextEdit()) { return _("only works in cell text mode"); }

        switch (action) {
            case A_SHOME:
            case A_SEND:
            case A_CHOME:
            case A_CEND:
            case A_HOME:
            case A_END: {
                switch (action) {
                    case A_SHOME:  // FIXME: this functionality is really SCHOME, SHOME should be
                                   // within line
                        selected.cursor = 0;
                        break;
                    case A_SEND: selected.cursorend = static_cast<int>(cell->text.t.Len()); break;
                    case A_CHOME: selected.cursor = selected.cursorend = 0; break;
                    case A_CEND: selected.cursor = selected.cursorend = selected.MaxCursor(); break;
                    case A_HOME: cell->text.HomeEnd(selected, true); break;
                    case A_END: cell->text.HomeEnd(selected, false); break;
                }
                ScrollIfSelectionOutOfView();
                Refresh();
                return wxEmptyString;
            }
            case A_SPLITCELL: {
                cell->AddUndo(this);
                auto part = [&](int from, int to) {
                    auto c = make_unique<Cell>(nullptr, cell);
                    c->text = cell->text;
                    c->text.cell = c.get();
                    c->text.RemoveText(to, static_cast<int>(c->text.t.Len()) - to);
                    c->text.RemoveText(0, from);
                    return c;
                };
                auto first = part(0, selected.cursor);
                auto second = part(selected.cursor, static_cast<int>(cell->text.t.Len()));
                second->text.image = nullptr;
                // An existing subgrid goes next to the one holding the split text.
                auto existing = cell->grid;
                cell->Clear();
                auto *target = cell;
                if (existing) {
                    target = cell->AddGrid(2, 1)->C(0, 0).get();
                    auto *holder = cell->grid->C(1, 0).get();
                    holder->grid = existing;
                    existing->ReParent(holder);
                }
                auto *g = target->AddGrid(2, 1);
                g->C(0, 0).reset(first.release()->SetParent(target));
                g->C(1, 0).reset(second.release()->SetParent(target));
                cell->ResetChildren();
                SetSelect(Selection(target->grid, 1, 0, 1, 1));
                selected.EnterEdit();
                UpdateLayout();
                ScrollIfSelectionOutOfView();
                Refresh();
                return wxEmptyString;
            }

            case A_CANCELEDIT:
                // Undoes all changes to the cell since its editing began, or since the last save.
                while (!undolist.empty() && EditedSinceUndo() &&
                       undolist.size() != undolistsizeatfullsave &&
                       WalkPath(undolist.back()->path) == selected.GetCell()) {
                    Undo(undolist, redolist);
                }
                selected.ExitEdit();
                UpdateLayout();
                Refresh();
                return wxEmptyString;

            case A_BACKSPACE_WORD:
                if (selected.cursorend == 0) { return wxEmptyString; }
                cell->AddUndo(this, true);
                cell->text.BackspaceWord(selected);
                UpdateLayout();
                Refresh();
                ZoomOutIfNoGrid();
                return wxEmptyString;
            default: return _("Internal error: unimplemented operation!");
        }
    }

    // Once what the user did is done: a cell whose editing ended becomes a formula if its text is
    // one now, and data if not anymore, a formula cell shows its formula while it's edited, and
    // the formulas are recalculated after changes.
    void UpdateFormulas() {
        auto *c = selected.TextEdit() ? selected.GetCell() : nullptr;
        if (c != editcell) {
            if (editcell != nullptr && editcell == textedited) {
                CollectCells(root.get());
                if (std::ranges::find(itercells, editcell) != itercells.end()) {
                    EndFormulaEdit(editcell);
                }
                textedited = nullptr;
            } else if (editcell != nullptr) {
                formulasdirty = true;  // an edited formula shows its result again
            }
            // Typing over a cell began its editing with an undo item already.
            if (editcell != nullptr) { undolistsizeatedit = undolist.size(); }
            editcell = c;
            if (c != nullptr) { BeginFormulaEdit(c); }
        }
        // Undo may have gone back to before the editing began.
        if (c == nullptr || !EditedSinceUndo()) { undolistsizeatedit = undolist.size(); }
        if (formulasdirty) { RecalcFormulas(); }
    }

    // Shows the formula instead of the result, unless undo brought back a formula being typed.
    void BeginFormulaEdit(Cell *c) {
        if (c->celltype != CT_FORMULA || !c->formula || c->text.t.StartsWith("=")) { return; }
        c->text.SetText(*c->formula);
        int len = c->text.t.Len();
        selected.cursor = selected.cursor != selected.cursorend ? 0 : len;
        selected.cursorend = len;
        c->ResetLayout();
        UpdateLayout();
        Refresh();
    }

    void EndFormulaEdit(Cell *c, bool undo = true) {
        if (c->celltype != CT_DATA && c->celltype != CT_FORMULA) { return; }
        bool isformula = Cell::IsFormulaText(c->text.t);
        if (isformula ? c->formula && *c->formula == c->text.t : c->celltype == CT_DATA) {
            formulasdirty = true;  // unchanged, a formula shows its result again
            return;
        }
        if (undo) { AddUndo(c, false); }  // undone together with the typing
        c->celltype = isformula ? CT_FORMULA : CT_DATA;
        c->formula = nullptr;
        c->SyncFormula();
    }

    // Recalculates the results of all formulas, and lays out those that changed.
    void RecalcFormulas() {
        formulasdirty = false;
        if (!sys->formulasseen) { return; }
        FormulaEvaluator fe {editcell, vars};
        loopallcells(c) {
            if (c->celltype == CT_FORMULA) {
                c->SyncFormula();
                fe.Update(c);
            }
        }
        if (fe.changed.empty()) { return; }
        for (auto *c : fe.changed) { c->ResetLayout(); }
        UpdateLayout();
        Refresh();
    }

    // Cells without sub-grids are copied as tab separated text, which spreadsheets understand,
    // and as indented text otherwise.
    wxString CopyText() {
        auto tree = selected.TextEdit();
        if (!tree && !sys->flatcopy) {
            loopallcellssel(c, false) tree = tree || c->grid;
        }
        return selected.grid->ConvertToText(selected, 0, tree ? A_EXPTEXT : A_EXPTSV, this, false,
                                            currentdrawroot, sys->flatcopy);
    }

    // Keeps just the selected text of cell c in the cell clipboard, if it has styles or links,
    // which then come along when it is pasted.
    bool CopyTextRange() {
        auto &cc = *sys->cellclipboard;
        auto len = static_cast<int>(cc.text.t.Len());
        auto from = max(selected.cursor, 0);
        auto to = min(selected.cursorend, len);
        if (from >= to || !cc.text.Rich()) { return false; }
        cc.text.RemoveText(to, len - to);
        cc.text.RemoveText(0, from);
        if (!cc.text.Rich()) { return false; }
        cc.celltype = CT_DATA;
        cc.formula = nullptr;
        cc.grid = nullptr;
        cc.text.image = nullptr;
        cc.note.Clear();
        sys->cellclipboardcolwidth = 0;
        return true;
    }

    void CopyToCellClipboard(Cell *c) {
        sys->cellclipboard = c != nullptr ? c->Clone(nullptr) : selected.grid->CloneSel(selected);
        sys->cellclipboardcolwidth = c != nullptr ? c->ColWidth() : 0;
    }

    // Copies the selection to the cell clipboard, and returns its text for that of the system.
    wxString CopyCells() {
        CopyToCellClipboard(selected.GetCell());
        auto s = CopyText();
        sys->clipboardcopy = !selected.TextEdit() || CopyTextRange() ? s : wxString();
        return s;
    }

    // Fills a selection of several cells with the copied cell or line of text, or repeats the
    // copied cells over it if they fit a whole number of times. False if they don't.
    bool PasteFill(int action, const wxString &text) {
        auto &g = selected.grid;
        if ((action == wxID_PASTE || action == A_PASTENOSTYLE) && sys->cellclipboard &&
            text == sys->clipboardcopy) {
            const Cell *cc = sys->cellclipboard.get();
            Grid *block = cc->grid && !cc->HasText() ? cc->grid.get() : nullptr;
            int bx = block ? block->xs : 1;
            int by = block ? block->ys : 1;
            if (selected.xs % bx || selected.ys % by) { return false; }
            g->cell->AddUndo(this);
            loop(y, selected.ys) loop(x, selected.xs) {
                const Cell *src = block ? block->C(x % bx, y % by).get() : cc;
                auto &c = g->C(selected.x + x, selected.y + y);
                auto clone = src->Clone(g->cell);
                if (action == A_PASTENOSTYLE) { clone->InheritStyle(c.get(), g.get()); }
                c = std::move(clone);
            }
            loop(x, selected.xs) {
                auto &width = g->colwidths[selected.x + x];
                auto w = block ? block->colwidths[x % bx] : sys->cellclipboardcolwidth;
                if (width < w) {
                    width = w;
                    g->ResetResized(Selection(g, selected.x + x, 0, 1, g->ys), false);
                }
            }
        } else {
            const wxArrayString &lines = wxStringTokenize(text, LINE_DELIMITERS);
            if (action == A_PASTETSV || lines.size() != 1 || Shared::IsTSV(lines)) { return false; }
            g->cell->AddUndo(this, selected, false);
            loop(y, selected.ys) loop(x, selected.xs) {
                auto *c = g->C(selected.x + x, selected.y + y).get();
                c->text.SetText(lines[0]);
                EndFormulaEdit(c, false);  // as if typed, so "=..." becomes a formula
                c->Reset();
            }
        }
        return true;
    }

    void PasteSingleText(Cell *c, wxString s) {
        Text::FilterControls(s);
        c->text.Insert(this, s, selected, false);
    }

    void PasteText(const wxString &text, int pastemode = PASTE_FIT, bool astext = false,
                   bool astsv = false, bool plain = false) {
        if (text.IsEmpty()) { return; }
        Cell *cell = selected.ThinExpand(this);
        // The cells copied last, with their styles unless plain, unless only their text is wanted.
        if (!astext && sys->clipboardcopy == text && sys->cellclipboard) {
            cell->Paste(this, sys->cellclipboard.get(), selected, pastemode,
                        sys->cellclipboardcolwidth, plain);
        } else {
            const wxArrayString &lines = wxStringTokenize(text, LINE_DELIMITERS);
            astsv =
                astsv || ((lines.size() > 1 || !selected.TextEdit()) && Shared::IsTSV(lines));
            if (lines.size() == 1 && !astsv) {
                cell->AddUndo(this);
                cell->ResetLayout();
                PasteSingleText(cell, lines[0]);
                textedited = cell;  // as if typed, so "=..." becomes a formula
            } else if (!lines.empty()) {
                cell->parent->AddUndo(this);
                cell->ResetLayout();
                cell->grid = nullptr;
                if (astsv) {
                    cell->AddGrid(1, static_cast<int>(lines.size()))->CSVImport(lines, L'\t');
                } else {
                    sys->FillRows(cell->AddGrid(), lines, Shared::CountCol(lines[0]), 0, 0);
                }
                if (!cell->HasText()) {
                    cell->grid->MergeWithParent(cell->parent->grid, selected, this, pastemode);
                }
            }
        }
    }

    // Pastes text from the clipboard of the system: wxID_PASTE, or one of the A_PASTE* that do so.
    wxString Paste(int action, const wxString &text) {
        if (selected.grid == nullptr) { return NoSel(); }
        if (text.IsEmpty()) { return wxEmptyString; }
        if (!selected.Thin() && selected.GetCell() == nullptr) {
            if (PasteFill(action, text)) {
                UpdateLayout();
                Refresh();
                return wxEmptyString;
            }
            selected.xs = selected.ys = 1;  // pasted at the top left instead
        }
        PasteText(text, selected.PasteMode(), action == A_PASTETEXT || action == A_PASTETSV,
                  action == A_PASTETSV, action == A_PASTENOSTYLE);
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
        return wxEmptyString;
    }

    // Selects the next cell that Shared::Search() shows, or with jump false, just tells if there is
    // one.
    wxString SearchNext(bool jump, bool reverse) {
        if (root == nullptr || currentdrawroot == nullptr) {
            return wxEmptyString;  // fix crash when opening new doc
        }
        if (sys->searchstring.IsEmpty()) { return _("No search string."); }
        bool lastsel = true;
        Cell *searchroot = sys->restrictview ? currentdrawroot : root.get();
        Cell *next = searchroot->FindNextSearchMatchStart(
            sys->searchstring, nullptr, selected.GetCell(), lastsel, reverse, sys->restrictview);
        if (next == nullptr || next->parent == nullptr) { return _("No matches for search."); }
        if (!jump) { return wxEmptyString; }
        SetSelect(next->parent->grid->FindCell(next));
        ScrollOrZoom(true);
        return wxEmptyString;
    }

    // Replaces what Shared::Search() shows, for A_REPLACE*.
    wxString Replace(int action, wxString replaces) {
        if (sys->searchstring.IsEmpty()) { return _("No search."); }
        Text::FilterControls(replaces);
        auto lreplaces = sys->casesensitivesearch ? wxString(wxEmptyString) : replaces.Lower();
        if (action == A_REPLACEALL) {
            Cell *replaceroot = sys->restrictview ? currentdrawroot : root.get();
            replaceroot->AddUndo(this);  // expensive?
            replaceroot->FindReplaceAllStart(replaces, lreplaces, sys->restrictview);
            replaceroot->ResetChildren();
            UpdateLayout();
            Refresh();
        } else {
            if (selected.grid == nullptr) { return NoSel(); }
            selected.grid->ReplaceStr(this, replaces, lreplaces, selected);
            UpdateLayout();
            Refresh();
            if (action == A_REPLACEONCEJ) { return SearchNext(true, false); }
        }
        return _("Text has been replaced.");
    }

    // Colors the selected cells, or text, or the border of their grid: A_CELLCOLOR, A_TEXTCOLOR or
    // A_BORDCOLOR.
    wxString SetColor(int which, uint color, bool recursive = false) {
        switch (which) {
            case A_CELLCOLOR: sys->lastcellcolor = color; break;
            case A_TEXTCOLOR: sys->lasttextcolor = color; break;
            case A_BORDCOLOR: sys->lastbordcolor = color; break;
        }
        if (selected.grid == nullptr) { return NoSel(); }
        if (selected.Thin()) { return NoThin(); }
        // The border is that of the whole grid, so with recursive, all grids inside it get it.
        auto all = recursive && which == A_BORDCOLOR;
        selected.grid->ColorChange(this, which, color,
                                   all ? selected.grid->SelectAll() : selected, recursive);
        UpdateLayout();
        Refresh();
        return wxEmptyString;
    }

    // Like Cell::AddUndo(), without zeroing the cached geometry. The steps of a burst are undone
    // together, and so are consecutive column width changes.
    void AddResizeUndo(Cell *c, Selection &scope, bool recursive, bool width,
                       bool burst = false) {
        bool merge = !undolist.empty() && undolist.back().get() == pendingundoitem &&
                     pendingundocell == c && undolist.size() != undolistsizeatfullsave &&
                     (burst || width && pendingundowidth);
        if (merge && scope.IsInside(pendingundoscope) && (pendingundorecursive || !recursive)) {
            return;
        }
        AddUndo(c, !merge, false, &scope, recursive);
        pendingundocell = c;
        pendingundoitem = undolist.back().get();
        pendingundoscope = scope;
        pendingundorecursive = recursive;
        pendingundowidth = width;
    }

    // Makes the text of the selected cells larger or smaller by dir steps, and if hierarchical that
    // inside them.
    wxString ResizeText(int dir, bool hierarchical) {
        selected.grid->cell->AddUndo(this, selected, hierarchical);
        selected.grid->RelSize(-dir, selected, pathscalebias, hierarchical);
        selected.grid->ResetResized(selected, hierarchical);
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
        SelectionChanged();
        return dir > 0 ? _("Text size increased.") : _("Text size decreased.");
    }

    // Likewise the width of the selected columns.
    wxString ResizeColumns(int dir, bool hierarchical) {
        if (selected.xs == 0) { return _("nothing to resize"); }
        Selection cols(selected.grid, selected.x, 0, selected.xs, selected.grid->ys);
        AddResizeUndo(selected.grid->cell, cols, hierarchical, true);
        selected.grid->ResizeColWidths(dir, selected, hierarchical);
        selected.grid->cell->ResetLayout();
        selected.grid->ResetResized(cols, hierarchical);
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
        SelectionChanged();
        return dir > 0 ? _("Column width increased.") : _("Column width decreased.");
    }

    // Opens file f, relative to the document, in the application for its type.
    bool OpenFile(const wxString &f) {
        wxFileName fn(f);
        if (fn.IsRelative()) { fn.MakeAbsolute(wxFileName(filename).GetPath()); }
        return Launch(fn.GetFullPath(), true);
    }

    // Goes to the cell that internal link k in cell c goes to, or opens the URL or file of an
    // external one.
    wxString FollowLink(Cell *c, const TextLink<wxString> &k) {
        if (k.internal) {
            auto *target = FormulaEvaluator::LinkTarget(c, k.target);
            if (target == nullptr) { return _("No matching cell found!"); }
            SetSelect(target->parent->grid->FindCell(target));
            ScrollOrZoom(true);
            return wxEmptyString;
        }
        auto opened =
            Text::HasURLScheme(k.target) ? Launch(k.target, false) : OpenFile(k.target);
        return opened ? wxString() : _("The link could not be opened.");
    }

    // The text that the link dialog links in cell c, the selected cell: the selected text, all of
    // it, or the link at the cursor. Returns the first link in it, if any.
    const TextLink<wxString> *SelectedLink(Cell *c, int &from, int &to) const {
        auto &links = c->text.links;
        from = selected.TextEdit() ? selected.cursor : 0;
        to = selected.TextEdit() ? selected.cursorend : static_cast<int>(c->text.t.Len());
        if (from == to) {
            auto *k = links.At(from);
            if (k == nullptr && from > 0) { k = links.At(from - 1); }
            if (k != nullptr) {
                from = k->start;
                to = k->end();
            }
        }
        for (const auto &k : links.v) {
            if (k.end() > from && k.start < to) { return &k; }
        }
        return nullptr;
    }

    // What the link dialog shows for cell c: what its text links to already, or else the text
    // itself, as a URL or as the text of the nearest cell with it. False without text.
    bool ProposeLink(Cell *c, bool &internal, wxString &target) const {
        auto from = 0;
        auto to = 0;
        auto *old = SelectedLink(c, from, to);
        if (from >= to) { return false; }
        target = old ? old->target : c->text.t.Mid(from, to - from);
        internal = old ? old->internal
                       : !Text::HasURLScheme(target) &&
                             FormulaEvaluator::LinkTarget(c, target) != nullptr;
        if (!old && !internal && !Text::HasURLScheme(target)) { target.Clear(); }
        return true;
    }

    // Links that text to target, or unlinks it if that is empty.
    wxString SetLink(bool internal, wxString target) {
        auto *c = selected.GetCell();
        if (c == nullptr) { return OneCell(); }
        auto from = 0;
        auto to = 0;
        SelectedLink(c, from, to);
        if (from >= to) { return _("No text in this cell."); }
        target.Trim(true).Trim(false);
        c->AddUndo(this);
        c->text.links.Set(from, to, static_cast<int>(c->text.t.Len()), internal, target);
        c->text.CheckRuns();
        c->ResetLayout();
        UpdateLayout();
        Refresh();
        return !internal || target.IsEmpty() || FormulaEvaluator::LinkTarget(c, target)
                   ? wxString()
                   : _("No matching cell found!");
    }

    // A thin selection gets its new cell only for a note that isn't empty.
    wxString SetNote(const wxString &note) {
        auto *c = selected.GetCell();
        if (c == nullptr && !selected.Thin()) { return OneCell(); }
        if (c ? c->note == note : note.IsEmpty()) { return wxEmptyString; }
        if (c == nullptr) {
            c = selected.ThinExpand(this);
        } else {
            c->AddUndo(this);
        }
        c->note = note;
        UpdateLayout();
        Refresh();
        return wxEmptyString;
    }

    static Image *NewImage(double scale, vector<uint8_t> &&data, char type) {
        return sys->imagelist[sys->AddImageToList(scale, std::move(data), type)].get();
    }

    bool AnyImagesInSelection() {
        loopallcellssel(c, true) if (c->text.image != nullptr) { return true; }
        return false;
    }

    // An image is shared by every cell holding the same picture, in this document and in any
    // other open one, so changing one means handing the cells it applies to a new image.
    void ReplaceSelectedImages(const std::function<Image *(const Image &)> &transform) {
        if (!AnyImagesInSelection()) { return; }
        selected.grid->cell->AddUndo(this, selected, true);
        std::map<Image *, Image *> replacements;
        loopallcellssel(c, true) {
            auto *image = c->text.image;
            if (image == nullptr) { continue; }
            auto [it, inserted] = replacements.try_emplace(image, nullptr);
            if (inserted) { it->second = transform(*image); }
            if (it->second != nullptr) {
                c->text.image = it->second;
                c->ResetLayout();
            }
        }
    }

    static void SetImageBM(Cell *c, vector<uint8_t> &&data, char type, double scale) {
        c->text.image = sys->lastimage = NewImage(scale, std::move(data), type);
    }

    // Shows the images in the selection larger or smaller, with the pixels they have.
    wxString ScaleImages(double factor) {
        ReplaceSelectedImages([&](const Image &image) {
            return NewImage(image.display_scale / factor, vector<uint8_t>(image.data), image.type);
        });
        UpdateLayout();
        Refresh();
        return wxEmptyString;
    }

    // Saves each image in the selection once, numbered after the first. The file that could not be
    // written, if any.
    wxString SaveImages(const wxString &filename) {
        set<Image *> images;
        loopallcellssel(c, true) if (c->text.image != nullptr) { images.insert(c->text.image); }
        const wxFileName fn(filename);
        auto i = 0;
        for (auto *image : images) {
            auto name = fn.GetPathWithSep() + fn.GetName() +
                        (i == 0 ? wxString() : wxString::Format("%d", i)) +
                        image->GetFileExtension();
            wxFFileOutputStream os(name, "w+b");
            if (!os.IsOk() || !os.Write(image->data.data(), image->data.size()).IsOk()) {
                return name;
            }
            i++;
        }
        return wxEmptyString;
    }

    // The color of the document, also of the cells that had the previous one.
    void SetBackground(uint color) {
        auto old = Background();
        root->AddUndo(this);
        loopallcells(c) {
            if (c->cellcolor == old && (c->parent == nullptr || c->parent->cellcolor == color)) {
                c->cellcolor = color;
            }
        }
        Refresh();
    }

    // Takes effect with the next save. An empty password removes it.
    bool SetPassword(const wxString &password) {
        if (password.empty()) {
            if (!encryption) { return true; }
            encryption.reset();
        } else {
            auto e = make_unique<Encryption>();
            if (!e->SetPassword(password)) { return false; }
            encryption = std::move(e);
        }
        ModifiedWithoutUndo();
        return true;
    }

    // For changes to the document settings, which aren't undoable but need saving.
    void ModifiedWithoutUndo() {
        undolistsizeatfullsave = -1;
        lastmodsinceautosave = wxGetLocalTime();
        modified = true;
        UpdateFileName();
    }

    // Selects the first cell of the grid of cell, which gets one of columns x rows if it has none.
    wxString EnterGrid(Cell *cell, int columns = 1, int rows = 1) {
        if (cell->grid) {
            SetSelect(Selection(cell->grid, 0, 0, 1, 1));
            ScrollOrZoom(true);
            return wxEmptyString;
        }
        cell->AddUndo(this);
        cell->AddGrid(columns, rows);
        SetSelect(Selection(cell->grid, 0, 0, 1, 1));
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
        return wxEmptyString;
    }

    // The deepest cell that zooming in on the selection leads to.
    Cell *ZoomTarget() const {
        auto *c = selected.GetCell();
        return c != nullptr && c->grid ? c : selected.grid->cell;
    }

    bool ZoomSetDrawPath(int dir, bool fromroot = true) {
        int oldlen = drawpath.size();
        int targetlen = max(0, (fromroot ? 0 : oldlen) + dir);
        if (targetlen == 0 && drawpath.empty()) { return false; }
        if (dir > 0) {
            if (selected.grid == nullptr) { return false; }
            CreatePath(ZoomTarget(), drawpath);
        } else if (dir < 0) {
            auto *c = WalkPath(drawpath);
            for (int i = targetlen; i < oldlen; i++, c = c->parent) {
                if (c->grid && c->grid->folded) { SetSelect(c->parent->grid->FindCell(c)); }
            }
        }
        int tail = static_cast<int>(drawpath.size()) - targetlen;
        if (tail > 0) { drawpath.erase(drawpath.begin(), drawpath.begin() + tail); }
        return drawpath.size() != oldlen;
    }

    void DrawPathChanged() {
        auto *drawroot = WalkPath(drawpath);
        if (selected.GetCell() == drawroot && drawroot->grid) {
            // We can't have the drawroot selected, so we must move the selection to the children.
            SetSelect(Selection(drawroot->grid, 0, 0, drawroot->grid->xs, drawroot->grid->ys));
        }
        drawroot->ResetLayout();
        drawroot->ResetChildren();
        UpdateLayout();
        ScrollIfSelectionOutOfView();
        Refresh();
    }

    void InitCellSelect(Cell *initialselected, int xsize, int ysize) {
        if (initialselected == nullptr || initialselected->parent == nullptr) {
            SetSelect(Selection(root->grid, 0, 0, 1, 1));
            SelectionChanged();
            return;
        }
        SetSelect(initialselected->parent->grid->FindCell(initialselected));
        if (selected.grid == nullptr) { return; }
        selected.xs = std::clamp(xsize, 1, selected.grid->xs - selected.x);
        selected.ys = std::clamp(ysize, 1, selected.grid->ys - selected.y);
        SelectionChanged();
    }
    // The root of a new document, with a grid of xs by ys cells.
    static unique_ptr<Cell> NewRoot(int xs, int ys) {
        auto c = make_unique<Cell>(nullptr, nullptr, CT_DATA, make_shared<Grid>(xs, ys));
        c->cellcolor = 0xCCDCE2;
        c->grid->InitCells();
        return c;
    }

    static vector<uint8_t> Bytes(wxMemoryOutputStream &mos) {
        vector<uint8_t> v(mos.GetLength());
        mos.CopyTo(v.data(), v.size());
        return v;
    }

    // Moves the selected cells to the end of the grid of the cell before them, or with out to after
    // the cell they are in, with the cells that follow them moving into the last of them.
    wxString Indent(bool out) {
        auto status = MoveLevel(out, [&](Cell *c) { c->AddUndo(this); });
        if (status.IsEmpty()) { ScrollOrZoom(); }
        return status;
    }

    // Indent() without showing the cells. addundo saves undo for changes to the cell it gets.
    wxString MoveLevel(bool out, const function<void(Cell *)> &addundo) {
        if (selected.Thin()) { return NoThin(); }
        auto g = selected.grid;
        auto *parent = g->cell;
        if (!g->IsList()) { return _("Can only move this cell from a Nx1 or 1xN grid."); }
        // One of the two is 0 (or 1) in such a grid.
        int first = selected.x + selected.y;
        int num = selected.xs * selected.ys;
        int follow = static_cast<int>(g->cells.size()) - first - num;
        if (out && parent->parent == nullptr) {
            return _("Cannot move this cell up in the hierarchy.");
        }
        if (!out && first == 0) { return _("There is no cell before the selection."); }
        auto *to = out ? parent->parent : g->cells[first - 1].get();
        auto *last = g->cells[first + num - 1].get();
        auto takes = [](const Cell *c) { return !c->grid || c->grid->IsList(); };
        if (!takes(to) || (out && follow > 0 && !takes(last))) {
            return _("Can only move this cell into a Nx1 or 1xN grid.");
        }
        auto *changed = out ? to : parent;
        addundo(changed);
        auto move = [&, horiz = g->horiz](int from, int n, Cell *into, int at) {
            auto added = !into->grid;
            if (added) { into->AddGrid()->horiz = horiz; }
            into->grid->Insert(at, g->Take(from, n));
            if (added) { into->grid->Take(n, 1); }  // the empty cell of the new grid
        };
        auto end = [](const Cell *c) {
            return c->grid ? static_cast<int>(c->grid->cells.size()) : 0;
        };
        if (out && follow > 0) { move(first + num, follow, last, end(last)); }
        auto s = out ? to->grid->FindCell(parent) : Selection();
        int at = out ? s.x + s.y + 1 : end(to);
        move(first, num, to, at);
        if (g->cells.empty()) { parent->grid = nullptr; }
        SetSelect(to->grid->horiz ? Selection(to->grid, at, 0, num, 1)
                                  : Selection(to->grid, 0, at, 1, num));
        changed->ResetChildren();
        return wxEmptyString;
    }

    // Extends the selection from begindrag to hover, where the pointer is dragged to. True if it
    // changed.
    bool DragTo(const Selection &hover) {
        if (hover.Thin()) { return false; }
        if (begindrag.Thin() || selected.Thin()) {
            SetSelect(hover);
        } else {
            Selection old = selected;
            selected.Merge(begindrag, hover);
            if (old == selected) { return false; }
        }
        selected.firstdx = selected.firstdy = 0;
        return true;
    }

    static wxString NoSel() { return _("This operation requires a selection."); }

    static wxString OneCell() { return _("This operation works on a single selected cell only."); }

    static wxString NoThin() { return _("This operation doesn't work on thin selections."); }

    static wxString NoGrid() { return _("This operation requires a cell that contains a grid."); }

    // The style a text style menu item or toolbar button toggles, or 0 for any other action.
    static int ActionStyle(int action) {
        switch (action) {
            case wxID_BOLD: return STYLE_BOLD;
            case wxID_ITALIC: return STYLE_ITALIC;
            case A_TT: return STYLE_FIXED;
            case wxID_UNDERLINE: return STYLE_UNDERLINE;
            case wxID_STRIKETHROUGH: return STYLE_STRIKETHRU;
            default: return 0;
        }
    }

    // Whether all that the command changes already is as it makes it, which its menu item and
    // button show: the selected range while editing text, otherwise the selected cells.
    bool Checked(int action) {
        if (selected.grid == nullptr) { return false; }
        auto *c = selected.GetCell();
        auto &grid = *selected.grid;
        switch (action) {
            case A_BORD0:
            case A_BORD1:
            case A_BORD2:
            case A_BORD3:
            case A_BORD4:
            case A_BORD5: return grid.user_grid_outer_spacing == action - A_BORD0 + 1;
            case A_EDITNOTE: return c != nullptr && !c->note.IsEmpty();
            case A_HYPERLINK: {
                auto from = 0;
                auto to = 0;
                return c != nullptr && SelectedLink(c, from, to) != nullptr;
            }
        }
        if (selected.Thin()) { return false; }
        switch (action) {
            case wxID_BOLD:
            case wxID_ITALIC:
            case A_TT:
            case wxID_UNDERLINE:
            case wxID_STRIKETHROUGH: {
                auto bit = ActionStyle(action);
                if (selected.TextEdit() && selected.cursor != selected.cursorend) {
                    return c != nullptr &&
                           c->text.HasStyle(bit, selected.cursor, selected.cursorend);
                }
                return grid.AllHaveStyle(selected, bit);
            }
            case A_ALIGNAUTO:
            case A_ALIGNLEFT:
            case A_ALIGNCENTER:
            case A_ALIGNRIGHT:
                return grid.AllHaveTextAlign(selected, action - A_ALIGNAUTO + TEXTALIGN_AUTO);
            case A_VALIGNAUTO:
            case A_ALIGNTOP:
            case A_ALIGNMIDDLE:
            case A_ALIGNBOTTOM:
                return grid.AllHaveVertAlign(selected, action - A_VALIGNAUTO + VERTALIGN_AUTO);
            case A_MARKDATA:
            case A_MARKCODE:
            case A_MARKVARD:
            case A_MARKVARU:
            case A_MARKVIEWH:
            case A_MARKVIEWV:
            case A_MARKFORMULA: return grid.AllHaveCellType(selected, MarkCellType(action));
        }
        return false;
    }

    // The cell type a Program > Mark as menu item marks cells as.
    static int MarkCellType(int action) {
        switch (action) {
            case A_MARKVARD: return CT_VARD;
            case A_MARKVARU: return CT_VARU;
            case A_MARKVIEWH: return CT_VIEWH;
            case A_MARKVIEWV: return CT_VIEWV;
            case A_MARKCODE: return CT_CODE;
            case A_MARKFORMULA: return CT_FORMULA;
            default: return CT_DATA;
        }
    }

    wxString Sort(bool descending) {
        if (selected.xs != 1 && selected.ys <= 1) {
            return _(
                "Can't sort: make a 1xN selection to indicate what column to sort on, and what rows to affect");
        }
        selected.grid->cell->AddUndo(this, Selection(), false);
        selected.grid->Sort(selected, descending);
        UpdateLayout();
        Refresh();
        return wxEmptyString;
    }

    void DelRowCol(int &v, int e, int gvs, int dec, int dx, int dy, int nxs, int nys) {
        if (v != e) {
            selected.grid->cell->AddUndo(this, Selection(), false);
            if (gvs == 1) {
                selected.grid->DelSelf(this, selected);
            } else {
                selected.grid->DeleteCells(dx, dy, nxs, nys);
                v -= dec;
            }
            UpdateLayout();
            Refresh();
        }
    }

    // Cells without a todo checkbox get an open one. Once all have one, they get ticked, and when
    // all are ticked already, the checkboxes go, or with a click on one, get unticked.
    wxString ToggleCheck(bool click) {
        auto boxes = true;
        auto ticked = true;
        loopallcellssel(c, false) {
            boxes = boxes && c->text.CheckBox() != 0;
            ticked = ticked && c->text.CheckBox() == 2;
        }
        if (itercells.empty()) { return NoSel(); }
        selected.grid->cell->AddUndo(this, selected, false);
        for (auto *c : itercells) {
            // The cursor stays at the same character when editing.
            auto shift = 0;
            if (!boxes) {
                if (c->text.CheckBox() != 0) { continue; }
                c->text.InsertText(0, L"\u2610 ");
                shift = 2;
            } else if (ticked && !click) {
                shift = c->text.t.length() > 1 && c->text.t[1] == ' ' ? -2 : -1;
                c->text.RemoveText(0, -shift);
            } else {
                c->text.ReplaceText(0, 1, ticked ? L"\u2610" : L"\u2611");
            }
            if (selected.TextEdit()) {
                selected.cursor = max(0, selected.cursor + shift);
                selected.cursorend = max(0, selected.cursorend + shift);
            }
            c->text.WasEdited();
            c->ResetLayout();
        }
        UpdateLayout();
        Refresh();
        return wxEmptyString;
    }

    void CollectCells(Cell *c) {
        itercells.clear();
        c->CollectCells(itercells);
    }

    void CollectCellsSel(bool recurse) {
        itercells.clear();
        if (selected.grid != nullptr) {
            selected.grid->CollectCellsSel(itercells, selected, recurse);
        }
    }

    bool AnyUnfoldedInSelection() {
        loopallcellssel(c, false) if (c->grid && !c->grid->folded) return true;
        return false;
    }

    void ScrollOrZoom(bool zoomiftiny = false) {
        if (selected.grid == nullptr) { return; }
        auto *drawroot = WalkPath(drawpath);
        // If the selection is outside of the view, zoom out only as far as needed to show it: to
        // the deepest cell on the view's path that contains it.
        auto *view = drawroot;
        while (view != selected.grid->cell && !view->IsParentOf(selected.grid->cell)) {
            view = view->parent;
        }
        // If we jumped to a cell which may be insided a folded cell, we have to unfold it
        // because the rest of the code doesn't deal with a selection that is invisible :)
        for (auto *cg = selected.grid->cell; cg != view; cg = cg->parent) {
            if (cg->grid->folded) {
                cg->grid->folded = false;
                cg->ResetLayout();  // the cells inside kept their layout while folded
            }
        }
        if (view == drawroot) {
            if (zoomiftiny) { ZoomTiny(); }
            UpdateLayout();
            ScrollIfSelectionOutOfView();
            Refresh();
        } else {
            Zoom(view->Depth() - static_cast<int>(drawpath.size()));
            if (zoomiftiny) { ZoomTiny(); }
        }
    }

    void ZoomTiny() {
        auto smallest = [&](Cell *c) {
            int depth = c->Depth() - static_cast<int>(drawpath.size());
            return c->HasText() && TextSize(depth, c->text.relsize) == g_mintextsize();
        };
        if (auto *c = selected.GetCell(); c != nullptr && (c->tiny || smallest(c))) {
            Zoom(1);  // seems to leave selection box in a weird location?
            if (selected.GetCell() != c) { ZoomTiny(); }
        }
    }

    void ZoomOutIfNoGrid() {
        if (!WalkPath(drawpath)->grid) { Zoom(-1); }
    }

    void Undo(vector<unique_ptr<UndoItem>> &fromlist, vector<unique_ptr<UndoItem>> &tolist,
              bool redo = false) {
        pendingundoitem = nullptr;  // what follows is another change, see AddResizeUndo()
        FinishUndo();
        for (bool next = true; next; ) {
            UndoEach(fromlist, tolist, redo);
            next = !fromlist.empty() && !tolist.empty() &&
                   fromlist.back()->generation == tolist.back()->generation;
        }
        if (selected.grid != nullptr) {
            ScrollOrZoom();
        } else {
            UpdateLayout();
            Refresh();
        }
        SelectionChanged();
        UpdateFileName();
    }

    void UndoEach(vector<unique_ptr<UndoItem>> &fromlist, vector<unique_ptr<UndoItem>> &tolist,
                  bool redo = false) {
        auto beforesel = selected;
        vector<Selection> beforepath;
        if (beforesel.grid) {
            CreatePath(beforesel.grid->cell, beforepath);
        }

        auto ui = std::move(fromlist.back());
        fromlist.pop_back();

        Cell *c = WalkPath(ui->path);

        formulasdirty = true;
        if (ui->textedit) {
            std::swap(ui->clone->celltype, c->celltype);
            std::swap(ui->clone->formula, c->formula);
            std::swap(ui->clone->text, c->text);
            c->text.cell = c;
            ui->clone->text.cell = ui->clone.get();
        } else {
            if (ui->partial) { TakeBackReused(*ui, c); }
            if (c->parent != nullptr && c->parent->grid) {
                Grid *g = c->parent->grid.get();
                Selection s = g->FindCell(c);
                std::swap(ui->clone, g->C(s.x, s.y));
                c = g->C(s.x, s.y).get();
                c->parent = ui->clone->parent;
            } else {
                std::swap(ui->clone, root);
                c = root.get();
                c->parent = nullptr;
            }
        }
        c->ResetLayout();

        SetSelect(ui->sel);
        if (selected.grid != nullptr) { selected.grid = WalkPath(ui->selpath)->grid; }

        // As if typed, also when its editing ends, unless a formula shows its result again.
        if (ui->textedit) { textedited = selected.TextEdit() ? c : nullptr; }
        Undone();
        ui->sel = beforesel;
        ui->selpath = std::move(beforepath);
        tolist.push_back(std::move(ui));

        if (undolistsizeatfullsave > static_cast<int>(undolist.size())) {
            undolistsizeatfullsave = -1;
        }
        modified = undolistsizeatfullsave != static_cast<int>(undolist.size());
    }

    // Moves what the partial snapshot of ui leaves out from the cell c it is about to replace into
    // it, and leaves in ui->reuse where it is in c, for when c replaces it again.
    static void TakeBackReused(UndoItem &ui, Cell *c) {
        auto *k = ui.clone.get();
        vector<int> back(c->grid ? c->grid->cells.size() : 0, -1);
        loopv(i, ui.reuse) if (auto j = ui.reuse[i]; j >= 0) {
            auto &kc = k->grid->cells[i];
            auto &cc = c->grid->cells[j];
            if (kc) {
                kc->grid = std::move(cc->grid);
                Adopt(kc.get());
                // Under a cell that may be tiny now or no longer, see Cell::Layout().
                kc->grid->ResetChildren();
            } else {
                kc = std::move(cc);
                kc->parent = k;
                // Its layout holds unless it gets another column width.
                if (c->grid->colwidths[j % c->grid->xs] != k->grid->colwidths[i % k->grid->xs]) {
                    kc->Reset();
                }
            }
            back[j] = i;
        }
        ui.reuse = std::move(back);
    }
};
