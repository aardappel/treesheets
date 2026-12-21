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
    vector<unique_ptr<Image>> imagelist;
    double dipscale {1.0};  // FromDIP(1.0) of the frame, see Text::ToText()
    vector<int> loadimageids;
    uchar versionlastloaded {0};
    wxLongLong fakelasteditonload;
    uint rubberbandcolor {0};
    int roundness {3};
    int defaultmaxcolwidth {80};
    bool thinselc {true};
    bool formulasseen {false};  // whether any cell has been a formula, see Cell::SyncFormula()
    bool casesensitivesearch {true};
    bool darkennonmatchingcells {false};
    bool fastrender {true};
    bool shrinktext {true};
    bool innerbordercolor {false};
    uint colormask {0};
    int cursorcolor {0};
    int searchcolor {0};
    int linkcolor {0};
    int operationcolor {0};
    int varassigncolor {0};
    int varreadcolor {0};
    int viewcolor {0};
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
    map<wxString, pair<uint, uint>> tags;
    vector<unique_ptr<UndoItem>> undolist;
    vector<unique_ptr<UndoItem>> redolist;
    int undogroup {0};  // see Document::ForEachSelection()
    long undolistsizeatfullsave {0};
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
    // While exporting to HTML, the anchors of the cells that internal links go to.
    std::map<const Cell *, int> htmlanchors;
    // While exporting to PDF, the parts of links that were drawn.
    struct DrawnLink {
        Rect rect;
        const Cell *cell;
        const TextLink<wxString> *link;
    };
    vector<DrawnLink> *drawnlinks {nullptr};

    virtual ~Sheet() = default;

    // What else changes before AddUndo() takes a snapshot of c for a change.
    virtual void Changing(Cell *c, bool textedit) {}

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

    bool LastUndoSameCellTextEdit(Cell *c) {
        // hacky way to detect word boundaries to stop coalescing, but works, and
        // not a big deal if selected is not actually related to this cell
        return !undolist.empty() && undolist.back()->textedit &&
               undolist.back()->cloned_from == (uintptr_t)c && c->parent != nullptr &&
               undolist.size() != undolistsizeatfullsave &&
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

    // Writes what Write() put into memory, next to the file first, so that a write that is
    // cut short leaves the file as it was. Calls nothing of the GUI. Returns an error, or nothing.
    static wxString WriteSave(const wxString &filename, bool istempfile, bool makebak,
                              const Encryption *encryption, const vector<uint8_t> &head,
                              const vector<uint8_t> &body) {
        auto targetfilename = istempfile ? Shared::TmpName(filename) : filename;
        auto savefilename = Shared::NewName(targetfilename);
        auto written = false;
        {
            wxFFileOutputStream fos(savefilename);
            if (!fos.IsOk()) { return _("Error writing to file."); }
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
                ::wxRenameFile(filename, Shared::BakName(filename));
            }
        }
        if (!::wxRenameFile(savefilename, targetfilename, true)) {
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
};
