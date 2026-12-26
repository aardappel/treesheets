// The C functions a frontend other than wxWidgets' (see mobile/) uses a document through (see
// core.h). Text is UTF-8. A returned string is valid until the next call.

#ifdef _WIN32
    #define TS_API extern "C" __declspec(dllexport)
#else
    #define TS_API extern "C" __attribute__((used, visibility("default")))
#endif

using Core = treesheets::Core;

static std::string &Utf8(const wxString &s) {
    static std::string r;
    r = s.utf8_string();
    return r;
}

// Starts the cells with the frontend's measure functions.
TS_API void ts_init(void (*font)(int, int, int *, int *), int (*textwidth)(const int *, int)) {
    // Without a locale, as Flutter leaves it on some systems, only ASCII has letters and case.
    if (towlower(0xC4) != 0xE4) {
        for (auto *name : {"C.UTF-8", "UTF-8", ".UTF-8"}) {
            if (setlocale(LC_CTYPE, name) != nullptr) { break; }
        }
    }
    if (!treesheets::sys) { treesheets::sys = make_unique<treesheets::Shared>(); }
    Core::measure = {font, textwidth};
}

// A new document with a grid of xs by ys cells.
TS_API Core *ts_new(int xs, int ys) {
    auto doc = new Core();
    doc->root = Core::NewRoot(xs, ys);
    doc->InitCellSelect(nullptr, 1, 1);
    doc->UpdateLayout();
    return doc;
}

// The document of the TreeSheets file filename, or nullptr, with the reason in *status, which is
// empty if it is encrypted and password is missing or wrong.
static Core *Open(wxInputStream &is, const char *password, const char **status) {
    auto doc = make_unique<Core>();
    Core::Loaded loaded;
    auto asked = false;
    auto err = doc->Read(
        is, nullptr,
        [&](bool again, wxString &entered) {
            asked = again || !password;
            if (!asked) { entered = wxString::FromUTF8(password); }
            return !asked;
        },
        loaded);
    *status = asked ? "" : Utf8(err).c_str();
    if (!err.IsEmpty()) { return nullptr; }
    doc->InitCellSelect(loaded.selected, loaded.xs, loaded.ys);
    if (loaded.zoomlevel != 0) { doc->Zoom(loaded.zoomlevel, true); }
    doc->UpdateLayout();
    return doc.release();
}

TS_API Core *ts_open(const char *filename, const char *password, const char **status) {
    wxFFileInputStream fis(wxString::FromUTF8(filename));
    if (!fis.IsOk()) {
        *status = Utf8(_("Cannot open file.")).c_str();
        return nullptr;
    }
    auto *doc = Open(fis, password, status);
    if (doc != nullptr) { doc->filename = wxString::FromUTF8(filename); }
    return doc;
}

// The tutorial of the app in language (such as pt_BR, or else pt), or else in English.
TS_API Core *ts_tutorial(const char *language) {
    auto lang = wxString::FromUTF8(language);
    for (auto suffix : {"-" + lang, "-" + lang.BeforeFirst('_'), wxString()}) {
        for (const auto &file : embedded_tutorials) {
            if ("examples/app-tutorial" + suffix + ".cts" != file.name) { continue; }
            wxMemoryInputStream mis(file.data, file.size);
            const char *status;
            return Open(mis, nullptr, &status);
        }
    }
    return nullptr;
}

TS_API const char *ts_save(Core *doc, const char *filename) {
    return Utf8(doc->Save(wxString::FromUTF8(filename))).c_str();
}

// Writes a copy of doc, which still counts as modified.
TS_API const char *ts_backup(Core *doc, const char *filename) {
    return Utf8(doc->Write(wxString::FromUTF8(filename), false)).c_str();
}

// Measures all text again, after the fonts of the frontend changed.
TS_API void ts_fontschanged(Core *doc) {
    doc->root->ResetChildren();
    doc->cursorposcache = {};
    doc->UpdateLayout();
}

TS_API void ts_close(Core *doc) { delete doc; }

TS_API void ts_size(Core *doc, int *width, int *height) {
    *width = doc->width;
    *height = doc->height;
}

