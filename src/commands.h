// The commands in the menus, as a table that the menus are made from (see TSFrame::MakeMenu()):
// their names, keys, help texts, and which are checked. What they do is in Sheet::Action(),
// Document::Action() and TSFrame::OnMenu().

#ifdef __WXMAC__
    #define CTRLORALT "CTRL"
    #define ALTORCTRL "ALT"
#else
    #define CTRLORALT "ALT"
    #define ALTORCTRL "CTRL"
#endif

struct Command {
    enum class Kind { Item, Check, Toggle, Radio, Separator, Menu };
    Kind kind;
    int id {0};
    wxString label;
    wxString key {};
    wxString help {};
    bool checked {false};
    vector<Command> sub {};

    static Command Item(int id, const wxString &label, const wxString &key = "",
                        const wxString &help = "") {
        return {Kind::Item, id, label, key, help};
    }
    // Checked as the selection is, see TSFrame::OnUpdateStyle() and those after it.
    static Command Check(int id, const wxString &label, const wxString &key = "",
                         const wxString &help = "") {
        return {Kind::Check, id, label, key, help};
    }
    // Settings. They have no key, not even one the user sets: that is stored by the label, which
    // can be the name of the setting itself.
    static Command Toggle(int id, bool checked, const wxString &label, const wxString &help = "") {
        return {Kind::Toggle, id, label, "", help, checked};
    }
    static Command Radio(int id, bool checked, const wxString &label, const wxString &help = "") {
        return {Kind::Radio, id, label, "", help, checked};
    }
    static Command Separator() { return {Kind::Separator}; }
    // With an id, a menu that the frame fills or uses elsewhere as well.
    static Command Menu(const wxString &label, vector<Command> sub, const wxString &help = "",
                        int id = 0) {
        return {Kind::Menu, id, label, "", help, false, std::move(sub)};
    }

