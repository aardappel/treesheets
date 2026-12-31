#include "lobster/stdafx.h"

#include "aggregate.h"
#include "script_interface.h"

#include "lobster/compiler.h"
#include "lobster/tonative.h"

using namespace lobster;

namespace lobster {

// TreeSheets only runs the JIT with JitOptions::mir left at its default (false), i.e. via the
// libtcc backend (RunTCC, in liblobster). The MIR backend (mirbind.cpp) vendors its own large
// external MIR/c2mir sources that TreeSheets doesn't build, so provide a stub to satisfy RunC's
// (tonative.h) unconditional reference to RunMIR at link time; it must never actually run.
bool RunMIR(const char *, const char *, string &error, const void **, const char **,
            const JitOptions &, function<bool(void **)>) {
    error = "RunMIR: MIR backend not built into TreeSheets";
    return false;
}

}  // namespace lobster

// Lobster's (global) file search path, not declared in platform.h. See RunLobster().
extern vector<string> data_dirs;

namespace script {

ScriptInterface *si = nullptr;

BuiltinGroup treesheets_builtins;
#define BUILTIN_GROUP treesheets_builtins
#define BUILTIN_SYM(name) builtin_ts_##name

BUILTIN(goto_root, "", "", "",
    "makes the root of the document the current cell. this is the default at the start "
    "of any script, so this function is only needed to return there.")
(VM &) {
    si->GoToRoot();
}

BUILTIN(goto_view, "", "", "", "makes what the user has zoomed into the current cell")
(VM &) {
    si->GoToView();
}

BUILTIN(zoom, "levels", "I", "B",
    "zooms the view in (levels > 0) towards the selection, or out (levels < 0), by that many "
    "levels, like View > Zoom In / Zoom Out. returns whether the view changed.")
(VM &, iint levels) {
    return (iint)si->Zoom((int)std::clamp<iint>(levels, -1 << 20, 1 << 20), false);
}

BUILTIN(zoom_to_root, "", "", "B",
    "zooms the view out all the way to the root. returns whether the view changed.")
(VM &) {
    return (iint)si->Zoom(-1, true);
}

BUILTIN(has_selection, "", "", "B", "whether there is a selection")
(VM &) {
    return (iint)si->HasSelection();
}

BUILTIN(num_selections, "", "", "I",
    "returns the number of selections: 0 if there is none, otherwise 1 plus those added with "
    "ctrl+click. those are dropped once the selection changes, or cells of one are removed.")
(VM &) {
    return (iint)si->NumSelections();
}

// Without any selection, 0 (the default) is still valid.
static void CheckSelectionIndex(VM &vm, const char *name, iint i) {
    auto num = si->NumSelections();
    if (i < 0 || i >= std::max(num, 1)) {
        vm.BuiltinError(cat(name, ": selection ", i, " is invalid, there are ", num));
    }
}

BUILTIN(goto_selection, "i", "I?", "",
    "makes the current cell the one selected, or the first of a selection. i is which of the "
    "num_selections(): 0 (the default) is the one clicked last, those before it follow in the "
    "order they were added. it is a runtime error if there is no selection i > 0.")
(VM &vm, iint i) {
    CheckSelectionIndex(vm, "ts.goto_selection", i);
    si->GoToSelection((int)i);
}

BUILTIN(has_parent, "", "", "B", "whether the current cell has a parent (is the root cell)")
(VM &) {
    return (iint)si->HasParent();
}

BUILTIN(goto_parent, "", "", "", "makes the current cell the parent of the current cell, if any")
(VM &) {
    si->GoToParent();
}

BUILTIN(num_children, "", "", "I",
    "returns the total number of children of the current cell (rows * columns). "
    "returns 0 if this cell doesn't have a sub-grid at all.")
(VM &) {
    return (iint)si->NumChildren();
}

BUILTIN(num_columns_rows, "", "", "I}:2",
    "returns the number of columns and rows in the current cell")
(VM &) {
    return ToVec<iint2>(int2(si->NumColumnsRows()));
}

BUILTIN_OUTS(selection, "i", "I?", "I}:2I}:2",
    "returns the (xs,ys) and (x,y) of the current selection, or zeroes if none. i is which one, "
    "as for goto_selection(), and each may be in a different grid.")
(VM &vm, iint2 *out0, iint2 *out1, iint i) {
    CheckSelectionIndex(vm, "ts.selection", i);
    auto b = si->SelectionBox((int)i);
    *out0 = ToVec<iint2>(int2(b.second));
    *out1 = ToVec<iint2>(int2(b.first));
}

BUILTIN(goto_child, "n", "I", "",
    "makes the current cell the nth child of the current cell. it is a runtime error if the "
    "current cell has no sub-grid, or n is not in 0..num_children() - 1.")
(VM &vm, iint n) {
    auto num = si->NumChildren();
    if (n < 0 || n >= num) {
        vm.BuiltinError(num == 0 ? cat("ts.goto_child: the current cell has no sub-grid")
                                 : cat("ts.goto_child: child ", n, " is invalid, it must be 0..",
                                       num - 1));
    }
    si->GoToChild((int)n);
}

BUILTIN(goto_column_row, "col,row", "II", "",
    "makes the current cell the child at col / row. it is a runtime error if the current cell "
    "has no sub-grid, or col / row is outside of it (see num_columns_rows()).")
(VM &vm, iint x, iint y) {
    auto [cols, rows] = si->NumColumnsRows();
    if (x < 0 || x >= cols || y < 0 || y >= rows) {
        vm.BuiltinError(cols == 0 ? cat("ts.goto_column_row: the current cell has no sub-grid")
                                  : cat("ts.goto_column_row: column ", x, ", row ", y,
                                        " is invalid, the grid has ", cols, " columns and ", rows,
                                        " rows"));
    }
    si->GoToColumnRow((int)x, (int)y);
}

BUILTIN(select, "", "", "",
    "selects the current cell in the document, unfolding, zooming and scrolling to show it once "
    "the script is done. it is a runtime error if the current cell is the root, which has no "
    "parent grid to select it in.")
(VM &vm) {
    if (!si->HasParent()) { vm.BuiltinError("ts.select: the root cell can't be selected"); }
    si->SelectCurrent();
}

BUILTIN(select_range, "position,size", "I}:2I}:2", "",
    "selects the cells denoted by position/size in the grid of the current cell (see "
    "selection()), unfolding, zooming and scrolling to show them once the script is done. it is "
    "a runtime error if the current cell has no sub-grid, or the cells are not all inside it.")
(VM &vm, iint2 position, iint2 size) {
    auto p = ToVec<int2>(position);
    auto s = ToVec<int2>(size);
    auto [cols, rows] = si->NumColumnsRows();
    if (cols == 0) { vm.BuiltinError("ts.select_range: the current cell has no sub-grid"); }
    if (p.x < 0 || p.y < 0 || s.x < 1 || s.y < 1 || p.x + s.x > cols || p.y + s.y > rows) {
        vm.BuiltinError(cat("ts.select_range: position ", p.x, ", ", p.y, " with size ", s.x,
                            " x ", s.y, " is invalid, the grid has ", cols, " columns and ", rows,
                            " rows"));
    }
    si->SelectRange(p.x, p.y, s.x, s.y);
}

BUILTIN(sort_selection, "descending", "B?", "",
    "sorts the rows of the selection (see select_range()) by their text, like Sort Ascending / "
    "Descending: on its first column, then on the columns after it, ignoring case. whole rows "
    "move, with their sub-grids. it is a runtime error unless the selection has cells in at "
    "least two rows, or is a single column.")
(VM &vm, iint descending) {
    if (!si->SortSelection(descending != 0)) {
        vm.BuiltinError("ts.sort_selection: select cells in at least two rows, or one column");
    }
}

BUILTIN(indent_selection, "", "", "",
    "moves the selected cells (see select_range()) with their sub-grids to the end of the grid of "
    "the cell before them, like Indent, and selects them there. the current cell stays the same "
    "cell. it is a runtime error if there is no cell before them, or a grid involved has several "
    "rows and columns.")
(VM &vm) {
    auto error = si->IndentSelection(false);
    if (!error.empty()) { vm.BuiltinError(cat("ts.indent_selection: ", error)); }
}

BUILTIN(outdent_selection, "", "", "",
    "moves the selected cells (see select_range()) with their sub-grids to after the cell they "
    "are in, like Outdent, and selects them there. the cells that follow them become children of "
    "the last of them. the current cell stays the same cell. it is a runtime error if they are "
    "in the grid of the root, or a grid involved has several rows and columns.")
(VM &vm) {
    auto error = si->IndentSelection(true);
    if (!error.empty()) { vm.BuiltinError(cat("ts.outdent_selection: ", error)); }
}

BUILTIN(get_text, "", "", "S", "gets the text of the current cell.")
(VM &vm) {
    return vm.NewString(si->GetText());
}

BUILTIN(get_note, "", "", "S", "gets the note of the current cell.")
(VM &vm) {
    return vm.NewString(si->GetNote());
}

BUILTIN(get_formula, "", "", "S",
    "gets the formula of the current cell if it is a formula (see set_formula), or else an empty "
    "string. its text (see get_text) is the result.")
(VM &vm) {
    return vm.NewString(si->GetFormula());
}

BUILTIN(set_formula, "formula", "S", "",
    "makes the current cell a formula such as \"=SUM(Expenses) - 10\", which calculates its "
    "text: arithmetic over numbers and SUM, MIN, MAX, AVG, MEDIAN and COUNT of the numbers in "
    "the grid of the cell whose text is the name in parentheses (in quotes if it has a comma or "
    "parenthesis), the nearest one first, and with TREE in front (e.g. TREESUM) also the data in "
    "all its sub-grids. SUBSET(name, columns, rows) is part of a grid, e.g. "
    "\"=MAX(SUBSET(Sales, 0, 1-))\", with columns and rows from 0 at the top left as a number, an "
    "inclusive range (0-2, 3-, -4) or - for all, and TREESUBSET(name, columns, rows, levels) "
    "also takes those of the sub-grids of these cells, counting the levels in the range (0 is the "
    "named grid). Instead of a name, both take another SUBSET() or TREESUBSET(), whose cells' "
    "grids they use, e.g. \"=SUM(SUBSET(SUBSET(Sales, 1, 0), 2-, -))\". A formula can also result "
    "in text: a name or SUBSET() without a number is its one text, & joins text and 'text' is "
    "literal, e.g. \"=Root & '/docs/report.pdf'\", with LEN(text), LEFT(text, count), "
    "RIGHT(text, count), MID(text, start, count) from 1, UPPER(text), LOWER(text), TRIM(text), "
    "SUBSTITUTE(text, old, new) and TITLE(), the text of the cell whose grid the formula is in. "
    "an empty formula makes it data again, as does set_text().")
(VM &, LString *s) {
    si->SetFormula(s->strv());
}

BUILTIN(set_text, "text", "S", "", "sets the text of the current cell")
(VM &, LString *s) {
    si->SetText(s->strv());
}

BUILTIN(set_note, "text", "S", "", "sets the note of the current cell")
(VM &, LString *s) {
    si->SetNote(s->strv());
}

// Raises a runtime error unless a cols x rows grid is one a script may create.
static void CheckNewGridSize(VM &vm, const char *builtin, iint cols, iint rows) {
    if (cols < 1 || rows < 1 || cols > max_new_grid_cells || rows > max_new_grid_cells ||
        cols * rows > max_new_grid_cells) {
        vm.BuiltinError(cat(builtin, ": a ", cols, " x ", rows, " grid is invalid, cols and rows "
                            "must be at least 1 and cols * rows at most ", max_new_grid_cells));
    }
}

BUILTIN(create_grid, "cols,rows", "II", "",
    "creates a grid in the current cell if there is not one yet. cols and rows must be at "
    "least 1, and cols * rows at most 65536, or this is a runtime error.")
(VM &vm, iint x, iint y) {
    CheckNewGridSize(vm, "ts.create_grid", x, y);
    si->CreateGrid((int)x, (int)y);
}

BUILTIN(insert_column, "c,likenext", "IB?", "",
    "inserts a column before column c in an existing grid. its cells take the style of the "
    "column before it, or with likenext of the one after it.")
(VM &, iint x, iint likenext) {
    si->InsertColumn((int)x, likenext != 0);
}

BUILTIN(insert_row, "r,likenext", "IB?", "",
    "inserts a row before row r in an existing grid. its cells take the style of the row "
    "before it, or with likenext of the one after it.")
(VM &, iint x, iint likenext) {
    si->InsertRow((int)x, likenext != 0);
}

BUILTIN(set_row_text, "r,texts", "IS]", "",
    "sets the texts of the cells of row r of the grid of the current cell from column 0 on, "
    "like set_text does for one cell. it is a runtime error if the current cell has no "
    "sub-grid, r is outside of it, or there are more texts than columns.")
(VM &vm, iint y, LVector *texts) {
    auto [cols, rows] = si->NumColumnsRows();
    if (y < 0 || y >= rows || texts->len > cols) {
        vm.BuiltinError(cols == 0 ? cat("ts.set_row_text: the current cell has no sub-grid")
                                  : cat("ts.set_row_text: row ", y, " with ", texts->len,
                                        " texts is invalid, the grid has ", cols, " columns and ",
                                        rows, " rows"));
    }
    std::vector<std::string_view> t;
    for (iint i = 0; i < texts->len; i++) t.push_back(texts->AtS(i).sval()->strv());
    si->SetRowText((int)y, t);
}

BUILTIN(delete, "position,size", "I}:2I}:2", "",
    "clears the cells denoted by position/size. also removes columns/rows if they become "
    "completely empty, or the entire grid.")
(VM &, iint2 position, iint2 size) {
    auto p = ToVec<int2>(position);
    auto s = ToVec<int2>(size);
    si->Delete(p.x, p.y, s.x, s.y);
}

BUILTIN(set_background_color, "color,recursive", "F}:4B?", "",
    "sets the background color of the current cell. with recursive, also of all cells nested "
    "inside it")
(VM &, double4 color, iint recursive) {
    auto col = ToVec<float3>(color);
    si->SetBackgroundColor(*(uint32_t *)quantizec(col, 0.0f).data(), recursive != 0);
}

BUILTIN(set_text_color, "color,recursive", "F}:4B?", "",
    "sets the text color of the current cell. with recursive, also of all cells nested inside it")
(VM &, double4 color, iint recursive) {
    auto col = ToVec<float3>(color);
    si->SetTextColor(*(uint32_t *)quantizec(col, 0.0f).data(), recursive != 0);
}

BUILTIN(set_text_filtered, "filtered", "B", "", "sets the text filtered of the current cell")
(VM &, iint filtered) {
    si->SetTextFiltered(filtered != 0);
}

BUILTIN(is_text_filtered, "", "", "B", "whether the text of the current cell is filtered")
(VM &) {
    return (iint)si->IsTextFiltered();
}

BUILTIN(set_border_color, "color,recursive", "F}:4B?", "",
    "sets the border color of the current grid. with recursive, also of all grids nested "
    "inside it")
(VM &, double4 color, iint recursive) {
    auto col = ToVec<float3>(color);
    si->SetBorderColor(*(uint32_t *)quantizec(col, 0.0f).data(), recursive != 0);
}

BUILTIN(get_relative_size, "", "", "I", "returns the relative text size of the current cell")
(VM &) {
    return (iint)si->GetRelativeSize();
}

BUILTIN(set_relative_size, "size", "I", "",
    "sets the relative size (0 is normal, -1 is smaller etc.) of the current cell")
(VM &, iint s) {
    si->SetRelativeSize(geom::clamp((int)s, -10, 10));
}

BUILTIN(set_style_bits, "stylebits", "I", "",
    "sets one or more styles (bold = 1, italic = 2, fixed = 4, underline = 8,"
    " strikethru = 16) on the current cell")
(VM &, iint s) {
    si->SetStyle((int)s);
}

BUILTIN(get_style_bits, "", "", "I", "returns the stylebits of the current cell")
(VM &) {
    return (iint)si->GetStyle();
}

// Positions in the text count UTF-8 bytes, like Lobster's string functions, and have to start a
// character (or be the end of the text).
static void CheckSpan(VM &vm, const char *builtin, iint start, iint size, bool atchar) {
    auto t = si->GetText();
    auto len = (iint)t.size();
    auto ischarstart = [&](iint p) { return p == len || (t[p] & 0xC0) != 0x80; };
    if (start < 0 || size < 0 || start + size > len || (atchar && start >= len) ||
        !ischarstart(start) || !ischarstart(start + size)) {
        vm.BuiltinError(cat(builtin, ": position ", start, atchar ? "" : cat(" with size ", size),
                            " is outside the text (", len,
                            " bytes) or not at the start of a character"));
    }
}

BUILTIN(set_span_style_bits, "start,size,stylebits", "III", "",
    "sets the styles (see set_style_bits) of size bytes of the text of the current cell from "
    "byte start, counted like find_string(get_text(), ...) does. the rest keeps its style. "
    "set_style_bits() and set_text() make the whole text one style and color again.")
(VM &vm, iint start, iint size, iint s) {
    CheckSpan(vm, "ts.set_span_style_bits", start, size, false);
    si->SetSpanStyle((int)start, (int)size, (int)s);
}

BUILTIN(get_span_style_bits, "pos", "I", "I",
    "returns the stylebits of the character at byte pos of the text of the current cell")
(VM &vm, iint pos) {
    CheckSpan(vm, "ts.get_span_style_bits", pos, 0, true);
    return (iint)si->GetSpanStyle((int)pos);
}

BUILTIN(set_span_text_color, "start,size,color", "IIF}:4", "",
    "sets the text color of size bytes of the text of the current cell from byte start (see "
    "set_span_style_bits).")
(VM &vm, iint start, iint size, double4 color) {
    CheckSpan(vm, "ts.set_span_text_color", start, size, false);
    auto col = ToVec<float3>(color);
    si->SetSpanTextColor((int)start, (int)size, *(uint32_t *)quantizec(col, 0.0f).data());
}

BUILTIN(get_span_text_color, "pos", "I", "F}:4",
    "returns the text color of the character at byte pos of the text of the current cell")
(VM &vm, iint pos) {
    CheckSpan(vm, "ts.get_span_text_color", pos, 0, true);
    uint32_t c = si->GetSpanTextColor((int)pos);
    return ToVec<double4>(color2vec(*(byte4 *)&c));
}

BUILTIN(set_link, "start,size,target,internal", "IISB?", "",
    "links size bytes of the text of the current cell from byte start (see set_span_style_bits) "
    "to target: a URL or a file (relative to the document), or with internal the nearest cell "
    "whose text is target, as formulas find names. what was linked there before is replaced, and "
    "an empty target removes the links there. set_text() removes all links.")
(VM &vm, iint start, iint size, LString *target, iint internal) {
    CheckSpan(vm, "ts.set_link", start, size, false);
    si->SetLink((int)start, (int)size, target->strv(), internal != 0);
}

BUILTIN(get_link, "pos", "I", "SB",
    "returns the target of the link of the character at byte pos of the text of the current "
    "cell (empty if it has none), and whether the link is internal (see set_link)")
(VM &vm, LString **target, iint pos) {
    CheckSpan(vm, "ts.get_link", pos, 0, true);
    auto [t, internal] = si->GetLink((int)pos);
    *target = vm.NewString(t);
    return (iint)internal;
}

BUILTIN(set_text_alignment, "alignment", "I", "",
    "sets the text alignment of the current cell (automatic = 0, left = 1, center = 2,"
    " right = 3). Automatic aligns right-to-left text (such as Arabic or Hebrew) right,"
    " and all other text left")
(VM &vm, iint a) {
    if (a < 0 || a > 3) {
        vm.BuiltinError(
            cat("ts.set_text_alignment: alignment ", a, " is invalid, it must be 0..3"));
    }
    si->SetTextAlignment((int)a);
}

BUILTIN(get_text_alignment, "", "", "I",
    "returns the text alignment of the current cell (see set_text_alignment)")
(VM &) {
    return (iint)si->GetTextAlignment();
}

BUILTIN(set_vertical_alignment, "alignment", "I", "",
    "sets the vertical alignment of the current cell's text and grid in the height of its row"
    " (automatic = 0, top = 1, middle = 2, bottom = 3). Automatic is top, except for cells"
    " without a grid in line style, which are centered")
(VM &vm, iint a) {
    if (a < 0 || a > 3) {
        vm.BuiltinError(
            cat("ts.set_vertical_alignment: alignment ", a, " is invalid, it must be 0..3"));
    }
    si->SetVerticalAlignment((int)a);
}

BUILTIN(get_vertical_alignment, "", "", "I",
    "returns the vertical alignment of the current cell (see set_vertical_alignment)")
(VM &) {
    return (iint)si->GetVerticalAlignment();
}

BUILTIN(get_render_style, "", "", "I",
    "returns how the grid of the current cell is drawn (grid = 0, bubble = 1, line = 2), as set"
    " with the Layout & Render Style menu")
(VM &) {
    return (iint)si->GetRenderStyle();
}

BUILTIN(is_vertical_layout, "", "", "B",
    "whether the grid of the current cell is laid out vertically, below its text, rather than"
    " horizontally, next to it (see the Layout & Render Style menu)")
(VM &) {
    return (iint)si->IsVerticalLayout();
}

BUILTIN(set_status_message, "message", "S", "", "sets the status message in TreeSheets")
(VM &, LString *s) {
    si->SetStatusMessage(s->strv());
}

BUILTIN(agent_result, "result", "S", "",
    "reports a value back to the connected agent for the current eval request, if any")
(VM &, LString *s) {
    si->SetAgentResult(s->strv());
}

BUILTIN(close_agent_socket, "", "", "",
    "closes the agent socket once the current eval request is answered, as unchecking "
    "Script > Agent Socket does")
(VM &) {
    si->CloseAgentSocket();
}

BUILTIN(get_filename_from_user, "is_save", "I", "S",
    "gets a filename using a file dialog. empty string if cancelled.")
(VM &vm, iint is_save) {
    return vm.NewString(si->GetFileNameFromUser(is_save != 0));
}

BUILTIN(get_filename, "", "", "S", "gets the current documents file name")
(VM &vm) {
    return vm.NewString(si->GetFileName());
}

BUILTIN(get_open_filenames, "", "", "S]",
    "gets the file names of all open documents, in tab order (an empty string for a document "
    "that was never saved). switch to one with load_document")
(VM &vm) {
    auto v = (LVector *)vm.NewVec(0, 0, TYPE_ELEM_VECTOR_OF_STRING);
    for (auto &filename : si->GetOpenFileNames()) v->Push(vm, vm.NewString(filename));
    return v;
}

BUILTIN(load_document, "filename,password", "SS?", "B",
    "loads a document, and makes it the active one. if it is already open (the same file, "
    "even by another path), switches to its tab instead, without reloading it, so unsaved "
    "changes are kept. to return, call it again with the get_filename from before. an "
    "encrypted document is decrypted with password if given (a wrong one fails without "
    "asking), otherwise a dialog asks for it. returns false if failed.")
(VM &, LString *filename, LString *password) {
    return (iint)si->LoadDocument(filename->data(), password ? password->data() : nullptr);
}

BUILTIN(new_document, "cols,rows", "II", "",
    "opens a new, unsaved document in a new tab with a root grid of the given size, and makes "
    "it the active one. cols and rows must be at least 1, and cols * rows at most 65536, or "
    "this is a runtime error.")
(VM &vm, iint cols, iint rows) {
    CheckNewGridSize(vm, "ts.new_document", cols, rows);
    si->NewDocument((int)cols, (int)rows);
}

BUILTIN(save_document, "saveas", "I", "B",
    "saves the current document to disk, same as the Save (saveas=false) / Save As "
    "(saveas=true) menu actions. if the document has no filename yet, always shows a save "
    "dialog. returns false if the save failed or the dialog was cancelled.")
(VM &, iint saveas) {
    return (iint)si->SaveDocument(saveas != 0);
}

BUILTIN(save_document_as, "filename", "S", "B",
    "saves the current document to the given filename, without ever showing a save dialog "
    "(unlike save_document(true)). appends .cts if filename has no extension, and makes this "
    "the document's filename for subsequent save_document() calls. returns false if failed.")
(VM &, LString *filename) {
    return (iint)si->SaveDocumentAs(filename->data());
}

BUILTIN(set_password, "password", "S", "B",
    "sets the password to encrypt the current document with, from its next save on (same as "
    "the Set Password menu action). an empty password makes it save unencrypted again. returns "
    "false if failed.")
(VM &, LString *password) {
    return (iint)si->SetPassword(password->data());
}

BUILTIN(set_autoexport, "html,pdf", "IB", "",
    "sets the exports made alongside the current document whenever it is saved (same as the "
    "Autoexport menu items): html 0 = none, 1 = HTML with images, 2 = HTML without images, and "
    "pdf = true for a PDF too (only in builds with PDF export). the HTML and PDF are written in "
    "the background, so they are there shortly after the save. stored in the document, which "
    "needs saving afterwards.")
(VM &vm, iint html, iint pdf) {
    if (html < 0 || html > 2) {
        vm.BuiltinError(cat("ts.set_autoexport: html must be 0, 1 or 2, not ", html));
    }
    si->SetAutoExport((int)html, pdf != 0);
}

BUILTIN(get_autoexport, "", "", "IB",
    "returns the exports made alongside the current document whenever it is saved, as html "
    "and pdf (see set_autoexport)")
(VM &, iint *html) {
    auto [h, pdf] = si->GetAutoExport();
    *html = h;
    return (iint)pdf;
}

BUILTIN(set_window_size, "width,height", "II", "", "resizes the window")
(VM &, iint w, iint h) {
    si->SetWindowSize((int)w, (int)h);
}

BUILTIN(get_last_edit, "", "", "I",
    "gets the timestamp of the last edit in milliseconds since the Unix/C epoch")
(VM &) {
    return (iint)si->GetLastEdit();
}

BUILTIN(get_current_time, "", "", "I",
    "gets the current timestamp in milliseconds since the Unix/C epoch")
(VM &) {
    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    return (iint)milliseconds;
}

BUILTIN(is_tag, "", "", "B", "whether the current cell text is a tag")
(VM &) {
    return (iint)si->IsTag();
}

BUILTIN(has_image, "", "", "B", "whether the current cell has an image")
(VM &) {
    return (iint)si->HasImage();
}

BUILTIN(get_column_width, "", "", "I", "get the column width of the current cell")
(VM &) {
    return (iint)si->GetColWidth();
}

BUILTIN(set_column_width, "width", "I", "", "set the column width of the current cell")
(VM &, iint w) {
    si->SetColWidth((int)w);
}

BUILTIN(remove_image, "", "", "", "remove image in the current cell")
(VM &) {
    si->RemoveImage();
}

BUILTIN(set_image, "filename", "S", "B", "set image for the current cell")
(VM &, LString *filename) {
    return (iint)si->SetImage(filename->data());
}

BUILTIN(set_image_display_scale, "scale", "I", "", "set display scale (in integer percentage)")
(VM &, iint w) {
    si->SetImageDisplayScale((int)w);
}

BUILTIN(undo, "", "", "B", "undoes the last edit, if any. returns whether there was one.")
(VM &) {
    return (iint)si->Undo();
}

BUILTIN(redo, "", "", "B", "redoes the last undone edit, if any. returns whether there was one.")
(VM &) {
    return (iint)si->Redo();
}

BUILTIN(is_grid, "", "", "B", "whether the current cell has a sub-grid")
(VM &) {
    return (iint)si->IsGrid();
}

BUILTIN(get_cell_type, "", "", "I",
    "returns the evaluation type of the current cell: 0 = data, 1 = operation, "
    "2 = variable assign, 3 = horizontal view, 4 = variable read, 5 = vertical view, "
    "6 = formula (see set_formula)")
(VM &) {
    return (iint)si->GetCellType();
}

BUILTIN(is_folded, "", "", "B", "whether the current cell's grid is folded (collapsed)")
(VM &) {
    return (iint)si->IsFolded();
}

BUILTIN(set_folded, "folded", "B", "", "folds or unfolds the current cell's grid")
(VM &, iint folded) {
    si->SetFolded(folded != 0);
}

BUILTIN(get_background_color, "", "", "F}:4", "gets the background color of the current cell")
(VM &) {
    uint32_t c = si->GetBackgroundColor();
    return ToVec<double4>(color2vec(*(byte4 *)&c));
}

BUILTIN(get_text_color, "", "", "F}:4", "gets the text color of the current cell")
(VM &) {
    uint32_t c = si->GetTextColor();
    return ToVec<double4>(color2vec(*(byte4 *)&c));
}

BUILTIN(get_border_color, "", "", "F}:4", "gets the border color of the current grid")
(VM &) {
    uint32_t c = si->GetBorderColor();
    return ToVec<double4>(color2vec(*(byte4 *)&c));
}

BUILTIN(get_version, "", "", "S", "returns the TreeSheets version string")
(VM &vm) {
    return vm.NewString(si->GetVersion());
}

BUILTIN(get_executable_path, "", "", "S", "returns the path of the running TreeSheets executable")
(VM &vm) {
    return vm.NewString(si->GetExecutablePath());
}

BUILTIN(get_data_path, "relpath", "S", "S",
    "returns the path of a data file or folder of TreeSheets, such as \"scripts/\": next to "
    "the executable if it exists there, else in the installed data folder")
(VM &vm, LString *relpath) {
    return vm.NewString(si->GetDataPath(relpath->strv()));
}

BUILTIN(get_doc_path, "relpath", "S", "S",
    "returns the path of a documentation file or folder of TreeSheets, such as \"examples/\" or "
    "\"docs/\": next to the executable if it exists there, else in the installed doc folder")
(VM &vm, LString *relpath) {
    return vm.NewString(si->GetDocPath(relpath->strv()));
}

BUILTIN(find_exact, "text", "S", "B",
    "searches the subtree of the current cell (including itself) for a cell whose text exactly "
    "equals the given string, and makes it current if found. returns whether a match was found.")
(VM &, LString *text) {
    return (iint)si->FindExact(text->strv());
}

BUILTIN(copy_current, "", "", "",
    "deep-clones the current cell, including its subtree, into an in-process scripting "
    "clipboard, for use with paste_into_current()")
(VM &) {
    si->CopyCurrent();
}

BUILTIN(paste_into_current, "", "", "B",
    "pastes the contents of the scripting clipboard (see copy_current()) into the current "
    "cell, the same way a manual paste would. returns false if nothing has been copied yet, "
    "or the current cell has no parent (is the root).")
(VM &) {
    return (iint)si->PasteIntoCurrent();
}

BUILTIN(get_subtree_text, "format", "I", "S",
    "exports the subtree of the current cell to text in one call: 0 = plain indented text, "
    "1 = csv, 2 = xml, 3 = json (a cell is its text, or one with a grid an object with text "
    "and grid, the rows as arrays of cells). much cheaper than manually walking the subtree "
    "with goto_child/get_text in a loop.")
(VM &vm, iint format) {
    return vm.NewString(si->GetSubtreeText((int)format));
}

BUILTIN(set_cell_type, "type", "I", "",
    "sets the evaluation type of the current cell (see get_cell_type), same as the Program "
    "menu items. like there, a cell only becomes an operation (1) if its text is one, "
    "otherwise it becomes data. a formula (6) takes its text as formula. any other type than "
    "0..6 is a runtime error.")
(VM &vm, iint type) {
    if (type < 0 || type > 6) {
        vm.BuiltinError(cat("ts.set_cell_type: type ", type, " is invalid, it must be 0..6"));
    }
    si->SetCellType((int)type);
}

BUILTIN(evaluate, "format", "I", "S",
    "evaluates the current cell the way Program > Run evaluates the whole document (which is "
    "what this does on the root cell): fills in the result views in its grid, and returns "
    "the result in the given format (see get_subtree_text), or an empty string if there is "
    "none. can be undone like any other edit.")
(VM &vm, iint format) {
    return vm.NewString(si->Evaluate((int)format));
}

BUILTIN(grid_count, "", "", "I",
    "returns the number of cells in the grid of the current cell whose text is a number. "
    "cells with other text and empty cells are skipped, as is anything inside sub-grids "
    "(only the direct children count). this is also what grid_sum, grid_min, grid_max, "
    "grid_avg and grid_median aggregate.")
(VM &) {
    return (iint)si->GridNumbers().size();
}

BUILTIN(grid_sum, "", "", "F",
    "returns the sum of the numbers in the grid of the current cell (see grid_count), "
    "or 0 if there are none")
(VM &) {
    return aggregate::Sum(si->GridNumbers());
}

BUILTIN(grid_min, "", "", "F",
    "returns the smallest number in the grid of the current cell (see grid_count), "
    "or 0 if there are none")
(VM &) {
    return aggregate::Min(si->GridNumbers());
}

BUILTIN(grid_max, "", "", "F",
    "returns the largest number in the grid of the current cell (see grid_count), "
    "or 0 if there are none")
(VM &) {
    return aggregate::Max(si->GridNumbers());
}

BUILTIN(grid_avg, "", "", "F",
    "returns the average of the numbers in the grid of the current cell (see grid_count), "
    "or 0 if there are none")
(VM &) {
    return aggregate::Avg(si->GridNumbers());
}

BUILTIN(grid_median, "", "", "F",
    "returns the median of the numbers in the grid of the current cell (see grid_count), "
    "i.e. the middle one when sorted, or the average of the two middle ones if their count "
    "is even. 0 if there are none.")
(VM &) {
    return aggregate::Median(si->GridNumbers());
}

static LVector *PathVec(VM &vm, const std::vector<int> &path) {
    auto v = vm.NewVec(0, ssize(path), TYPE_ELEM_VECTOR_OF_INT);
    for (auto n : path) v->Push(vm, Value((iint)n));
    return v;
}

BUILTIN(get_path, "", "", "I]",
    "returns where the current cell is: its child index (see goto_child) in the grid of each "
    "cell from the root down, which is empty for the root. goto_path returns there, also in a "
    "later script, as long as the cells on the way stay where they are.")
(VM &vm) {
    return PathVec(vm, si->GetPath());
}

BUILTIN(goto_path, "path", "I]", "",
    "makes the cell at path (see get_path) the current one. it is a runtime error if the path "
    "isn't in the document.")
(VM &vm, LVector *path) {
    std::vector<int> p;
    for (iint i = 0; i < path->len; i++) {
        p.push_back((int)std::clamp<iint>(path->AtS(i).ival(), -1, INT_MAX));
    }
    if (auto i = si->GoToPath(p); i >= 0) {
        vm.BuiltinError(cat("ts.goto_path: element ", i, " (", path->AtS(i).ival(),
                            ") of the path is not a child index of a grid"));
    }
}

BUILTIN(find_text, "text,ignorecase", "SB?", "I]]",
    "returns the paths (see get_path) of the cells in the subtree of the current cell "
    "(including itself) whose text contains text, in document order, ignoring case if "
    "ignorecase is true.")
(VM &vm, LString *text, iint ignorecase) {
    auto paths = si->FindText(text->strv(), ignorecase != 0);
    auto v = vm.NewVec(0, ssize(paths), TYPE_ELEM_VECTOR_OF_VECTOR_OF_INT);
    for (auto &path : paths) v->Push(vm, Value(PathVec(vm, path)));
    return v;
}

BUILTIN(export_image, "filename", "S", "B",
    "saves the current cell as it is drawn in the current view (see goto_view), with what is "
    "inside it, as a PNG image, or WebP if filename ends in .webp (in builds that support it), "
    "like File > Export > Image does for the whole view. returns false if the cell isn't drawn "
    "in the current view (it is inside a folded grid or outside the zoomed in cell), or the "
    "file couldn't be written.")
(VM &, LString *filename) {
    return (iint)si->ExportImage(filename->strv());
}

BUILTIN_OUTS(get_screen_rect, "", "", "I}:2I}:2",
    "returns the (x,y) position on the screen and the (xs,ys) size in pixels of where the "
    "current cell is drawn in the window, as of now: changes the script makes to the view, "
    "such as select(), show only after it is done. zeroes if the cell isn't drawn in the "
    "current view (see export_image).")
(VM &, iint2 *out0, iint2 *out1) {
    auto b = si->ScreenRect();
    *out0 = ToVec<iint2>(int2(b.first));
    *out1 = ToVec<iint2>(int2(b.second));
}

BUILTIN(is_modified, "", "", "B",
    "whether the current document has changes that are not saved yet")
(VM &) {
    return (iint)si->IsModified();
}

#undef BUILTIN_GROUP
#undef BUILTIN_SYM

NativeRegistry natreg;  // FIXME: global.

string InitLobster(ScriptInterface *_si, const char *exefilepath, const char *auxfilepath,
                   bool from_bundle, FileLoader sl) {
    si = _si;
    min_output_level = OUTPUT_PROGRAM;
    string err;
    try {
        RegisterBuiltin(natreg, "ts", "treesheets", treesheets_builtins);
        RegisterCoreLanguageBuiltins(natreg);
        // Finalizes registration, filling in the JIT symbol table RunTCC/RunMIR link the
        // generated code against; RunTCC segfaults walking that table if this is skipped.
        EnginePreInit(natreg);
        InitPlatform(exefilepath, auxfilepath, from_bundle, sl);
    } catch (string &s) { err = s; }
    return err;
}

string RunLobster(std::string_view filename, std::string_view code) {
    // Like the lobster executable does for its main file, look for files next to the script
    // first, but only while it runs: another script may be in another folder.
    struct ScriptDir {
        string dir;
        ~ScriptDir() {
            if (!dir.empty()) { std::erase(data_dirs, dir); }
        }
    } scriptdir;
    if (code.empty()) {
        auto path = SanitizePath(filename);
        if (string dir(StripFilePart(path));
            !dir.empty() && std::ranges::find(data_dirs, dir) == data_dirs.end()) {
            data_dirs.insert(data_dirs.begin(), dir);
            scriptdir.dir = dir;
        }
    }
    string err;
    try {
        CompileOptions opts;
        string c_codegen;
        // Lobster loads the file only for a null view: an empty one is an empty program.
        err = Compile(natreg, filename, code.empty() ? string_view {} : code, opts, c_codegen);
        if (err.empty()) {
            RunOptions ropts;
            RunJIT(natreg, filename, c_codegen, {}, opts, ropts, err);
        }
    } catch (string &s) {
        err = s;
    }
    return err;
}

void TSDumpBuiltinDoc() { DumpBuiltinDoc(natreg, true); }

}  // namespace script
