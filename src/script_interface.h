namespace script {

using icoord = std::pair<int, int>;
using ibox = std::pair<icoord, icoord>;

// The largest grid (in cells) a script may create in one go. Don't allow crazy sizes.
inline constexpr int64_t max_new_grid_cells = 256 * 256;

struct ScriptInterface {
    virtual bool LoadDocument(const char *filename, const char *password) = 0;
    virtual void NewDocument(int cols, int rows) = 0;
    virtual bool SaveDocument(bool saveas) = 0;
    virtual bool SaveDocumentAs(const char *filename) = 0;
    virtual bool SetPassword(const char *password) = 0;
    virtual void SetAutoExport(int html, bool pdf) = 0;
    virtual std::pair<int, bool> GetAutoExport() = 0;
    virtual void GoToRoot() = 0;
    virtual void GoToView() = 0;
    // Same as View > Zoom In (levels > 0) / Zoom Out (levels < 0), on the selection, by levels
    // from the current view, or from the root (fromroot).
    virtual bool Zoom(int levels, bool fromroot) = 0;
    virtual bool HasSelection() = 0;
    // The selection is i = 0, those added to it with ctrl+click follow.
    virtual int NumSelections() = 0;
    virtual void GoToSelection(int i) = 0;
    virtual bool HasParent() = 0;
    virtual void GoToParent() = 0;
    virtual int NumChildren() = 0;
    virtual icoord NumColumnsRows() = 0;
    virtual ibox SelectionBox(int i) = 0;
    virtual void GoToChild(int n) = 0;
    virtual void GoToColumnRow(int x, int y) = 0;
    virtual void SelectCurrent() = 0;
    virtual void SelectRange(int x, int y, int xs, int ys) = 0;
    virtual bool SortSelection(bool descending) = 0;
    // Same as Edit > Indent / Outdent (out). Returns why it isn't possible, or an empty string.
    virtual std::string IndentSelection(bool out) = 0;
    virtual std::string GetText() = 0;
    virtual std::string GetNote() = 0;
    // The formula of a formula cell, whose text is its result, or empty for other cells.
    virtual std::string GetFormula() = 0;
    // Makes the current cell a formula, or data if formula is empty.
    virtual void SetFormula(std::string_view formula) = 0;
    virtual void SetText(std::string_view t) = 0;
    virtual void SetNote(std::string_view t) = 0;
    virtual void CreateGrid(int x, int n) = 0;
    // The new cells take the style of the column/row before them, or with likenext of the one
    // after them.
    virtual void InsertColumn(int x, bool likenext) = 0;
    virtual void InsertRow(int y, bool likenext) = 0;
    // Sets the texts of row y of the grid of the current cell, from column 0 on, like SetText().
    virtual void SetRowText(int y, const std::vector<std::string_view> &texts) = 0;
    virtual void Delete(int x, int y, int xs, int ys) = 0;
    virtual void SetBackgroundColor(uint32_t col, bool recursive) = 0;
    virtual void SetTextColor(uint32_t col, bool recursive) = 0;
    virtual void SetTextFiltered(bool filtered) = 0;
    virtual bool IsTextFiltered() = 0;
    virtual void SetBorderColor(uint32_t col, bool recursive) = 0;
    virtual int GetRelativeSize() = 0;
    virtual void SetRelativeSize(int s) = 0;
    virtual void SetStyle(int s) = 0;
    virtual int GetStyle() = 0;
    // Style and text color of parts of the text (rich text). Positions are UTF-8 byte offsets
    // into GetText() that start a character.
    virtual void SetSpanStyle(int start, int size, int stylebits) = 0;
    virtual int GetSpanStyle(int pos) = 0;
    virtual void SetSpanTextColor(int start, int size, uint32_t col) = 0;
    virtual uint32_t GetSpanTextColor(int pos) = 0;
    // Links of parts of the text, likewise. An empty target unlinks.
    virtual void SetLink(int start, int size, std::string_view target, bool internal) = 0;
    virtual std::pair<std::string, bool> GetLink(int pos) = 0;
    virtual void SetTextAlignment(int align) = 0;
    virtual int GetTextAlignment() = 0;
    virtual void SetVerticalAlignment(int align) = 0;
    virtual int GetVerticalAlignment() = 0;
    virtual int GetRenderStyle() = 0;
    virtual bool IsVerticalLayout() = 0;
    virtual int GetColWidth() = 0;
    virtual void SetColWidth(int w) = 0;
    virtual void SetStatusMessage(std::string_view message) = 0;
    virtual void SetAgentResult(std::string_view result) = 0;
    virtual void CloseAgentSocket() = 0;
    virtual void SetWindowSize(int width, int height) = 0;
    virtual std::string GetFileNameFromUser(bool is_save) = 0;
    virtual std::string GetFileName() = 0;
    virtual std::vector<std::string> GetOpenFileNames() = 0;
    virtual int64_t GetLastEdit() = 0;
    virtual bool IsTag() = 0;
    virtual bool HasImage() = 0;
    virtual void SetImageDisplayScale(int scale) = 0;
    virtual void RemoveImage() = 0;
    virtual bool SetImage(std::string_view filename) = 0;
    virtual bool Undo() = 0;
    virtual bool Redo() = 0;
    virtual bool IsGrid() = 0;
    virtual int GetCellType() = 0;
    virtual bool IsFolded() = 0;
    virtual void SetFolded(bool folded) = 0;
    virtual uint32_t GetBackgroundColor() = 0;
    virtual uint32_t GetTextColor() = 0;
    virtual uint32_t GetBorderColor() = 0;
    virtual std::string GetVersion() = 0;
    virtual std::string GetExecutablePath() = 0;
    // Where TreeSheets finds relpath: next to the executable, or else in the installed data or
    // doc folder.
    virtual std::string GetDataPath(std::string_view relpath) = 0;
    virtual std::string GetDocPath(std::string_view relpath) = 0;
    // Searches the subtree of the current cell (including itself) for a cell whose text
    // exactly equals `text`, and makes it current if found.
    virtual bool FindExact(std::string_view text) = 0;
    // Deep-clones the current cell (and its subtree) into an in-process scripting clipboard.
    virtual void CopyCurrent() = 0;
    // Pastes the scripting clipboard (see CopyCurrent()) into the current cell. False if there
    // is nothing copied yet, or the current cell has no parent (is the root).
    virtual bool PasteIntoCurrent() = 0;
    // Exports the subtree of the current cell to text in one call. format: 0 = plain indented
    // text, 1 = csv, 2 = xml, 3 = json.
    virtual std::string GetSubtreeText(int format) = 0;
    // Same as the Program > Data/Operation/View/Variable menu items: an operation only if the
    // text is one, otherwise data.
    virtual void SetCellType(int type) = 0;
    // Evaluates the current cell the way Program > Run evaluates the whole document, filling in
    // the result views in its grid, and returns the result like GetSubtreeText() would.
    virtual std::string Evaluate(int format) = 0;
    // The values of the cells in the grid of the current cell whose whole text is a number,
    // in grid order. Other cells, and cells of sub-grids, are skipped.
    virtual std::vector<double> GridNumbers() = 0;
    // The child index (see GoToChild()) of each cell from the root down to the current cell.
    virtual std::vector<int> GetPath() = 0;
    // Makes the cell at path (see GetPath()) current. Returns the index of the first invalid
    // element of path, or -1 if it is valid; current is unchanged if it isn't.
    virtual int GoToPath(const std::vector<int> &path) = 0;
    // The paths of the cells in the subtree of the current cell (including itself) whose text
    // contains text, in document order.
    virtual std::vector<std::vector<int>> FindText(std::string_view text, bool ignorecase) = 0;
    // Saves the current cell as it is drawn in the current view as a PNG (or WebP) image. False
    // if it isn't drawn there or the file couldn't be written.
    virtual bool ExportImage(std::string_view filename) = 0;
    // The position and size of the current cell on the screen, or zeroes if it isn't drawn in
    // the current view.
    virtual ibox ScreenRect() = 0;
    virtual bool IsModified() = 0;
    virtual ~ScriptInterface() = default;
};

extern std::string InitLobster(ScriptInterface *_si, const char *exefilepath,
                               const char *auxfilepath, bool from_bundle, FileLoader sl);
extern std::string RunLobster(std::string_view filename, std::string_view code);
extern void TSDumpBuiltinDoc();

}  // namespace script