// The left, top, width and height of the selection in the layout, if there is one.
TS_API int ts_selection(Core *doc, int *rect) {
    if (doc->selected.grid == nullptr) { return false; }
    auto r = doc->selected.grid->GetRect(doc, doc->selected);
    rect[0] = r.x;
    rect[1] = r.y;
    rect[2] = r.width;
    rect[3] = r.height;
    return true;
}

// Whether the view should scroll to the selection if it is outside of it, after what was done since
// the last call. This also updates the formulas, so call it before showing what was done.
TS_API int ts_follow(Core *doc) {
    doc->UpdateFormulas();
    return std::exchange(doc->follow, false);
}

// What is drawn from left, top to right, bottom, see Core::ops.
TS_API const int *ts_render(Core *doc, int left, int top, int right, int bottom, int *n) {
    doc->Render(left, top, right, bottom);
    *n = static_cast<int>(doc->ops.size());
    return doc->ops.data();
}

// The data of image i of the ops, and whether it's a JPEG rather than a PNG.
TS_API const uint8_t *ts_image(int i, int *size, int *jpeg) {
    auto &image = *treesheets::sys->imagelist[i];
    *size = static_cast<int>(image.data.size());
    *jpeg = image.type == 'J';
    return image.data.data();
}

TS_API const char *ts_tap(Core *doc, int x, int y, int twice) {
    return Utf8(doc->Tap(x, y, twice != 0)).c_str();
}

// Whether the triangle that marks a note is at x, y, where a tap then just selects the cell.
TS_API int ts_noteat(Core *doc, int x, int y) { return !doc->HitAt(x, y).note.IsEmpty(); }

// Follows the link at x, y, or gives nullptr if there is none.
TS_API const char *ts_followlink(Core *doc, int x, int y) {
    auto hit = doc->HitAt(x, y);
    if (hit.link.IsEmpty()) { return nullptr; }
    auto *c = hit.sel.GetCell();
    return Utf8(doc->FollowLink(c, *c->text.links.At(hit.linkstart))).c_str();
}

// Extends the selection to x, y, where the pointer is dragged to after a tap where it began.
TS_API int ts_drag(Core *doc, int x, int y) { return doc->DragTo(doc->HitAt(x, y).sel); }

// Takes hold of the knob of the selection within radius of x, y, and drags it to x, y: see Core.
TS_API int ts_grab(Core *doc, int x, int y, int radius) { return doc->GrabKnob(x, y, radius); }
TS_API int ts_dragknob(Core *doc, int x, int y) { return doc->DragKnob(x, y); }

TS_API const char *ts_type(Core *doc, const char *text) {
    return Utf8(doc->Type(wxString::FromUTF8(text))).c_str();
}