    static vector<Command> MenuBar() {
        const auto layhelp =
            _("Hold Shift when choosing it to change the selected cells, not the ones inside");
        return {
            Menu(_("&File"),
                 {
                     Item(wxID_NEW, _("&New"), "CTRL+N", _("Create a new document")),
                     Menu(_("New from &Template"), {}, "", A_TEMPLATE),
                     Item(wxID_OPEN, _("&Open..."), "CTRL+O", _("Open an existing document")),
                     Item(wxID_CLOSE, _("&Close"), "CTRL+W", _("Close current document")),
                     Menu(_("&Recent files"), {}, "", wxID_FILE1),
                     Item(wxID_SAVE, _("&Save"), "CTRL+S", _("Save current document")),
                     Item(wxID_SAVEAS, _("Save &As..."), "",
                          _("Save current document with a different filename")),
                     Item(A_SAVEALL, _("Save All")),
                     Item(A_SETPASSWORD, _("Set Pass&word..."), "",
                          _("Encrypt the current document with a password when saving it")),
                     Menu(_("Autoexport to HTML"),
                          {
                              Radio(A_AUTOEXPORT_HTML_NONE, false, _("No autoexport")),
                              Radio(A_AUTOEXPORT_HTML_WITH_IMAGES, false, _("Export with images"),
                                    _("Export to a HTML file with exported images alongside "
                                      "the original TreeSheets file when document is saved")),
                              Radio(A_AUTOEXPORT_HTML_WITHOUT_IMAGES, false,
                                    _("Export without images"),
                                    _("Export to a HTML file alongside the original "
                                      "TreeSheets file when document is saved")),
                          }),
                     #ifdef ENABLE_WXPDFDOC
                     Toggle(A_AUTOEXPORT_PDF, false, _("Autoexport to PDF")),
                     #endif
                     Separator(),
                     Item(A_PAGESETUP, _("Page Setup...")),
                     Item(A_PRINTSCALE, _("Set Print Scale...")),
                     Item(wxID_PREVIEW, _("Print preview...")),
                     Item(wxID_PRINT, _("&Print..."), "CTRL+P"),
                     Separator(),
                     Menu(_("Export &view as"),
                          {
                              Item(A_EXPXML, _("&XML..."), "",
                                   _("Export the current view as XML (which can also be reimported "
                                     "without losing structure)")),
                              Separator(),
                              Item(A_EXPHTMLT, _("&HTML (Tables+Styling)..."), "",
                                   _("Export the current view as HTML using nested tables, that "
                                     "will look somewhat like the TreeSheet")),
                              Item(A_EXPHTMLTE, _("&HTML (Tables+Styling+Images)..."), "",
                                   _("Export the curent view as HTML using nested tables and "
                                     "exported images")),
                              Item(A_EXPHTMLB, _("HTML (&Bullet points)..."), "",
                                   _("Export the current view as HTML as nested bullet points.")),
                              Item(A_EXPHTMLO, _("HTML (&Outline)..."), "",
                                   _("Export the current view as HTML as nested headers, suitable "
                                     "for importing into Word's outline mode")),
                              Separator(),
                              Item(A_EXPTEXT, _("Indented &Text..."), "",
                                   _("Export the current view as tree structured text, using "
                                     "spaces for each indentation level. Suitable for importing "
                                     "into mindmanagers and general text programs")),
                              Item(A_EXPCSV, _("&Comma delimited text (CSV, flat)..."), "",
                                   _("Export the grid of the current view as CSV, skipping "
                                     "sub-grids. Good for spreadsheets and databases (use the "
                                     "Flatten operation first to include sub-grids)")),
                              Item(A_EXPTSV, _("Tab &delimited text (TSV, flat)..."), "",
                                   _("Export the grid of the current view as tab separated text, "
                                     "skipping sub-grids. Good for spreadsheets (use the Flatten "
                                     "operation first to include sub-grids)")),
                              Separator(),
                              Item(A_EXPIMAGE, _("&Image..."), "",
                                   _("Export the current view as an image. Useful for faithful "
                                     "renderings of the TreeSheet, and programs that don't accept "
                                     "any of the above options")),
                              Item(A_EXPSVG, _("&Vector graphics..."), "",
                                   _("Export the current view to a SVG vector file.")),
                              #ifdef ENABLE_WXPDFDOC
                              Item(A_EXPPDF, _("&PDF..."), "",
                                   _("Export the current view to a PDF file.")),
                              #endif
                          }),
                     Menu(_("Import from"),
                          {
                              Item(A_IMPXML, _("XML...")),
                              Item(A_IMPXMLA, _("XML (attributes too, for OPML etc)...")),
                              Item(A_IMPTXTI, _("Indented text...")),
                              Item(A_IMPTXTC, _("Comma delimited text (CSV)...")),
                              Item(A_IMPTXTS, _("Semi-Colon delimited text (CSV)...")),
                              Item(A_IMPTXTT, _("Tab delimited text...")),
                          }),
                     Separator(),
                     Item(wxID_EXIT, _("&Exit"), "CTRL+Q", _("Quit this program")),
                 }),
            Menu(_("&Edit"),
                 {
                     Item(wxID_CUT, _("Cu&t"), "CTRL+X", _("Cut selection")),
                     Item(wxID_COPY, _("&Copy"), "CTRL+C", _("Copy selection")),
                     Item(wxID_PASTE, _("&Paste"), "CTRL+V", _("Paste clipboard contents")),
                     Menu(_("Cop&y Special"),
                          {
                              Item(A_COPYWI, _("Copy with &Images"), "CTRL+ALT+C"),
                              Item(A_COPYBM, _("&Copy as Bitmap")),
                              Item(A_COPYSVG, _("Copy as &SVG"), "",
                                   _("Copy the selection as SVG vector graphics")),
                              Item(A_COPYCT, _("Copy As Continuous Text")),
                          }),
                     Menu(_("Paste Speci&al"),
                          {
                              Item(A_PASTESTYLE, _("Paste Style Only"), "CTRL+SHIFT+V",
                                   _("only sets the colors and style of the copied cell, and keeps "
                                     "the text")),
                              Item(A_PASTENOSTYLE, _("Paste &without Styles"), "",
                                   _("Paste the copied cells with the styles of the cells around "
                                     "them, as new "
                                     "cells get")),
                              Item(A_PASTETEXT, _("Paste as &Text"), "",
                                   _("Paste the text of the clipboard without the styles of the "
                                     "copied cells")),
                              Item(A_PASTETSV, _("Paste as Tab-Separated &Grid"), "CTRL+ALT+V",
                                   _("Paste the text of the clipboard as a grid, with tabs "
                                     "separating the columns "
                                     "and lines separating the rows")),
                          }),
                     Separator(),
                     Item(A_COLLAPSE, _("Collapse Ce&lls"), "CTRL+L"),
                     Separator(),
                     Item(A_EDITNOTE, _("Edit &Note"), "CTRL+E",
                          _("Edit the note of the selected cell")),
                     Item(wxID_UNDO, _("&Undo"), "CTRL+Z",
                          _("revert the changes, one step at a time")),
                     Item(wxID_REDO, _("&Redo"), "CTRL+Y",
                          _("redo any undo steps, if you haven't made changes since")),
                     Separator(),
                     Item(A_DELETE, _("&Delete After"), "DEL",
                          _("Deletes the column of cells after the selected grid line, or the row "
                            "below")),
                     Item(A_BACKSPACE, _("Delete Before"), "BACK",
                          _("Deletes the column of cells before the selected grid line, or the row "
                            "above")),
                     Item(A_DELETE_WORD, _("Delete Word After"), "CTRL+DEL",
                          _("Deletes the entire word after the cursor")),
                     Item(A_BACKSPACE_WORD, _("Delete Word Before"), "CTRL+BACK",
                          _("Deletes the entire word before the cursor")),
                     Separator(),
                     Item(A_ENTERGRID, _("&Insert New Grid"),
                          #ifdef __WXMAC__
                          "CTRL+G",
                          #else
                          "INSERT",
                          #endif
                          _("Adds a grid to the selected cell")),
                     Item(A_ENTERGRIDN, _("Insert New &NxN Grid"), "CTRL+SHIFT+ENTER",
                          _("Adds a NxN grid to the selected cell")),
                     Item(A_DELGRID, _("Delete Grid"), "SHIFT+DEL",
                          _("Deletes the grids of the selected cells, keeping their text")),
                     Item(A_WRAP, _("&Wrap in new parent"), "F9",
                          _("Creates a new level of hierarchy around the current selection")),
                     Item(A_INDENT, _("Indent"), "SHIFT+ALT+RIGHT",
                          _("Moves the selected cells into the cell before them")),
                     Item(A_OUTDENT, _("Outdent"), "SHIFT+ALT+LEFT",
                          _("Moves the selected cells after their parent, taking along those that "
                            "follow")),
                     Separator(),
                     // F10 is tied to the OS on both Ubuntu and OS X, and SHIFT+F10 is now right
                     // click on all platforms?
                     Item(A_FOLD, _("Toggle Fold (CTRL+double-click)"),
                          #ifdef WIN32
                          "F10",
                          #else
                          "CTRL+F10",
                          #endif
                          _("Toggles showing the grid of the selected cell(s)")),
                     Item(A_FOLDALL, _("Fold All (CTRL+SHIFT+double-click)"), "CTRL+SHIFT+F10",
                          _("Folds the grid of the selected cell(s) recursively")),
                     Item(A_UNFOLDALL, _("Unfold All (CTRL+SHIFT+double-click)"), "CTRL+ALT+F10",
                          _("Unfolds the grid of the selected cell(s) recursively")),
                     Separator(),
                     Menu(_("&Selection"),
                          {
                              Item(A_NEXT,
                                   #ifdef __WXGTK__
                                   _("Move to next cell (TAB)")
                                   #else
                                   _("Move to next cell"), "TAB"
                                   #endif
                                       ),
                              Item(A_PREV,
                                   #ifdef __WXGTK__
                                   _("Move to previous cell (SHIFT+TAB)")
                                   #else
                                   _("Move to previous cell"), "SHIFT+TAB"
                                   #endif
                                       ),
                              Separator(),
                              Item(wxID_SELECTALL, _("Select &all in current grid/cell"), "CTRL+A"),
                              Separator(),
                              Item(A_LEFT,
                                   #ifdef __WXGTK__
                                   _("Move Selection Left (LEFT)")
                                   #else
                                   _("Move Selection Left"), "LEFT"
                                   #endif
                                       ),
                              Item(A_RIGHT,
                                   #ifdef __WXGTK__
                                   _("Move Selection Right (RIGHT)")
                                   #else
                                   _("Move Selection Right"), "RIGHT"
                                   #endif
                                       ),
                              Item(A_UP,
                                   #ifdef __WXGTK__
                                   _("Move Selection Up (UP)")
                                   #else
                                   _("Move Selection Up"), "UP"
                                   #endif
                                       ),
                              Item(A_DOWN,
                                   #ifdef __WXGTK__
                                   _("Move Selection Down (DOWN)")
                                   #else
                                   _("Move Selection Down"), "DOWN"
                                   #endif
                                       ),
                              Separator(),
                              Item(A_MLEFT, _("Move Cells Left"), "CTRL+LEFT"),
                              Item(A_MRIGHT, _("Move Cells Right"), "CTRL+RIGHT"),
                              Item(A_MUP, _("Move Cells Up"), "CTRL+UP"),
                              Item(A_MDOWN, _("Move Cells Down"), "CTRL+DOWN"),
                              Separator(),
                              Item(A_SLEFT, _("Extend Selection Left"), "SHIFT+LEFT"),
                              Item(A_SRIGHT, _("Extend Selection Right"), "SHIFT+RIGHT"),
                              Item(A_SUP, _("Extend Selection Up"), "SHIFT+UP"),
                              Item(A_SDOWN, _("Extend Selection Down"), "SHIFT+DOWN"),
                              Separator(),
                              Item(A_SROWS, _("Extend Selection Full Rows"), "CTRL+SHIFT+B"),
                              Item(A_SCLEFT, _("Extend Selection Rows Left"), "CTRL+SHIFT+LEFT"),
                              Item(A_SCRIGHT, _("Extend Selection Rows Right"), "CTRL+SHIFT+RIGHT"),
                              Separator(),
                              Item(A_SCOLS, _("Extend Selection Full Columns"), "CTRL+SHIFT+A"),
                              Item(A_SCUP, _("Extend Selection Columns Up"), "CTRL+SHIFT+UP"),
                              Item(A_SCDOWN, _("Extend Selection Columns Down"), "CTRL+SHIFT+DOWN"),
                              Separator(),
                              Item(A_CANCELEDIT, _("Select &Parent"), "ESC"),
                              Item(A_ENTERGRID, _("Select First &Child"), "SHIFT+ENTER"),
                              Separator(),
                              Item(A_LINK, _("Go To &Matching Cell (Text)"), "F6"),
                              Item(A_LINKREV, _("Go To Matching Cell (Text, Reverse)"), "SHIFT+F6"),
                              Item(A_LINKIMG, _("Go To Matching Cell (Image)"), "F7"),
                              Item(A_LINKIMGREV, _("Go To Matching Cell (Image, Reverse)"),
                                   "SHIFT+F7"),
                          }),
                     Menu(_("&Grid Reorganization"),
                          {
                              Item(A_TRANSPOSE, _("&Transpose"), "CTRL+SHIFT+T",
                                   _("changes the orientation of a grid")),
                              Item(A_SORT, _("Sort &Ascending"), "",
                                   _("Make a 1xN selection to indicate which column to sort on, "
                                     "and which rows to affect")),
                              Item(A_SORTD, _("Sort &Descending"), "",
                                   _("Make a 1xN selection to indicate which column to sort on, "
                                     "and which rows to affect")),
                              Item(A_HSWAP, _("Hierarchy &Swap"), "F8",
                                   _("Swap all cells with this text at this level (or above) with "
                                     "the parent")),
                              Item(A_HIFY, _("&Hierarchify"), "",
                                   _("Convert an NxN grid with repeating elements per column into "
                                     "an 1xN grid with hierarchy, useful to convert data from "
                                     "spreadsheets")),
                              Item(A_FLATTEN, _("&Flatten"), "",
                                   _("Takes a hierarchy (nested 1xN or Nx1 grids) and converts it "
                                     "into a flat NxN grid, useful for export to spreadsheets")),
                          }),
                     Menu(_("&Layout && Render Style"),
                          {
                              Item(A_V_GS, _("Vertical Layout with Grid Style Rendering"),
                                   CTRLORALT "+1", layhelp),
                              Item(A_V_BS, _("Vertical Layout with Bubble Style Rendering"),
                                   CTRLORALT "+2", layhelp),
                              Item(A_V_LS, _("Vertical Layout with Line Style Rendering"),
                                   CTRLORALT "+3", layhelp),
                              Separator(),
                              Item(A_H_GS, _("Horizontal Layout with Grid Style Rendering"),
                                   CTRLORALT "+4", layhelp),
                              Item(A_H_BS, _("Horizontal Layout with Bubble Style Rendering"),
                                   CTRLORALT "+5", layhelp),
                              Item(A_H_LS, _("Horizontal Layout with Line Style Rendering"),
                                   CTRLORALT "+6", layhelp),
                              Separator(),
                              Item(A_GS, _("Grid Style Rendering"), CTRLORALT "+7", layhelp),
                              Item(A_BS, _("Bubble Style Rendering"), CTRLORALT "+8", layhelp),
                              Item(A_LS, _("Line Style Rendering"), CTRLORALT "+9", layhelp),
                              Separator(),
                              Item(A_TEXTGRID, _("Toggle Vertical Layout"), CTRLORALT "+0",
                                   _("Make a hierarchy layout more vertical (default) or more "
                                     "horizontal")),
                          }),
                     Menu(_("&Images"),
                          {
                              Item(A_IMAGE, _("&Add..."), "",
                                   _("Add an image to the selected cell")),
                              Item(A_IMAGESVA, _("&Save as..."), "",
                                   _("Save image(s) from selected cell(s) to disk. Multiple images "
                                     "will be saved with a counter appended to each file name.")),
                              Item(A_IMAGECOPY, _("&Copy to clipboard"), "",
                                   _("Copy the image of the selected cell to the clipboard, at its "
                                     "original size")),
                              Separator(),
                              Item(A_IMAGESCP, _("Scale (re-sa&mple pixels, by %)"), "",
                                   _("Change the image(s) size if it is too big, by reducing the "
                                     "amount of pixels")),
                              Item(A_IMAGESCW, _("Scale (re-sample pixels, by &width)"), "",
                                   _("Change the image(s) size if it is too big, by reducing the "
                                     "amount of pixels")),
                              Item(A_IMAGESCF, _("Scale (&display only)"), "",
                                   _("Change the image(s) size if it is too big or too small, by "
                                     "changing the size shown on screen. Applies to all uses of "
                                     "this image.")),
                              Item(A_IMAGESCN, _("&Reset Scale (display only)"), "",
                                   _("Change the image(s) scale to match DPI of the current "
                                     "display. Applies to all uses of this image.")),
                              Separator(),
                              Item(A_SAVE_AS_JPEG, _("Embed as &JPEG"), "",
                                   _("Embed the image(s) in the selected cells in JPEG format "
                                     "(reduces data size)")),
                              Item(A_SAVE_AS_PNG, _("Embed as &PNG"), "",
                                   _("Embed the image(s) in the selected cells in PNG format "
                                     "(default)")),
                              Separator(),
                              Item(A_LASTIMAGE, _("Insert last image"), "SHIFT+ALT+I",
                                   _("Insert the last image that has been inserted before in "
                                     "TreeSheets.")),
                              Item(A_IMAGER, _("Remo&ve"), "",
                                   _("Remove image(s) from the selected cells")),
                          }),
                     Menu(_("&Browsing"),
                          {
                              Item(A_BROWSE, _("Open link in &browser"), "F5",
                                   _("Follows the link at the cursor or in the selected cell, or "
                                     "else opens its text in the browser")),
                              Item(A_BROWSEF, _("Open &file"), "F4",
                                   _("Opens up the text from the selected cell in default "
                                     "application for the file type")),
                              Item(A_HYPERLINK, _("&Link..."), "CTRL+K",
                                   _("Links the selected text to a web page, a file or the nearest "
                                     "cell with that text (CTRL+click follows it)")),
                          }),
                     Menu(_("Text &Editing"),
                          {
                              Item(A_LEFT, _("Cursor Left"), "LEFT"),
                              Item(A_RIGHT, _("Cursor Right"), "RIGHT"),
                              Item(A_MLEFT, _("Word Left"), "CTRL+LEFT"),
                              Item(A_MRIGHT, _("Word Right"), "CTRL+RIGHT"),
                              Separator(),
                              Item(A_SLEFT, _("Extend Selection Left"), "SHIFT+LEFT"),
                              Item(A_SRIGHT, _("Extend Selection Right"), "SHIFT+RIGHT"),
                              Item(A_SCLEFT, _("Extend Selection Word Left"), "CTRL+SHIFT+LEFT"),
                              Item(A_SCRIGHT, _("Extend Selection Word Right"), "CTRL+SHIFT+RIGHT"),
                              Item(A_SHOME, _("Extend Selection to Start"), "SHIFT+HOME"),
                              Item(A_SEND, _("Extend Selection to End"), "SHIFT+END"),
                              Separator(),
                              Item(A_HOME, _("Start of line of text"), "HOME"),
                              Item(A_END, _("End of line of text"), "END"),
                              Item(A_CHOME, _("Start of text"), "CTRL+HOME"),
                              Item(A_CEND, _("End of text"), "CTRL+END"),
                              Separator(),
                              Item(A_ENTERCELL, _("Enter/exit text edit mode"), "ENTER"),
                              Item(A_ENTERCELL_JUMPTOEND, _("...and jump to the end of the text"),
                                   "F2"),
                              Item(A_ENTERCELL_JUMPTOSTART,
                                   _("...and progress to the first cell in the new row"),
                                   ALTORCTRL "+ENTER"),
                              Item(A_PROGRESSCELL,
                                   _("...and progress to the next cell on the right"),
                                   CTRLORALT "+ENTER"),
                              Item(A_SPLITCELL, _("Split cell at the cursor"), "ALT+SHIFT+ENTER",
                                   _("Splits the text into two cells side by side in a subgrid")),
                              Item(A_CANCELEDIT, _("Cancel text edits"), "ESC"),
                          }),
                     Menu(_("Text Sizing"),
                          {
                              Item(A_INCSIZE, _("&Increase text size (SHIFT+mousewheel)"),
                                   "SHIFT+PGUP"),
                              Item(A_DECSIZE, _("&Decrease text size (SHIFT+mousewheel)"),
                                   "SHIFT+PGDN"),
                              Item(A_INCSIZENH,
                                   _("Increase text size (no sub grids, CTRL+SHIFT+mousewheel)"),
                                   "CTRL+SHIFT+PGUP"),
                              Item(A_DECSIZENH,
                                   _("Decrease text size (no sub grids, CTRL+SHIFT+mousewheel)"),
                                   "CTRL+SHIFT+PGDN"),
                              Item(A_RESETSIZE, _("&Reset text sizes"), "CTRL+SHIFT+S"),
                              Item(A_MINISIZE, _("&Shrink text of all sub-grids"), "CTRL+SHIFT+M"),
                              Separator(),
                              Item(A_INCWIDTH, _("Increase column width (ALT+mousewheel)"),
                                   "ALT+PGUP"),
                              Item(A_DECWIDTH, _("Decrease column width (ALT+mousewheel)"),
                                   "ALT+PGDN"),
                              Item(A_INCWIDTHNH,
                                   _("Increase column width (no sub grids, CTRL+ALT+mousewheel)"),
                                   "CTRL+ALT+PGUP"),
                              Item(A_DECWIDTHNH,
                                   _("Decrease column width (no sub grids, CTRL+ALT+mousewheel)"),
                                   "CTRL+ALT+PGDN"),
                              Item(A_RESETWIDTH, _("Reset column widths"), "CTRL+R",
                                   _("Reset the column widths in the selection to the default "
                                     "column width")),
                          }),
                     Menu(_("Text Style"),
                          {
                              Check(wxID_BOLD, _("Toggle cell &BOLD"), "CTRL+B"),
                              Check(wxID_ITALIC, _("Toggle cell &ITALIC"), "CTRL+I"),
                              Check(A_TT, _("Toggle cell &typewriter"), "CTRL+ALT+T"),
                              Check(wxID_UNDERLINE, _("Toggle cell &underlined"), "CTRL+U"),
                              Check(wxID_STRIKETHROUGH, _("Toggle cell &strikethrough"), "CTRL+T"),
                              Item(A_TOGGLECHECK, _("Toggle todo chec&kbox"), "CTRL+SHIFT+X",
                                   _("Starts the cell text with a checkbox, ticks it, or removes "
                                     "it (a click "
                                     "on it ticks or unticks it)")),
                              Separator(),
                              Menu(_("Text &alignment"),
                                   {
                                       Check(A_ALIGNAUTO, _("Align &automatically"), "CTRL+SHIFT+D",
                                             _("Align right-to-left text (such as Arabic or "
                                               "Hebrew) right, and all other "
                                               "text left")),
                                       Check(A_ALIGNLEFT, _("Align &left"), "CTRL+SHIFT+L",
                                             _("Align the text of the cell left")),
                                       Check(A_ALIGNCENTER, _("Align &center"), "CTRL+SHIFT+E",
                                             _("Center the text of the cell")),
                                       Check(A_ALIGNRIGHT, _("Align &right"), "CTRL+SHIFT+R",
                                             _("Align the text of the cell right")),
                                       Separator(),
                                       // Y, H and N are above each other on the keyboard. (Not U:
                                       // CTRL+SHIFT+U starts entering a character by its code in
                                       // GTK.)
                                       Check(A_VALIGNAUTO, _("Align vertically aut&omatically"), "",
                                             _("Align the content of the cell at the top, or in "
                                               "the middle in line style "
                                               "if it has no grid")),
                                       Check(A_ALIGNTOP, _("Align &top"), "CTRL+SHIFT+Y",
                                             _("Align the content of the cell at the top")),
                                       Check(A_ALIGNMIDDLE, _("Align &middle"), "CTRL+SHIFT+H",
                                             _("Align the content of the cell in the middle")),
                                       Check(A_ALIGNBOTTOM, _("Align &bottom"), "CTRL+SHIFT+N",
                                             _("Align the content of the cell at the bottom")),
                                   }),
                              Separator(),
                              Item(A_RESETSTYLE, _("&Reset text styles"), "CTRL+SHIFT+K"),
                              Item(A_RESETCOLOR, _("Reset &colors"), "CTRL+SHIFT+C"),
                              Separator(),
                              Item(A_LASTCELLCOLOR, _("Apply last cell color"), "SHIFT+ALT+C"),
                              Item(A_LASTTEXTCOLOR, _("Apply last text color"), "SHIFT+ALT+T"),
                              Item(A_LASTBORDCOLOR, _("Apply last border color"), "SHIFT+ALT+B"),
                              Item(A_OPENCELLCOLOR, _("Open cell colors"), "SHIFT+ALT+F9"),
                              Item(A_OPENTEXTCOLOR, _("Open text colors"), "SHIFT+ALT+F10"),
                              Item(A_OPENBORDCOLOR, _("Open border colors"), "SHIFT+ALT+F11"),
                              Item(A_OPENIMGDROPDOWN, _("Open image dropdown"), "SHIFT+ALT+F12"),
                          }),
                     Menu(_("Set Grid Border Width"),
                          {
                              Check(A_BORD0, _("Border &0"), "CTRL+SHIFT+9"),
                              Check(A_BORD1, _("Border &1"), "CTRL+SHIFT+1"),
                              Check(A_BORD2, _("Border &2"), "CTRL+SHIFT+2"),
                              Check(A_BORD3, _("Border &3"), "CTRL+SHIFT+3"),
                              Check(A_BORD4, _("Border &4"), "CTRL+SHIFT+4"),
                              Check(A_BORD5, _("Border &5"), "CTRL+SHIFT+5"),
                          }),
                     Menu(_("Tag"),
                          {
                              Item(A_TAGADD, _("&Add Cell Text as Tag")),
                              Item(A_TAGREMOVE, _("&Remove Cell Text from Tags")),
                              Item(A_NOP, _("&Set Cell Text to tag (use CTRL+RMB)"), "",
                                   _("Hold CTRL while pressing right mouse button to quickly set a "
                                     "tag for the current cell using a popup menu")),
                          }),
                 },
                 "", wxID_EDIT),
            Menu(
                _("&Search"),
                {
                    Item(wxID_FIND, _("&Search"), "CTRL+F", _("Find in document")),
                    Toggle(A_CASESENSITIVESEARCH, sys->casesensitivesearch,
                           _("Case-sensitive search")),
                    Toggle(A_RESTRICTVIEW, sys->restrictview,
                           _("Restrict search and replace to view"),
                           _("Search and replace in the visible content of the current view (no "
                             "folded "
                             "grids, no tiny cells)")),
                    Separator(),
                    Item(A_SEARCHNEXT, _("&Next Match"), "F3", _("Go to next search match")),
                    Item(A_SEARCHPREV, _("&Previous Match"), "SHIFT+F3",
                         _("Go to previous search match")),
                    Separator(),
                    Item(wxID_REPLACE, _("&Replace"), "CTRL+H", _("Find and replace in document")),
                    Item(A_REPLACEONCE, _("Replace in Current &Selection"), "CTRL+SHIFT+J"),
                    Item(A_REPLACEONCEJ, _("Replace in Current Selection && &Jump Next"), "CTRL+J"),
                    Item(A_REPLACEALL, _("Replace &All")),
                }),
            Menu(_("&View"),
                 {
                     Item(A_ZOOMIN, _("Zoom &In (CTRL+mousewheel)"), "CTRL+PGUP"),
                     Item(A_ZOOMOUT, _("Zoom &Out (CTRL+mousewheel)"), "CTRL+PGDN"),
                     Separator(),
                     Item(A_INCFONTSIZE, _("&Increase font size (CTRL+ALT+SHIFT+mousewheel)"),
                          "CTRL+."),
                     Item(A_DECFONTSIZE, _("&Decrease font size (CTRL+ALT+SHIFT+mousewheel)"),
                          "CTRL+,"),
                     Item(A_RESETFONTSIZE, _("&Reset font size"), "CTRL+-"),
                     Separator(),
                     Item(A_NEXTFILE, _("&Next tab"), "CTRL+TAB",
                          _("Go to the document in the next tab")),
                     Item(A_PREVFILE, _("Previous tab"), "CTRL+SHIFT+TAB",
                          _("Go to the document in the previous tab")),
                     Separator(),
                     Item(A_FULLSCREEN, _("Toggle &Fullscreen View"),
                          #ifdef __WXMAC__
                          "CTRL+F11"
                          #else
                          "F11"
                          #endif
                          ),
                     Check(A_SCALED, _("&Scaled Presentation View"),
                           #ifdef __WXMAC__
                           "CTRL+F12"
                           #else
                           "F12"
                           #endif
                           ),
                     Separator(),
                     Menu(_("Scroll Sheet"),
                          {
                              Item(A_AUP, _("Scroll Up (mousewheel)"), "PGUP"),
                              Item(A_AUP, _("Scroll Up (mousewheel)"), "ALT+UP"),
                              Item(A_ADOWN, _("Scroll Down (mousewheel)"), "PGDN"),
                              Item(A_ADOWN, _("Scroll Down (mousewheel)"), "ALT+DOWN"),
                              Item(A_ALEFT, _("Scroll Left"), "ALT+LEFT"),
                              Item(A_ARIGHT, _("Scroll Right"), "ALT+RIGHT"),
                          }),
                     Menu(_("Filter"),
                          {
                              Item(A_FILTEROFF, _("Turn filter &off"), "CTRL+SHIFT+F"),
                              Item(A_FILTERS, _("Show only cells in current search")),
                              Separator(),
                              Item(A_FILTERRANGE, _("Show last edits in specific date range")),
                              // xgettext:no-c-format
                              Item(A_FILTER5, _("Show 5% of last edits")),
                              // xgettext:no-c-format
                              Item(A_FILTER10, _("Show 10% of last edits")),
                              // xgettext:no-c-format
                              Item(A_FILTER20, _("Show 20% of last edits")),
                              // xgettext:no-c-format
                              Item(A_FILTER50, _("Show 50% of last edits")),
                              // xgettext:no-c-format
                              Item(A_FILTERM, _("Show 1% more than the last filter")),
                              // xgettext:no-c-format
                              Item(A_FILTERL, _("Show 1% less than the last filter")),
                              Separator(),
                              Item(A_FILTERBYCELLBG, _("Show cells with the same cell color")),
                              Item(A_FILTERBYSTYLE, _("Show cells with the same style")),
                              Item(A_FILTERBYTEXT, _("Show cells with the same text")),
                              Item(A_FILTERNOTE, _("Show cells with notes")),
                              Item(A_FILTERBYTAGS, _("Show cells with tags..."), "",
                                   _("Show the cells whose text is one of the checked tags")),
                              Separator(),
                              Item(A_FILTERMATCHNEXT, _("Go to next filter match"), "CTRL+F3"),
                              Separator(),
                              Toggle(A_FILTERSHOWROWS, sys->filtershowrows,
                                     _("Show entire row on match"),
                                     _("When a cell in a row matches the current filter, show the "
                                       "whole row "
                                       "normally instead of only the matching cell")),
                              Toggle(A_FILTERSHOWSUBGRIDS, sys->filtershowsubgrids,
                                     _("Show sub-grids on match"),
                                     _("When a cell matches the current filter, show everything in "
                                       "the grid inside it "
                                       "normally instead of filtering it too")),
                              Toggle(A_FILTERUNION, sys->filterunion,
                                     _("Keep previous filter matches"),
                                     _("Show the matches of a new filter in addition to those of "
                                       "the active filter")),
                          }),
                 }),
            Menu(_("&Options"),
                 {
                     Item(wxID_SELECT_FONT, _("Font..."), "",
                          _("Set the font the document text is displayed with")),
                     Item(A_SET_FIXED_FONT, _("Typewriter font..."), "",
                          _("Set the font the typewriter text is displayed with.")),
                     Item(A_CUSTKEY, _("Key bindings..."), "",
                          _("Change the key binding of a menu item")),
                     Item(A_SETLANG, _("Change language..."), "", _("Change interface language")),
                     Item(A_DEFAULTMAXCOLWIDTH, _("Default column width..."), "",
                          _("Set the default column width for a new grid")),
                     Separator(),
                     Item(A_COLORS, _("&Colors..."), "",
                          _("Set the colors of the cursor, hover shadow, search results, "
                            "operations and "
                            "the custom color of the color dropdowns")),
                     Item(A_COLCELL, _("&Set custom color from cell background"), "",
                          _("Set a custom color for the color dropdowns from the selected cell "
                            "background")),
                     Item(A_DEFBGCOL, _("Background color..."), "",
                          _("Set the color for the document background")),
                     Separator(),
                     Item(A_RESETPERSPECTIVE, _("Reset toolbar"), "",
                          _("Reset the toolbar appearance")),
                     Toggle(A_SHOWTBAR, sys->showtoolbar, _("Toolbar"),
                            _("Toggle whether toolbar is shown between menu bar and documents")),
                     Toggle(A_SHOWSBAR, sys->showstatusbar, _("Statusbar"),
                            _("Toggle whether statusbar is shown below the documents")),
                     Toggle(A_BOTTOMTABS, sys->bottomtabs, _("File Tabs on the bottom"),
                            _("Toggle whether file tabs are shown on top or on bottom of the "
                              "documents")),
                     Toggle(A_TOTRAY, sys->totray, _("Minimize to tray"),
                            _("Toogle whether window is minimized to system tray")),
                     Toggle(A_MINCLOSE, sys->minclose, _("Minimize on close"),
                            _("Toggle whether the window is minimized instead of closed")),
                     Toggle(A_SINGLETRAY, sys->singletray, _("Single click maximize from tray"),
                            _("Toggle whether only one click is required to maximize from system "
                              "tray")),
                     Toggle(A_STARTMINIMIZED, sys->startminimized, _("Start minimized"),
                            _("Start the application minimized")),
                     #if wxUSE_HOTKEY
                     Toggle(A_GLOBALKEY, sys->globalkey, _("Show and hide from any application"),
                            wxString::Format(
                                _("%s shows TreeSheets or minimizes it, wherever the focus is"),
                                sys->globalkeyname)),
                     #endif
                     Separator(),
                     Toggle(A_ZOOMSCR, sys->zoomscroll, _("Swap mousewheel scrolling and zooming")),
                     Toggle(A_THINSELC, sys->thinselc,
                            _("Navigate in between cells with cursor keys"),
                            _("Toggle whether the cursor keys are used for navigation in addition "
                              "to text editing")),
                     Toggle(A_HOVERZOOM, sys->hoverzoom, _("Hover zoom"),
                            _("Zoom on cells cursor hovers on")),
                     Toggle(A_HOVERSHADOW, sys->hovershadow, _("Hover shadow"),
                            _("Shade the cell the mouse pointer hovers over")),
                     Separator(),
                     Toggle(A_MAKEBAKS, sys->makebaks, _("Backup files"),
                            _("Create backup file before document is saved to file")),
                     Toggle(A_AUTOSAVE, sys->autosave, _("Autosave"),
                            _("Save open documents periodically to temporary files")),
                     Toggle(A_SAVEDISMISS, sys->savedismiss, _("Save on minimize and exit"),
                            _("Save changed documents when the window is minimized or TreeSheets "
                              "is closed")),
                     Toggle(A_FSWATCH, sys->fswatch, _("Autoreload documents"),
                            _("Reload when another computer has changed a file (if you have made "
                              "changes, asks)")),
                     Menu(_("Default image format"),
                          {
                              Radio(A_DEFAULTIMAGE_PNG,
                                    sys->defaultimageformat + A_DEFAULTIMAGE_PNG ==
                                        A_DEFAULTIMAGE_PNG,
                                    _("PNG")),
                              Radio(A_DEFAULTIMAGE_JPEG,
                                    sys->defaultimageformat + A_DEFAULTIMAGE_PNG ==
                                        A_DEFAULTIMAGE_JPEG,
                                    _("JPEG")),
                          },
                          _("Default format when image is pasted from clipboard or dropped")),
                     Toggle(A_FLATCOPY, sys->flatcopy, _("Copy without tiny cells and sub-grids"),
                            _("Leave out tiny and filtered cells and all sub-grids when "
                              "copying cells as text or HTML")),
                     Separator(),
                     Toggle(A_CENTERED, sys->centered, _("Render document centered"),
                            _("Toggle whether documents are rendered centered or left aligned")),
                     Toggle(A_SHRINKTEXT, sys->shrinktext, _("Shrink text in nested grids"),
                            _("Toggle whether text gets smaller the deeper a grid is nested")),
                     Toggle(A_FASTRENDER, sys->fastrender, _("Faster line rendering"),
                            _("Toggle whether lines are drawn solid (faster rendering) or dashed")),
                     Toggle(A_INNERBORDERCOLOR, sys->innerbordercolor,
                            _("Colorize inner grid border"),
                            _("Also colorize the inner grid border")),
                     Toggle(A_INVERTRENDER, sys->followdarkmode, _("Invert in dark mode"),
                            _("Invert the document in dark mode")),
                     Menu(_("&Roundness of grid borders"),
                          {
                              Radio(A_ROUND0, sys->roundness == 0, _("Radius &0")),
                              Radio(A_ROUND1, sys->roundness == 1, _("Radius &1")),
                              Radio(A_ROUND2, sys->roundness == 2, _("Radius &2")),
                              Radio(A_ROUND3, sys->roundness == 3, _("Radius &3")),
                              Radio(A_ROUND4, sys->roundness == 4, _("Radius &4")),
                              Radio(A_ROUND5, sys->roundness == 5, _("Radius &5")),
                              Radio(A_ROUND6, sys->roundness == 6, _("Radius &6")),
                          }),
                 }),
            #ifdef ENABLE_LOBSTER
            Menu(_("S&cript"), {}, "", A_SCRIPT),
            #endif
            Menu(_("&Program"),
                 {
                     Item(wxID_EXECUTE, _("&Run"), "CTRL+ALT+F5"),
                     Menu(_("&Mark as"),
                          {
                              Check(A_MARKDATA, _("&Data"), "CTRL+ALT+D"),
                              Check(A_MARKCODE, _("&Operation"), "CTRL+ALT+O"),
                              Check(A_MARKVARD, _("Variable &Assign"), "CTRL+ALT+A"),
                              Check(A_MARKVARU, _("Variable &Read"), "CTRL+ALT+R"),
                              Check(A_MARKVIEWH, _("&Horizontal View"), "CTRL+ALT+."),
                              Check(A_MARKVIEWV, _("&Vertical View"), "CTRL+ALT+,"),
                              Check(A_MARKFORMULA, _("&Formula")),
                          }),
                     Item(A_CLRVIEW, _("&Clear Views")),
                 }),
            Menu(
                #ifdef __WXMAC__
                wxApp::s_macHelpMenuTitleName,  // so merges with osx provided help
                #else
                _("&Help"),
                #endif
                {
                    Item(wxID_ABOUT, _("&About..."), "", _("Show About dialog")),
                    Item(A_CHECKUPDATES, _("Check for &Updates..."), "",
                         _("Check whether there is a newer release of TreeSheets")),
                    Separator(),
                    Item(wxID_HELP, _("Interactive &tutorial"), "F1",
                         _("Load an interactive tutorial in TreeSheets")),
                    Item(A_HELP_OP_REF, _("Operation reference"), "CTRL+ALT+F1",
                         _("Load an interactive program operation reference in TreeSheets")),
                    Item(
                        A_HELP_EXAMPLES, _("Open e&xample..."), "",
                        _("Choose one of the example documents that come with TreeSheets to open")),
                    Separator(),
                    Item(A_TUTORIALWEBPAGE, _("Tutorial &web page"), "",
                         _("Open the tutorial web page in browser")),
                    #ifdef ENABLE_LOBSTER
                    Item(A_SCRIPTREFERENCE, _("&Script reference"), "",
                         _("Open the Lobster script reference in browser")),
                    #endif
                }),
        };
    }

