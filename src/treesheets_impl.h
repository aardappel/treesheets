struct TreeSheetsScriptImpl : public ScriptInterface {
    Document *document = nullptr;
    Cell *current = nullptr;
    Cell *lowestcommonancestor = nullptr;
    // The cell of which only the text state was saved for undo, see AddTextUndoIfNecessary().
    Cell *textundocell = nullptr;
    // Whether the script changed anything that needs a relayout once it is done.
    bool changed = false;
    unique_ptr<Cell> script_clipboard;
    int script_clipboard_colwidth {0};
    // Set while ScriptRun() is executing. A script that opens a modal dialog (e.g. Save As)
    // runs a nested event loop, which can deliver another agent request or menu action; a
    // nested ScriptRun() would reset document/current underneath the outer script.
    bool running = false;
    // The document whose selection the script set with select()/select_range(), which is
    // brought into view once the script is done.
    Document *selecteddoc = nullptr;

    void SwitchToCurrentDocument() {
        document = sys->frame->GetCurrentTab()->doc.get();
        current = document->root.get();
        lowestcommonancestor = nullptr;
        textundocell = nullptr;
    }

    // Saves undo for changes to cell c (by default the current one) and its subtree.
    void AddUndoIfNecessary(Cell *c = nullptr) {
        if (c == nullptr) { c = current; }
        changed = true;
        if (lowestcommonancestor == nullptr) {
            UpdateLowestCommonAncestor(c, textundocell == nullptr);
        } else {
            for (auto *p = c; p != nullptr; p = p->parent) {
                if (p == lowestcommonancestor) {
                    // There is no need to add c to the undo stack as
                    // lowestcommonancestor including subordinated c
                    // is already in there.
                    return;
                }
            }
            UpdateLowestCommonAncestor(c, false);
        }
    }

    void UpdateLowestCommonAncestor(Cell *c, bool newgeneration) {
        // Use parent as lowestcommonancestor so changes to siblings are already covered.
        // The root has no parent, so there it is its own undo scope.
        lowestcommonancestor = c->parent != nullptr ? c->parent : c;
        document->AddUndo(lowestcommonancestor, newgeneration);
    }

    // For changes of only the text state (Text, celltype and formula) of the current cell: the
    // first such cell saves just that, which is much smaller than the siblings' grid, and
    // anything after that falls back to AddUndoIfNecessary().
    void AddTextUndoIfNecessary() {
        changed = true;
        if (current == textundocell) { return; }
        if (lowestcommonancestor != nullptr || textundocell != nullptr ||
            document->LastUndoSameCellTextEdit(current)) {
            AddUndoIfNecessary();
            return;
        }
        textundocell = current;
        document->AddUndo(current, true, true);
    }

    // If code is non-empty it is run directly (filename is then only used to label errors),
    // otherwise filename is loaded from disk.
    std::string ScriptRun(const char *filename, std::string_view code = {}) {
        if (running) return "a script is already running";
        running = true;
        selecteddoc = nullptr;
        SwitchToCurrentDocument();
        changed = false;

        // RunLobster() only catches (and converts to a returned error string) exceptions of
        // type `string` (Lobster compile errors / RUNTIME_ASSERT failures). Anything else that
        // escapes the VM/JIT layer must not be allowed to propagate further: the agent socket's
        // HandleLine() (agent_server.h) has no try/catch of its own around this call, so an
        // uncaught exception here would skip straight past writing a socket reply, silently
        // dropping the response to that request while the rest of the app (wx's event loop)
        // carries on as if nothing happened -- indistinguishable from the server having hung,
        // except it hasn't, which makes it far harder to diagnose than an outright hang.
        std::string errormessage;
        try {
            errormessage = RunLobster(filename, code);
        } catch (const std::exception &e) {
            errormessage = std::string("internal error running script: ") + e.what();
        } catch (...) {
            errormessage = "internal error running script: unknown exception";
        }

        Relayout();
        document->canvas->Refresh();
        if (selecteddoc != nullptr) {
            // Later changes by the script may have removed the selected cells again.
            auto &s = selecteddoc->selected;
            if (!s.grid || !ContainsGrid(selecteddoc->root.get(), s.grid.get()) ||
                s.x + s.xs > s.grid->xs || s.y + s.ys > s.grid->ys) {
                selecteddoc->SetSelect();
            } else if (selecteddoc == document) {
                document->ScrollOrZoom(true);
                sys->frame->UpdateStatus(document->selected, true);
            }
            selecteddoc = nullptr;
        }

        document = nullptr;
        current = nullptr;
        running = false;

        return errormessage;
    }

    // Lays out what the script changed so far, for what depends on where cells are drawn.
    void Relayout() {
        document->RecalcFormulas();
        if (!changed) return;
        document->root->ResetChildren();
        document->UpdateLayout();
        changed = false;
    }

    // password (nullptr for none) is used for an encrypted file instead of asking for it.
    bool LoadDocument(const char *filename, const char *password) override {
        auto pw = password ? wxString::FromUTF8(password) : wxString();
        auto message = sys->LoadDB(filename, false, -1, password ? &pw : nullptr);
        if (!message.IsEmpty()) { return false; }

        SwitchToCurrentDocument();
        changed = true;
        return true;
    }

    // Opens a new, unsaved tab (same as the "New" menu action / startup default) with a root
    // grid of the given size, and makes it current.
    void NewDocument(int cols, int rows) override {
        sys->InitDB(std::max(cols, 1), std::max(rows, 1));
        SwitchToCurrentDocument();
        changed = true;
    }

    // Same as the "Save" (saveas=false) / "Save As" (saveas=true) menu actions. If saveas is
    // false and the document has no filename yet, this falls back to the save dialog same as
    // Save As. Returns false if the save failed or the dialog was cancelled.
    bool SaveDocument(bool saveas) override {
        bool success = false;
        document->Save(saveas, &success);
        return success;
    }

    // Saves to an explicit filename without ever showing the Save As dialog, unlike
    // SaveDocument(true). Mirrors LoadDocument() in taking a raw path.
    bool SaveDocumentAs(const char *filename) override {
        document->ChangeFileName(wxString::FromUTF8(filename), true);
        bool success = false;
        document->SaveDB(&success);
        return success;
    }

    // Same as the "Set Password" menu action: the document is encrypted from the next save on,
    // or saved unencrypted if password is empty.
    bool SetPassword(const char *password) override {
        return document->SetPassword(wxString::FromUTF8(password));
    }

    // Same as the Autoexport menu items of the current document.
    void SetAutoExport(int html, bool pdf) override { document->SetAutoExport(html, pdf); }
    pair<int, bool> GetAutoExport() override {
        return {document->autohtmlexport, document->autopdfexport};
    }

    void GoToRoot() override { current = document->root.get(); }
    void GoToView() override { current = document->currentdrawroot; }
    bool Zoom(int levels, bool fromroot) override { return document->Zoom(levels, fromroot); }
    bool HasSelection() override { return document->selected.grid != nullptr; }
    int NumSelections() override {
        if (!HasSelection()) { return 0; }
        return document->MultiSel() ? 1 + static_cast<int>(document->multisel.size()) : 1;
    }
    const Selection &GetSelection(int i) {
        return i == 0 ? document->selected : document->multisel[i - 1];
    }
    void GoToSelection(int i) override {
        auto *cell = GetSelection(i).GetFirst();
        if (cell != nullptr) { current = cell; }
    }
    bool HasParent() override { return current->parent != nullptr; }
    void GoToParent() override {
        if (current->parent != nullptr) { current = current->parent; }
    }
    int NumChildren() override { return current->grid ? current->grid->xs * current->grid->ys : 0; }

    icoord NumColumnsRows() override {
        return current->grid ? icoord(current->grid->xs, current->grid->ys) : icoord(0, 0);
    }

    bool IsGrid() override { return current->grid != nullptr; }

    int GetCellType() override { return current->celltype; }

    bool IsFolded() override { return current->grid && current->grid->folded; }

    void SetFolded(bool folded) override {
        if (current->grid) {
            AddUndoIfNecessary();
            current->grid->folded = folded;
        }
    }

    // Searches the subtree of the current cell (including itself) for a cell whose text
    // exactly equals `text`, and makes it current if found.
    bool FindExact(std::string_view text) override {
        auto *f = current->FindExact(wxString::FromUTF8(text.data(), text.size()));
        if (f == nullptr) return false;
        current = f;
        return true;
    }

    int GetColWidth() override {
        return current->parent != nullptr ? current->parent->grid->GetColWidth(current) : 0;
    }

    void SetColWidth(int w) override {
        if (current->parent != nullptr) {
            changed = true;
            current->parent->grid->SetColWidth(current, std::max(w, g_min_colwidth));
        }
    }

    ibox SelectionBox(int i) override {
        auto &selection = GetSelection(i);
        return selection.grid ? ibox(icoord(selection.x, selection.y), icoord(selection.xs, selection.ys))
                      : ibox(icoord(0, 0), icoord(0, 0));
    }

    void GoToChild(int n) override {
        if (current->grid && n >= 0 && n < current->grid->xs * current->grid->ys) {
            current = current->grid->cells[n].get();
        }
    }

    void GoToColumnRow(int x, int y) override {
        if (current->grid && x >= 0 && x < current->grid->xs && y >= 0 &&
            y < current->grid->ys) {
            current = current->grid->C(x, y).get();
        }
    }

    void SelectCurrent() override {
        document->SetSelect(current->parent->grid->FindCell(current));
        selecteddoc = document;
    }

    void SelectRange(int x, int y, int xs, int ys) override {
        document->SetSelect(Selection(current->grid, x, y, xs, ys));
        selecteddoc = document;
    }

    // Like Sort Ascending/Descending: needs cells in at least two rows or a 1xN selection.
    bool SortSelection(bool descending) override {
        auto &s = document->selected;
        if (!s.grid || !ContainsGrid(document->root.get(), s.grid.get()) ||
            (s.xs != 1 && s.ys <= 1)) {
            return false;
        }
        AddUndoIfNecessary(s.grid->cell);
        s.grid->Sort(s, descending);
        return true;
    }

    std::string IndentSelection(bool out) override {
        auto &s = document->selected;
        if (!s.grid || !ContainsGrid(document->root.get(), s.grid.get())) {
            return "no cells are selected";
        }
        // The cell the view is zoomed into may be among those that move.
        auto *view = document->WalkPath(document->drawpath);
        auto status = document->MoveLevel(out, [&](Cell *c) { AddUndoIfNecessary(c); });
        if (!status.IsEmpty()) { return status.utf8_string(); }
        document->CreatePath(view, document->drawpath);
        selecteddoc = document;
        return {};
    }

    static bool ContainsGrid(Cell *c, const Grid *g) {
        if (!c->grid) { return false; }
        if (c->grid.get() == g) { return true; }
        for (auto &child : c->grid->cells) {
            if (ContainsGrid(child.get(), g)) { return true; }
        }
        return false;
    }

    std::string GetText() override {
        if (current->celltype == CT_FORMULA) { document->RecalcFormulas(); }
        return current->text.t.utf8_string();
    }

    std::string GetNote() override { return current->note.utf8_string(); }

    std::string GetFormula() override {
        return current->formula ? current->formula->utf8_string() : std::string();
    }

    // Like typing, this makes a formula cell data.
    void SetText(std::string_view t) override {
        if (current->parent != nullptr) {
            AddTextUndoIfNecessary();
            current->text.SetText(wxString::FromUTF8(t.data(), t.size()));
            if (current->celltype == CT_FORMULA) { current->celltype = CT_DATA; }
            current->SyncFormula();
        }
    }

    void SetFormula(std::string_view formula) override {
        if (current->parent != nullptr) {
            AddTextUndoIfNecessary();
            if (!formula.empty()) {
                current->text.SetText(wxString::FromUTF8(formula.data(), formula.size()));
            }
            current->celltype = formula.empty() ? CT_DATA : CT_FORMULA;
            current->formula = nullptr;
            current->SyncFormula();
            document->formulasdirty = true;
        }
    }

    void SetNote(std::string_view t) override {
        if (current->parent != nullptr) {
            AddUndoIfNecessary();
            current->note = wxString::FromUTF8(t.data(), t.size());
        }
    }

    void CreateGrid(int x, int y) override {
        if (x > 0 && y > 0 && static_cast<int64_t>(x) * y <= max_new_grid_cells) {
            AddUndoIfNecessary();
            current->AddGrid(x, y);
        }
    }

    void InsertColumn(int x, bool likenext) override {
        if (current->grid && x >= 0 && x <= current->grid->xs) {
            AddUndoIfNecessary();
            current->grid->InsertCells(x, -1, 1, 0, nullptr, likenext);
        }
    }

    void InsertRow(int y, bool likenext) override {
        if (current->grid && y >= 0 && y <= current->grid->ys) {
            AddUndoIfNecessary();
            current->grid->InsertCells(-1, y, 0, 1, nullptr, likenext);
        }
    }

    void SetRowText(int y, const std::vector<std::string_view> &texts) override {
        AddUndoIfNecessary();
        for (int x = 0; x < ssize(texts); x++) {
            auto c = current->grid->C(x, y).get();
            c->text.SetText(wxString::FromUTF8(texts[x].data(), texts[x].size()));
            if (c->celltype == CT_FORMULA) { c->celltype = CT_DATA; }
            c->SyncFormula();
        }
    }

    void Delete(int x, int y, int xs, int ys) override {
        if (current->grid && x >= 0 && x + xs <= current->grid->xs && y >= 0 &&
            y + ys <= current->grid->ys) {
            AddUndoIfNecessary();
            Selection s(current->grid, x, y, xs, ys);
            current->grid->MultiCellDeleteSub(document, s);
            document->SetSelect(Selection());
            Zoom(-1, true);
        }
    }

    void SetBackgroundColor(uint color, bool recursive) override {
        AddUndoIfNecessary();
        current->ForCells(recursive, [&](Cell *c) { c->cellcolor = color; });
    }

    uint32_t GetBackgroundColor() override { return current->cellcolor; }

    void SetTextColor(uint color, bool recursive) override {
        AddUndoIfNecessary();
        current->ForCells(recursive, [&](Cell *c) { c->textcolor = color; });
    }

    uint32_t GetTextColor() override { return current->textcolor; }

    void SetTextFiltered(bool filtered) override {
        if (current->parent != nullptr) {
            AddUndoIfNecessary();
            current->text.filtered = filtered;
        }
    }

    bool IsTextFiltered() override { return current->text.filtered; }

    void SetBorderColor(uint color, bool recursive) override {
        if (current->grid) {
            AddUndoIfNecessary();
            current->ForCells(recursive, [&](Cell *c) {
                if (c->grid) { c->grid->bordercolor = color; }
            });
        }
    }

    uint32_t GetBorderColor() override {
        return current->grid ? (uint32_t)current->grid->bordercolor : 0;
    }

    int GetRelativeSize() override { return -current->text.relsize; }

    void SetRelativeSize(int relsize) override {
        AddTextUndoIfNecessary();
        current->text.relsize = -relsize;
    }

    void SetStyle(int stylebits) override {
        AddTextUndoIfNecessary();
        current->text.stylebits = stylebits;
        current->text.runs.clear();
    }

    int GetStyle() override { return current->text.stylebits; }

    // The position in the text of the current cell of a UTF-8 byte offset into its text.
    int TextPos(int utf8pos) {
        auto s = current->text.t.utf8_string();
        return static_cast<int>(wxString::FromUTF8(s.data(), min<size_t>(utf8pos, s.size())).Len());
    }

    void SetSpanStyle(int start, int size, int stylebits) override {
        AddTextUndoIfNecessary();
        auto &text = current->text;
        text.runs.Modify(TextPos(start), TextPos(start + size), static_cast<int>(text.t.Len()),
                         text.stylebits, [&](TextRun &r) { r.stylebits = stylebits; });
        text.CheckRuns();
    }

    int GetSpanStyle(int pos) override {
        auto *r = current->text.runs.At(TextPos(pos));
        return r ? r->stylebits : current->text.stylebits;
    }

    void SetSpanTextColor(int start, int size, uint color) override {
        AddTextUndoIfNecessary();
        current->text.SetRunColor(color, TextPos(start), TextPos(start + size));
    }

    uint32_t GetSpanTextColor(int pos) override {
        auto *r = current->text.runs.At(TextPos(pos));
        return r && r->hascolor ? r->color : current->textcolor;
    }

    void SetLink(int start, int size, std::string_view target, bool internal) override {
        AddTextUndoIfNecessary();
        auto &text = current->text;
        text.links.Set(TextPos(start), TextPos(start + size), static_cast<int>(text.t.Len()),
                       internal, wxString::FromUTF8(target.data(), target.size()));
        text.CheckRuns();
    }

    std::pair<std::string, bool> GetLink(int pos) override {
        auto *k = current->text.links.At(TextPos(pos));
        return k ? std::pair(k->target.utf8_string(), k->internal)
                 : std::pair(std::string(), false);
    }

    void SetTextAlignment(int align) override {
        AddUndoIfNecessary();
        current->textalign = align;
    }

    int GetTextAlignment() override { return current->textalign; }

    void SetVerticalAlignment(int align) override {
        AddUndoIfNecessary();
        current->vertalign = align;
    }

    int GetVerticalAlignment() override { return current->vertalign; }
    int GetRenderStyle() override { return current->drawstyle; }
    bool IsVerticalLayout() override { return current->verticaltextandgrid; }

    void RemoveImage() override {
        AddUndoIfNecessary();
        current->text.image = nullptr;
    }

    void SetStatusMessage(std::string_view message) override {
        auto ws = wxString(message.data(), message.size());
        sys->frame->SetStatus(ws);
    }

    // Set by the running script via ts.agent_result(), consumed by the agent server after
    // ScriptRun() returns. Empty if the script never called it.
    std::string agent_result;

    void SetAgentResult(std::string_view result) override { agent_result = result; }

    std::string TakeAgentResult() {
        std::string result = std::move(agent_result);
        agent_result.clear();
        return result;
    }

    void CloseAgentSocket() override {
        #ifdef TS_AGENT_SERVER
            // Queued, so the socket stays open until the reply to the running request is sent.
            if (sys->frame->app->agent_server) {
                wxQueueEvent(sys->frame, new wxCommandEvent(wxEVT_MENU, A_AGENTSERVER));
            }
        #endif
    }

    void SetWindowSize(int width, int height) override { sys->frame->SetSize(width, height); }

    std::string GetFileNameFromUser(bool is_save) override {
        int flags = wxFD_CHANGE_DIR;
        if (is_save) {
            flags |= wxFD_OVERWRITE_PROMPT | wxFD_SAVE;
        } else {
            flags |= wxFD_OPEN | wxFD_FILE_MUST_EXIST;
        }
        wxString fn = ::wxFileSelector(_("Choose file:"), "", "", "", "*.*", flags);
        return fn.utf8_string();
    }

    std::string GetFileName() override { return document->filename.utf8_string(); }

    std::vector<std::string> GetOpenFileNames() override {
        std::vector<std::string> filenames;
        if (auto notebook = sys->frame->notebook)
            loop(i, notebook->GetPageCount()) filenames.push_back(
                dynamic_cast<TSCanvas *>(notebook->GetPage(i))->doc->filename.utf8_string());
        return filenames;
    }

    int64_t GetLastEdit() override { return current->text.lastedit.GetValue().GetValue(); }

    bool IsTag() override { return current->IsTag(document); }

    bool HasImage() override { return current->text.image != nullptr; }
    bool SetImage(std::string_view fn) override {
        AddUndoIfNecessary();
        return treesheets::Document::LoadImageIntoCell(wxString::FromUTF8(fn.data(), fn.size()),
                                                       current, sys->frame->DIPScale());
    }

    void SetImageDisplayScale(int scale) override {
        AddUndoIfNecessary();
        if (scale <= 0 || scale == 100) return;
        auto *image = current->text.image;
        if (image == nullptr) return;
        image = Document::NewImage(image->display_scale / (scale / 100.0),
                                   vector<uint8_t>(image->data), image->type);
        if (image != nullptr) { current->text.image = image; }
        current->ResetLayout();
        document->UpdateLayout();
        document->canvas->Refresh();
    }

    // Undo/redo may replace the current cell tree wholesale, so `current` is reset to the root
    // afterwards rather than risk it dangling into a tree the undo/redo just discarded. Later
    // changes need undo items of their own, since the earlier ones may just have been undone.
    bool Undo() override {
        if (document->undolist.empty()) return false;
        changed = true;
        document->Undo(document->undolist, document->redolist);
        current = document->root.get();
        lowestcommonancestor = textundocell = nullptr;
        return true;
    }

    bool Redo() override {
        if (document->redolist.empty()) return false;
        changed = true;
        document->Undo(document->redolist, document->undolist, true);
        current = document->root.get();
        lowestcommonancestor = textundocell = nullptr;
        return true;
    }

    std::string GetVersion() override { return PACKAGE_VERSION; }

    std::string GetExecutablePath() override { return sys->frame->app->exename.utf8_string(); }

    std::string GetDataPath(std::string_view relpath) override {
        return sys->frame->app->GetDataPath(wxString::FromUTF8(relpath.data(), relpath.size()))
            .utf8_string();
    }

    std::string GetDocPath(std::string_view relpath) override {
        return sys->frame->app->GetDocPath(wxString::FromUTF8(relpath.data(), relpath.size()))
            .utf8_string();
    }

    void CopyCurrent() override {
        script_clipboard = current->Clone(nullptr);
        script_clipboard_colwidth = current->ColWidth();
    }

    bool PasteIntoCurrent() override {
        if (!script_clipboard || current->parent == nullptr) return false;
        Selection s = current->parent->grid->FindCell(current);
        if (!s.grid) return false;
        AddUndoIfNecessary();
        // Pasting a grid into a cell without text merges it into the parent grid (see
        // Grid::MergeWithParent), which deletes current, so continue at the cell in its place.
        auto *parent = current->parent;
        int x = s.x, y = s.y;
        if (lowestcommonancestor == current) { lowestcommonancestor = parent; }
        current->Paste(document, script_clipboard.get(), s, PASTE_FIT, script_clipboard_colwidth);
        current = parent->grid->C(x, y).get();
        return true;
    }

    std::string GetSubtreeText(int format) override { return CellText(current, format); }

    std::string CellText(Cell *c, int format) {
        if (format == 3) return CellJSON(c);
        if (!c->grid) return c->text.t.utf8_string();
        int exp_format;
        switch (format) {
            case 1: exp_format = A_EXPCSV; break;
            case 2: exp_format = A_EXPXML; break;
            default: exp_format = A_EXPTEXT; break;
        }
        // ToText() always exports its whole grid regardless of the selection passed in, hence
        // the empty Selection() here.
        return c->grid->ToText(0, Selection(), exp_format, document, false, c).utf8_string();
    }

    // A cell is its text as a string, or with a grid {"text": ..., "grid": [[row], ...]}.
    std::string CellJSON(Cell *c) {
        std::string r = "\"";
        for (unsigned char ch : c->text.t.utf8_string()) {
            if (ch < 0x20) {
                r += wxString::Format("\\u%04x", ch).utf8_string();
            } else {
                if (ch == '"' || ch == '\\') { r += '\\'; }
                r += static_cast<char>(ch);
            }
        }
        r += "\"";
        if (!c->grid) return r;
        r = "{\"text\": " + r + ", \"grid\": [";
        for (int y = 0; y < c->grid->ys; y++) {
            r += y ? ", [" : "[";
            for (int x = 0; x < c->grid->xs; x++) {
                r += (x ? ", " : "") + CellJSON(c->grid->C(x, y).get());
            }
            r += "]";
        }
        return r + "]}";
    }

    void SetCellType(int type) override {
        AddUndoIfNecessary();
        current->celltype = type == CT_CODE ? sys->evaluator.InferCellType(current->text) : type;
        current->SyncFormula();
        document->formulasdirty = true;
    }

    std::string Evaluate(int format) override {
        AddUndoIfNecessary();
        document->RecalcFormulas();
        auto result = current->Eval(sys->evaluator);
        sys->evaluator.ClearVars();
        return result ? CellText(result.get(), format) : std::string();
    }

    std::vector<double> GridNumbers() override {
        return current->grid ? current->grid->Numbers() : std::vector<double>();
    }

    static std::vector<int> PathOf(Cell *c) {
        std::vector<int> path;
        for (; c->parent != nullptr; c = c->parent) {
            auto s = c->parent->grid->FindCell(c);
            path.insert(path.begin(), s.x + s.y * s.grid->xs);
        }
        return path;
    }

    std::vector<int> GetPath() override { return PathOf(current); }

    int GoToPath(const std::vector<int> &path) override {
        auto *c = document->root.get();
        for (int i = 0; i < static_cast<int>(path.size()); i++) {
            if (!c->grid || path[i] < 0 || path[i] >= c->grid->xs * c->grid->ys) { return i; }
            c = c->grid->cells[path[i]].get();
        }
        current = c;
        return -1;
    }

    std::vector<std::vector<int>> FindText(std::string_view text, bool ignorecase) override {
        auto s = wxString::FromUTF8(text.data(), text.size());
        if (ignorecase) { s.MakeLower(); }
        std::vector<std::vector<int>> paths;
        current->ForCells(true, [&](Cell *c) {
            if ((ignorecase ? c->text.t.Lower() : c->text.t).Find(s) >= 0) {
                paths.push_back(PathOf(c));
            }
        });
        return paths;
    }

    bool Drawn(Cell *c) { return c == document->currentdrawroot || document->InView(c); }

    bool ExportImage(std::string_view filename) override {
        Relayout();
        return Drawn(current) &&
               document->ExportImage(wxString::FromUTF8(filename.data(), filename.size()),
                                     current);
    }

    ibox ScreenRect() override {
        Relayout();
        if (!Drawn(current)) return {};
        document->UpdateViewport();
        auto r = document->CellRect(current);
        auto scale = document->currentviewscale;
        int scrollx, scrolly;
        document->canvas->GetViewStart(&scrollx, &scrolly);
        auto p = document->canvas->ClientToScreen(
            wxPoint(document->centerx + lround(r.x * scale) - scrollx,
                    document->centery + lround(r.y * scale) - scrolly));
        return {icoord(p.x, p.y), icoord(lround(r.width * scale), lround(r.height * scale))};
    }

    bool IsModified() override { return document->modified; }
};

static int64_t TreeSheetsLoader(string_view_nt absfilename, std::string *dest, int64_t start,
                                int64_t len) {
    // Lobster's standard modules are compiled in: "import std" asks each data dir for
    // modules/std.lobster.
    std::string path(absfilename.sv);
    std::ranges::replace(path, '\\', '/');
    for (const auto &file : embedded_lobster) {
        if (path.ends_with("/"s + file.name)) {
            dest->assign(reinterpret_cast<const char *>(file.data), file.size);
            return file.size;
        }
    }
    size_t l = 0;
    auto *buf = reinterpret_cast<char *>(loadfile(absfilename.c_str(), &l));
    if (buf == nullptr) { return -1; }
    dest->assign(buf, l);
    free(buf);
    return l;
}

static TreeSheetsScriptImpl tssi;

static string ScriptInit(const wxString &datapath) {
    return InitLobster(&tssi, datapath, "", false, TreeSheetsLoader);
}