// The action of the name of its A_* or wxID_* constant, such as "A_DELETE", or else 0.
static int ActionOf(const char *name) {
    #define TS_ACTION(a) {#a, a}
    static const std::map<std::string, int> actions = {
        TS_ACTION(wxID_CUT), TS_ACTION(wxID_COPY), TS_ACTION(wxID_PASTE), TS_ACTION(A_PASTENOSTYLE),
        TS_ACTION(A_PASTETEXT), TS_ACTION(A_PASTETSV), TS_ACTION(A_PASTESTYLE),
        TS_ACTION(wxID_SELECTALL), TS_ACTION(A_SEARCHNEXT), TS_ACTION(A_SEARCHPREV),
        TS_ACTION(A_REPLACEONCEJ), TS_ACTION(A_REPLACEALL), TS_ACTION(wxID_UNDO),
        TS_ACTION(wxID_REDO), TS_ACTION(wxID_EXECUTE), TS_ACTION(wxID_BOLD), TS_ACTION(wxID_ITALIC),
        TS_ACTION(wxID_UNDERLINE), TS_ACTION(wxID_STRIKETHROUGH), TS_ACTION(A_TT),
        TS_ACTION(A_DELETE), TS_ACTION(A_BACKSPACE), TS_ACTION(A_DELETE_WORD),
        TS_ACTION(A_BACKSPACE_WORD), TS_ACTION(A_DELGRID), TS_ACTION(A_ENTERCELL),
        TS_ACTION(A_ENTERGRID), TS_ACTION(A_CANCELEDIT), TS_ACTION(A_UP), TS_ACTION(A_DOWN),
        TS_ACTION(A_LEFT), TS_ACTION(A_RIGHT), TS_ACTION(A_MUP), TS_ACTION(A_MDOWN),
        TS_ACTION(A_MLEFT), TS_ACTION(A_MRIGHT), TS_ACTION(A_SUP), TS_ACTION(A_SDOWN),
        TS_ACTION(A_SLEFT), TS_ACTION(A_SRIGHT), TS_ACTION(A_SCUP), TS_ACTION(A_SCDOWN),
        TS_ACTION(A_SCLEFT), TS_ACTION(A_SCRIGHT), TS_ACTION(A_SROWS), TS_ACTION(A_SCOLS),
        TS_ACTION(A_HOME), TS_ACTION(A_END), TS_ACTION(A_CHOME), TS_ACTION(A_CEND),
        TS_ACTION(A_SHOME), TS_ACTION(A_SEND), TS_ACTION(A_TOGGLECHECK), TS_ACTION(A_FOLD),
        TS_ACTION(A_FOLDALL), TS_ACTION(A_UNFOLDALL), TS_ACTION(A_SORT), TS_ACTION(A_SORTD),
        TS_ACTION(A_TRANSPOSE), TS_ACTION(A_HIFY), TS_ACTION(A_FLATTEN), TS_ACTION(A_HSWAP),
        TS_ACTION(A_WRAP), TS_ACTION(A_INDENT), TS_ACTION(A_OUTDENT), TS_ACTION(A_COLLAPSE),
        TS_ACTION(A_SPLITCELL), TS_ACTION(A_ALIGNAUTO),
        TS_ACTION(A_ALIGNLEFT), TS_ACTION(A_ALIGNCENTER), TS_ACTION(A_ALIGNRIGHT),
        TS_ACTION(A_VALIGNAUTO), TS_ACTION(A_ALIGNTOP), TS_ACTION(A_ALIGNMIDDLE),
        TS_ACTION(A_ALIGNBOTTOM), TS_ACTION(A_BORD0), TS_ACTION(A_BORD1), TS_ACTION(A_BORD2),
        TS_ACTION(A_BORD3), TS_ACTION(A_BORD4), TS_ACTION(A_BORD5), TS_ACTION(A_CELLCOLOR),
        TS_ACTION(A_TEXTCOLOR), TS_ACTION(A_BORDCOLOR), TS_ACTION(A_RESETCOLOR),
        TS_ACTION(A_RESETSTYLE), TS_ACTION(A_INCSIZE), TS_ACTION(A_DECSIZE), TS_ACTION(A_INCSIZENH),
        TS_ACTION(A_DECSIZENH), TS_ACTION(A_RESETSIZE), TS_ACTION(A_INCWIDTH),
        TS_ACTION(A_DECWIDTH), TS_ACTION(A_INCWIDTHNH), TS_ACTION(A_DECWIDTHNH),
        TS_ACTION(A_RESETWIDTH), TS_ACTION(A_MINISIZE), TS_ACTION(A_IMAGER), TS_ACTION(A_IMAGESCN),
        TS_ACTION(A_TAGADD), TS_ACTION(A_TAGREMOVE), TS_ACTION(A_LINK), TS_ACTION(A_LINKREV),
        TS_ACTION(A_LINKIMG), TS_ACTION(A_LINKIMGREV), TS_ACTION(A_BROWSE), TS_ACTION(A_MARKDATA),
        TS_ACTION(A_MARKCODE), TS_ACTION(A_MARKVARD), TS_ACTION(A_MARKVARU), TS_ACTION(A_MARKVIEWH),
        TS_ACTION(A_MARKVIEWV), TS_ACTION(A_MARKFORMULA), TS_ACTION(A_CLRVIEW),
    };
    #undef TS_ACTION
    auto it = actions.find(name);
    return it != actions.end() ? it->second : 0;
}