    // The menu of templates begins with these.
    static vector<Command> Templates() {
        return {
            Item(A_OPENTEMPLATE, _("&Open File as Template..."), "",
                 _("Create a new document from a copy of a TreeSheets file")),
            Item(A_ADDTEMPLATE, _("&Add Files as Templates..."), "",
                 _("Add TreeSheets files to this menu as templates")),
            Item(A_ADDCURTEMPLATE, _("Add &Current Document as Template"), "",
                 _("Add the file of the current document to this menu as a template")),
            Item(A_DETTEMPLATE, _("&Remove Template..."), "",
                 _("Remove a template from this menu")),
        };
    }

    #ifdef ENABLE_LOBSTER
    // The menu of scripts begins with these.
    static vector<Command> Scripts() {
        return {
            Item(A_RUNSCRIPT, _("&Run File..."), "",
                 _("Run a Lobster script without adding it to the menu")),
            Item(A_RUNSCRIPTCODE, _("Run &Code..."), "",
                 _("Paste or type Lobster code and run it")),
            Item(A_ADDSCRIPT, _("&Add to Menu..."), "CTRL+ALT+L",
                 _("Add Lobster scripts to the menu")),
            Item(A_DETSCRIPT, _("Re&move from Menu..."), "CTRL+SHIFT+ALT+L",
                 _("Remove script from list in the menu")),
            #ifdef TS_AGENT_SERVER
            Check(A_AGENTSERVER, _("A&gent Socket"), "",
                  _("Let AI agents run Lobster scripts on the open document through a "
                    "local socket")),
            #endif
        };
    }
            #endif
};