// Does the action of that name, apart from those that ts_paste(), ts_replace() and ts_setcolor()
// do.
TS_API const char *ts_action(Core *doc, const char *name) {
    auto action = ActionOf(name);
    if (action == 0) { return Utf8(_("Internal error: unimplemented operation!")).c_str(); }
    return Utf8(doc->Action(action)).c_str();
}

// The text to put into the clipboard, if anything was copied since the last call, or nullptr.
TS_API const char *ts_copied(Core *doc) {
    auto copied = std::exchange(doc->copied, std::nullopt);
    return copied ? Utf8(*copied).c_str() : nullptr;
}

// The next URL to open, of those that A_BROWSE or ts_followlink() gave, or nullptr.
TS_API const char *ts_launched(Core *doc) {
    if (doc->launched.empty()) { return nullptr; }
    auto url = doc->launched.front();
    doc->launched.erase(doc->launched.begin());
    return Utf8(url).c_str();
}

// The note of the selected cell, or nullptr unless it is one cell.
TS_API const char *ts_note(Core *doc) {
    auto *c = doc->selected.GetCell();
    return c != nullptr ? Utf8(c->note).c_str() : nullptr;
}

TS_API const char *ts_setnote(Core *doc, const char *note) {
    return Utf8(doc->SetNote(wxString::FromUTF8(note))).c_str();
}

// What the selected text links to, or could, and whether that is the text of a cell rather than a
// URL or file. Gives nullptr if there is no text, or not one cell.
TS_API const char *ts_link(Core *doc, int *internal) {
    auto *c = doc->selected.GetCell();
    bool in = false;
    wxString target;
    if (c == nullptr || !doc->ProposeLink(c, in, target)) { return nullptr; }
    *internal = in;
    return Utf8(target).c_str();
}

// Links that text to target, or unlinks it if that is empty.
TS_API const char *ts_setlink(Core *doc, int internal, const char *target) {
    return Utf8(doc->SetLink(internal != 0, wxString::FromUTF8(target))).c_str();
}

// Pastes the text of the clipboard, or the cells if these were copied last: wxID_PASTE,
// A_PASTENOSTYLE, A_PASTETEXT or A_PASTETSV.
TS_API const char *ts_paste(Core *doc, const char *name, const char *text) {
    return Utf8(doc->Paste(ActionOf(name), wxString::FromUTF8(text))).c_str();
}

// Highlights the cells with text in all documents, for A_SEARCHNEXT and A_SEARCHPREV to select,
// until this is called without text.
TS_API void ts_search(const char *text, int casesensitive) {
    treesheets::sys->casesensitivesearch = casesensitive != 0;
    treesheets::sys->Search(wxString::FromUTF8(text));
}

// Replaces that text: with A_REPLACEONCEJ in the selection, which then goes to the next match, or
// with A_REPLACEALL in all cells.
TS_API const char *ts_replace(Core *doc, const char *name, const char *text) {
    return Utf8(doc->Replace(ActionOf(name), wxString::FromUTF8(text))).c_str();
}

// The n colors to choose from, 0xBBGGRR.
TS_API const unsigned *ts_colors(int *n) {
    *n = static_cast<int>(celltextcolors.size()) - 1;  // without the custom one
    return celltextcolors.data() + 1;
}

// Colors the selection: A_CELLCOLOR, A_TEXTCOLOR or A_BORDCOLOR.
TS_API const char *ts_setcolor(Core *doc, const char *name, int color) {
    return Utf8(doc->SetColor(ActionOf(name), color)).c_str();
}

// Which color of these the first selected cell has, or -1.
TS_API int ts_getcolor(Core *doc, const char *name) { return doc->ColorOf(ActionOf(name)); }

// Puts the PNG or JPEG in data into the selected cell, shown at most maxwidth wide.
TS_API const char *ts_setimage(Core *doc, const uint8_t *data, int size, int maxwidth) {
    return Utf8(doc->SetImage(vector<uint8_t>(data, data + size), maxwidth)).c_str();
}

// Shows the images in the selection at percent of the size they are shown at now.
TS_API const char *ts_scaleimages(Core *doc, int percent) {
    return Utf8(doc->ScaleImages(percent / 100.0)).c_str();
}

// The text size of the first selected cell, relative to the default, the width of its column, and
// the percentage its image is shown at, or -1 without one, if cells are selected.
TS_API int ts_sizes(Core *doc, int *textsize, int *colwidth, int *imagescale) {
    auto &s = doc->selected;
    if (s.grid == nullptr || s.Thin()) { return false; }
    *textsize = -s.GetFirst()->text.relsize;
    *colwidth = s.grid->colwidths[s.x];
    auto *image = s.GetFirst()->text.image;
    *imagescale = image != nullptr ? static_cast<int>(round(100 / image->display_scale)) : -1;
    return true;
}

static void CellRect(Core *doc, const treesheets::Cell *c, int *rect) {
    rect[0] = c->GetX(doc);
    rect[1] = c->GetY(doc);
    rect[2] = c->sx;
    rect[3] = c->sy;
}

// The left, top, width and height of the cell with a grid at x, y that is level levels inside of
// the view, if there is one.
TS_API int ts_gridat(Core *doc, int x, int y, int level, int *rect) {
    auto *c = doc->GridAt(x, y, level);
    if (c != nullptr) { CellRect(doc, c, rect); }
    return c != nullptr;
}

// The left, top, width and height of the cell that ts_fold() folds or unfolds at x, y, if there is
// one.
TS_API int ts_foldat(Core *doc, int x, int y, int *rect) {
    auto *c = doc->FoldAt(x, y);
    if (c != nullptr) { CellRect(doc, c, rect); }
    return c != nullptr;
}

// Selects that cell, and folds or unfolds it.
TS_API void ts_fold(Core *doc, int x, int y) {
    if (auto *c = doc->FoldAt(x, y)) {
        doc->SetSelect(c->parent->grid->FindCell(c));
        doc->Action(A_FOLD);
    }
}

// Zooms the view into the grid of ts_gridat().
TS_API void ts_enter(Core *doc, int x, int y, int level) {
    if (auto *c = doc->GridAt(x, y, level)) { doc->Enter(c); }
}

// Remembers the innermost cell at x, y, see Core::Anchor().
TS_API void ts_anchor(Core *doc, int x, int y) { doc->Anchor(x, y); }

// The left, top, width and height of that cell, or with a level, of the cell with a grid that is
// level levels inside of the view and has it, if there is one.
TS_API int ts_anchored(Core *doc, int level, int *rect) {
    auto *c = doc->Anchored();
    if (c != nullptr && level > 0) { c = doc->GridAround(c, level); }
    if (c != nullptr) { CellRect(doc, c, rect); }
    return c != nullptr;
}

// Zooms the view into the grid of ts_anchored().
TS_API void ts_enteranchored(Core *doc, int level) {
    if (auto *c = doc->Anchored()) {
        if (auto *g = doc->GridAround(c, level)) { doc->Enter(g); }
    }
}

// Zooms the view out by levels, and gives where the cell is then that it showed. False if it
// already shows the root.
TS_API int ts_leave(Core *doc, int levels, int *rect) {
    auto *c = doc->WalkPath(doc->drawpath);
    if (!doc->Zoom(-levels)) { return false; }
    CellRect(doc, c, rect);
    return true;
}

// The texts of the cells from the root (without it) to the one the view shows, each with a line
// end after it.
TS_API const char *ts_path(Core *doc) {
    wxString path;
    for (auto *c = doc->WalkPath(doc->drawpath); c->parent != nullptr; c = c->parent) {
        auto text = c->text.t.Left(100);
        text.Replace("\n", " ");
        path = text + "\n" + path;
    }
    return Utf8(path).c_str();
}

TS_API int ts_modified(Core *doc) { return doc->modified; }

// Whether text is edited, rather than cells selected.
TS_API int ts_editing(Core *doc) { return doc->selected.TextEdit(); }
