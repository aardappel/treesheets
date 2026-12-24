struct System : Shared {
    TSFrame *frame {nullptr};
    wxString defaultlang {wxEmptyString};
    unique_ptr<wxConfigBase> cfg;
    wxArrayString scripts;
    wxArrayString templates;  // TreeSheets files that File > New from Template copies
    wxString lastopenfile;
    bool makebaks {true};
    bool totray {false};
    bool autosave {true};
    bool savedismiss {false};
    bool globalkey {false};
    #ifdef __WXMAC__
        wxString globalkeyname {"RAWCTRL+ALT+SHIFT+SPACE"};
    #else
        wxString globalkeyname {"CTRL+ALT+SHIFT+SPACE"};
    #endif
    bool zoomscroll {false};
    bool hoverzoom {false};
    bool hovershadow {false};
    bool minclose {false};
    bool singletray {false};
    bool bottomtabs {true};
    bool startminimized {false};
    bool centered {true};
    bool fswatch {true};
    int defaultimageformat {0};
    bool showtoolbar {true};
    bool showstatusbar {true};
    bool followdarkmode {false};
    bool filtershowrows {false};
    bool filtershowsubgrids {false};
    bool filterunion {false};
    int notesizex {300};
    int notesizey {255};
    std::set<wxString> watchedpaths;
    wxString unsaveddir;  // for the autosaves of documents without a filename
    // Held by the instance that uses a slot, see NewUnsavedName(). The operating system releases it
    // when the process ends, also by a crash.
    struct FileLock {
        #ifdef _WIN32
            HANDLE file {INVALID_HANDLE_VALUE};
            ~FileLock() {
                if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); }
            }
            // False if another process has it, but not if there can't be a lock.
            bool Lock(const wxString &name) {
                file = CreateFileW(name.wc_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
                return file != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION;
            }
        #else
            int file {-1};
            ~FileLock() {
                if (file >= 0) { close(file); }
            }
            // False if another process has it, but not if there can't be a lock.
            bool Lock(const wxString &name) {
                if (file >= 0) { close(file); }
                file = open(name.fn_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
                return file < 0 || flock(file, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK;
            }
        #endif
    } unsavedlock;
    long unsavedslot {-1};
    struct TimerStruct : wxTimer {
        void Notify() override {
            sys->SaveCheck();
            sys->cfg->Flush();
        }
    } every_second_timer;
    int customcolor {0};
    int hovershadowcolor {0};

    struct ColorSetting {
        const char *key;
        int System::*color;
        int def;
        wxString label;
    };
    // The colors of Options > Colors..., with their settings keys and defaults.
    static vector<ColorSetting> ColorSettings() {
        return {{"cursorcolor", &System::cursorcolor, 0x00FF00, _("Cursor")},
                {"hovershadowcolor", &System::hovershadowcolor, 0x808080, _("Hover shadow")},
                {"searchcolor", &System::searchcolor, 0x0000FF, _("Search results")},
                {"linkcolor", &System::linkcolor, 0xCC6600, _("Links")},
                {"operationcolor", &System::operationcolor, 0x8080FF, _("Operations")},
                {"varassigncolor", &System::varassigncolor, 0xFF8080, _("Variable assignments")},
                {"varreadcolor", &System::varreadcolor, 0xFFA0A0, _("Variable reads")},
                {"viewcolor", &System::viewcolor, 0x80FF80, _("Views")},
                {"customcolor", &System::customcolor, 0xFFFFFF, _("Custom dropdown color")}};
    }

    static wxString UserDataDir() {
        #ifdef __WXGTK__  // where wx has a directory in the home directory
            wxString dir;
            if (!wxGetEnv("XDG_DATA_HOME", &dir) || dir.empty()) {
                dir = wxGetHomeDir() + "/.local/share";
            }
            return dir + "/TreeSheets";
        #else
            return wxStandardPaths::Get().GetUserLocalDataDir();
        #endif
    }

    System(bool portable)
        : cfg(portable ? new wxFileConfig("", "", wxGetCwd() + "/TreeSheets.ini", "", 0)
                       : new wxFileConfig("TreeSheets")),
          unsaveddir(portable ? wxGetCwd() : UserDataDir()) {
        roundness = static_cast<int>(cfg->Read("roundness", roundness));
        autohtmlexport = static_cast<int>(cfg->Read("autohtmlexport", autohtmlexport));
        cfg->Read("autopdfexport", &autopdfexport, autopdfexport);
        defaultimageformat = static_cast<int>(cfg->Read("defaultimageformat", defaultimageformat));
        defaultfont = cfg->Read("defaultfont", defaultfont);
        defaultfixedfont = cfg->Read("defaultfixedfont", defaultfixedfont);
        defaultlang = cfg->Read("defaultlang", defaultlang);
        cfg->Read("defaultmaxcolwidth", &defaultmaxcolwidth, defaultmaxcolwidth);
        cfg->Read("makebaks", &makebaks, makebaks);
        cfg->Read("totray", &totray, totray);
        cfg->Read("zoomscroll", &zoomscroll, zoomscroll);
        cfg->Read("thinselc", &thinselc, thinselc);
        cfg->Read("hoverzoom", &hoverzoom, hoverzoom);
        cfg->Read("hovershadow", &hovershadow, hovershadow);
        cfg->Read("autosave", &autosave, autosave);
        cfg->Read("savedismiss", &savedismiss, savedismiss);
        cfg->Read("globalkey", &globalkey, globalkey);
        globalkeyname = cfg->Read("globalkeyname", globalkeyname);
        cfg->Read("fastrender", &fastrender, fastrender);
        cfg->Read("shrinktext", &shrinktext, shrinktext);
        cfg->Read("innerbordercolor", &innerbordercolor, innerbordercolor);
        cfg->Read("followdarkmode", &followdarkmode, followdarkmode);
        cfg->Read("minclose", &minclose, minclose);
        cfg->Read("singletray", &singletray, singletray);
        cfg->Read("bottomtabs", &bottomtabs, bottomtabs);
        cfg->Read("startminimized", &startminimized, startminimized);
        cfg->Read("centered", &centered, centered);
        cfg->Read("fswatch", &fswatch, fswatch);
        cfg->Read("casesensitivesearch", &casesensitivesearch, casesensitivesearch);
        cfg->Read("restrictview", &restrictview, restrictview);
        cfg->Read("flatcopy", &flatcopy, flatcopy);
        cfg->Read("filtershowrows", &filtershowrows, filtershowrows);
        cfg->Read("filtershowsubgrids", &filtershowsubgrids, filtershowsubgrids);
        cfg->Read("filterunion", &filterunion, filterunion);
        cfg->Read("defaultfontsize", &g_deftextsize_default, g_deftextsize_default);
        g_deftextsize = g_deftextsize_default;
        for (const auto &cs : ColorSettings()) { cfg->Read(cs.key, &(this->*cs.color), cs.def); }
        cfg->Read("showtoolbar", &showtoolbar, showtoolbar);
        cfg->Read("showstatusbar", &showstatusbar, showstatusbar);
        cfg->Read("notesizex", &notesizex, notesizex);
        cfg->Read("notesizey", &notesizey, notesizey);
        cfg->Read("lastcellcolor", &lastcellcolor, lastcellcolor);
        cfg->Read("lasttextcolor", &lasttextcolor, lasttextcolor);
        cfg->Read("lastbordcolor", &lastbordcolor, lastbordcolor);
        #ifdef ENABLE_LOBSTER
            ReadList("script", scripts);
        #endif
        ReadList("template", templates);
    }

    void UpdateColors() {
        colormask = (followdarkmode && wxSystemSettings::GetAppearance().IsDark()) ? 0x00FFFFFF : 0;
        rubberbandcolor = LightColor(0x000000);
    }

    Document *NewTabDoc(bool append = false, int insert_at = -1) const {
        auto doc = make_unique<Document>();
        auto *canvas = frame->NewTab(std::move(doc), append, insert_at);
        return canvas->doc.get();
    }

    void Init(const wxString &filename) {
        auto numfiles = static_cast<int>(cfg->Read("numopenfiles", static_cast<long>(0)));
        lastopenfile = cfg->Read("lastopenfile", "");
        int selection = -1;
        vector<int> loaded;  // per remembered file: its page index, or -1
        loop(i, numfiles) {
            wxString filename;
            cfg->Read(wxString::Format("lastopenfile_%d", i), &filename);
            loaded.push_back(LoadDB(filename).IsEmpty()
                                 ? static_cast<int>(frame->notebook->GetPageCount()) - 1
                                 : -1);
            if (filename == lastopenfile) { selection = loaded.back(); }
        }
        // Restore the tab groups as saved by RememberOpenFiles().
        struct : wxAuiBookDeserializer {
            vector<int> loaded;
            wxString layout;
            vector<wxAuiTabLayoutInfo> LoadNotebookTabs(const wxString &) override {
                vector<wxAuiTabLayoutInfo> tabs;
                for (auto &group : wxSplit(layout, ';')) {
                    vector<int> v;
                    for (auto &n : wxSplit(group, ' ')) { v.push_back(wxAtoi(n)); }
                    if (v.size() < 7) { continue; }
                    auto page = [&](int file) {
                        return file >= 0 && file < ssize(loaded) ? loaded[file] : -1;
                    };
                    auto &tab = tabs.emplace_back();
                    tab.dock_direction = v[0];
                    tab.dock_layer = v[1];
                    tab.dock_row = v[2];
                    tab.dock_pos = v[3];
                    tab.dock_proportion = v[4];
                    tab.dock_size = v[5];
                    tab.active = max(page(v[6]), 0);
                    for (auto f = v.begin() + 7; f != v.end(); f++) {
                        if (auto p = page(*f); p >= 0) { tab.pages.push_back(p); }
                    }
                    if (tab.pages.empty() && tab.dock_direction != wxAUI_DOCK_CENTER) {
                        tabs.pop_back();
                    }
                }
                return tabs;
            }
        } deserializer;
        deserializer.loaded = std::move(loaded);
        deserializer.layout = cfg->Read("tablayout", "");
        frame->notebook->LoadLayout("notebook", deserializer);

        if (!filename.IsEmpty()) {
            Open(filename);
        } else if (selection >= 0) {
            frame->notebook->SetSelection(selection);
        }
        // LoadLayout() activates the saved tab without a page changed event.
        if (auto *canvas = frame->GetCurrentTab()) { frame->ActivateTab(canvas); }

        LoadUnsaved();

        if (frame->notebook->GetPageCount() == 0U) { LoadTutorial(); }

        if (frame->notebook->GetPageCount() == 0U) { InitDB(10); }

        every_second_timer.Start(1000);
    }

    wxString UnsavedLockName(long slot) const {
        return wxString::Format("%s/unsaved_%ld.lock", unsaveddir, slot);
    }

    // The slot of this instance, the first that no other one has, is part of the name.
    wxString NewUnsavedName() {
        static int count = 0;
        if (unsavedslot < 0) {
            wxFileName::Mkdir(unsaveddir, wxS_IRUSR | wxS_IWUSR | wxS_IXUSR, wxPATH_MKDIR_FULL);
            while (!unsavedlock.Lock(UnsavedLockName(++unsavedslot))) {}
        }
        wxString name;
        do {
            name = wxString::Format("%s/unsaved_%ld_%d.cts", unsaveddir, unsavedslot, ++count);
        } while (::wxFileExists(TmpName(name)));
        return name;
    }

    // Opens the documents without a filename that were autosaved by an instance that was ended
    // before they were saved or discarded.
    void LoadUnsaved() {
        wxArrayString files;
        if (wxDirExists(unsaveddir)) {
            wxDir::GetAllFiles(unsaveddir, &files, "unsaved_*.tmp", wxDIR_FILES);
        }
        for (auto &file : files) {
            auto name = NewUnsavedName();
            auto slot = wxAtol(wxFileName(file).GetName().AfterFirst('_'));
            FileLock lock;
            if (slot != unsavedslot && !lock.Lock(UnsavedLockName(slot))) { continue; }
            if (!::wxFileExists(file) || !::wxRenameFile(file, TmpName(name))) { continue; }
            if (!LoadDB(TmpName(name), false, -1, nullptr, true).IsEmpty()) { continue; }
            auto *doc = frame->GetCurrentTab()->doc.get();
            doc->unsavedname = name;
            doc->ModifiedWithoutUndo();
        }
    }

    // The tutorial in the language of the interface (such as pt_BR, or else pt), or else English.
    void LoadTutorial() {
        auto load = [&](const wxString &suffix) {
            return LoadDB(frame->app->GetDocPath("examples/tutorial" + suffix + ".cts")).IsEmpty();
        };
        if (defaultlang != "en") {
            auto *trans = wxTranslations::Get();
            auto language = trans != nullptr ? trans->GetBestTranslation("ts") : wxString("");
            if (language.Len() == 5 && load("-" + language)) { return; }
            language.Truncate(2);
            if (language.Len() == 2 && load("-" + language)) { return; }
        }
        load("");
    }

    void LoadOpRef() { LoadDB(frame->app->GetDocPath("examples/operation-reference.cts")); }

    unique_ptr<Cell> &InitDB(int sizex, int sizey = 0) const {
        auto *doc = NewTabDoc();
        doc->InitWith(Sheet::NewRoot(sizex, sizey != 0 ? sizey : sizex), "", nullptr, 1, 1);
        doc->UpdateLayout();
        doc->ScrollIfSelectionOutOfView();
        doc->canvas->Refresh();
        return doc->root;
    }


    // An encrypted file is decrypted with password if given, or else asks for it. As a template,
    // the file becomes a new document without a filename, also when it is open already.
    wxString LoadDB(const wxString &filename, bool fromreload = false, int insert_at = -1,
                    const wxString *password = nullptr, bool astemplate = false) {
        auto fn = filename;
        auto loadedfromtmp = false;

        if (!fromreload && !astemplate) {
            if (frame->GetTabByFileName(filename) != nullptr) {
                return wxEmptyString;  //"this file is already loaded";
            }

            if (::wxFileExists(TmpName(filename))) {
                if (::wxMessageBox(
                        _("A temporary autosave file exists, would you like to load it instead?"),
                        _("Autosave load"), wxYES_NO, frame) == wxYES) {
                    fn = TmpName(filename);
                    loadedfromtmp = true;
                }
            }
        }

        auto doc = make_unique<Document>();
        Sheet::Loaded loaded;
        auto start_loading_time = wxGetLocalTimeMillis();
        {  // limit destructors
            wxBusyCursor wait;
            unique_ptr<wxInputStream> ffisp;
            if (auto *file = ::wxFileExists(fn) ? nullptr : GetEmbeddedExample(fn)) {
                ffisp = make_unique<wxMemoryInputStream>(file->data, file->size);
            } else {
                ffisp = make_unique<wxFFileInputStream>(fn);
            }
            auto &ffis = *ffisp;
            if (!ffis.IsOk()) {
                for (int i = static_cast<int>(frame->filehistory.GetCount()) - 1; i >= 0; i--) {
                    if (frame->filehistory.GetHistoryFile(i) == filename) {
                        frame->filehistory.RemoveFileFromHistory(i);
                    }
                }
                return _("Cannot open file.");
            }
            auto askpassword = [&](bool again, wxString &password) {
                wxPasswordEntryDialog dlg(
                    frame,
                    wxString::Format(
                        again ? _("Wrong password (or the file is corrupted). Password for %s:")
                              : _("Password for %s:"),
                        filename),
                    _("Encrypted document"));
                if (dlg.ShowModal() != wxID_OK) { return false; }
                start_loading_time = wxGetLocalTimeMillis();
                password = dlg.GetValue();
                return true;
            };
            if (auto error = doc->Read(ffis, password, askpassword, loaded); !error.empty()) {
                return error;
            }
        }

        auto *d = frame->NewTab(std::move(doc), true, insert_at)->doc.get();
        if (loadedfromtmp) {
            d->undolistsizeatfullsave =
                -1;  // if not, user will lose tmp without warning when he closes
            d->modified = true;
        }
        d->InitCellSelect(loaded.selected, loaded.xs, loaded.ys);
        d->ChangeFileName(astemplate ? wxString() : filename, false);
        auto end_loading_time = wxGetLocalTimeMillis();
        frame->SetStatus(wxString::Format(
            _("Loaded %s (%d cells, %d characters) in %lld milliseconds."), filename,
            loaded.numcells, loaded.textbytes, end_loading_time - start_loading_time));
        if (loaded.zoomlevel == 0) {
            d->UpdateLayout();
            d->ScrollIfSelectionOutOfView();
            d->canvas->Refresh();
        } else {
            d->Zoom(loaded.zoomlevel, true);
        }
        if (loaded.imagesfailed) {
            wxMessageBox(_("PNG decode failed on some images in this document\nThey have been replaced by red squares."),
                         _("PNG decoder failure"), wxOK, frame);
        }

        if (!astemplate) { FileUsed(filename, d); }
        return wxEmptyString;
    }

    void FileUsed(const wxString &filename, Document *doc) {
        frame->filehistory.AddFileToHistory(filename);
        WatchFile(filename, doc);
    }

    void WatchFile(const wxString &filename, Document *doc) {
        if (!fswatch || !::wxFileExists(filename)) { return; }
        doc->lastmodificationtime = wxFileName(filename).GetModificationTime();
        const auto &directorypath =
            wxFileName(filename).GetPath(wxPATH_GET_VOLUME | wxPATH_GET_SEPARATOR);
        if (watchedpaths.insert(directorypath).second) {
            frame->watcher->Add(wxFileName(directorypath), wxFSW_EVENT_ALL);
        }
    }

    void UpdateFileSystemWatching() {
        if (fswatch) {
            loop(i, frame->notebook->GetPageCount()) {
                auto *doc = dynamic_cast<TSCanvas *>(frame->notebook->GetPage(i))->doc.get();
                WatchFile(doc->filename, doc);
            }
        } else {
            frame->watcher->RemoveAll();
            watchedpaths.clear();
        }
    }

    wxString Open(const wxString &filename, bool astemplate = false) {
        if (!filename.empty()) {
            auto msg = LoadDB(filename, false, -1, nullptr, astemplate);
            if (!msg.IsEmpty()) {
                wxMessageBox(msg, filename, wxOK, frame);
            } else if (!astemplate) {
                lastopenfile = filename;
            }
            return msg;
        }
        return _("Open file cancelled.");
    }

    void RememberOpenFiles() const {
        auto *nb = frame->notebook;
        cfg->Write("lastopenfile", frame->GetCurrentTab()->doc->filename);
        // The tab groups as "direction layer row position proportion size active file...;" for
        // each group, where active and the files are numbers of the remembered files.
        struct : wxAuiBookSerializer {
            vector<int> saved;  // per page: its number among the remembered files, or -1
            wxString layout;
            void BeforeSaveNotebook(const wxString &) override {}
            void SaveNotebookTabControl(const wxAuiTabLayoutInfo &tab) override {
                auto pages = tab.pages;  // empty means all pages in order
                if (pages.empty()) { loop(i, saved.size()) pages.push_back(i); }
                wxString files;
                auto activefile = -1;
                for (auto i : pages) {
                    if (saved[i] < 0) { continue; }
                    files << " " << saved[i];
                    if (i == tab.active) { activefile = saved[i]; }
                }
                if (files.IsEmpty() && tab.dock_direction != wxAUI_DOCK_CENTER) { return; }
                layout << wxString::Format("%d %d %d %d %d %d %d", tab.dock_direction,
                                           tab.dock_layer, tab.dock_row, tab.dock_pos,
                                           tab.dock_proportion, tab.dock_size, activefile)
                       << files << ";";
            }
        } serializer;
        serializer.saved.resize(nb->GetPageCount(), -1);
        auto namedfiles = 0;
        for (auto *tabctrl : nb->GetAllTabCtrls()) {
            for (auto i : nb->GetPagesInDisplayOrder(tabctrl)) {
                auto *canvas = dynamic_cast<TSCanvas *>(nb->GetPage(i));
                if (!canvas->doc->filename.IsEmpty()) {
                    cfg->Write(wxString::Format("lastopenfile_%d", namedfiles),
                               canvas->doc->filename);
                    serializer.saved[i] = namedfiles++;
                }
            }
        }
        nb->SaveLayout("notebook", serializer);

        cfg->Write("numopenfiles", namedfiles);
        cfg->Write("tablayout", serializer.layout);
        cfg->Flush();
    }

    // The files of a menu, e.g. the scripts as numscripts and script_0, script_1, ...
    void WriteList(const wxString &name, const wxArrayString &list) const {
        cfg->Write("num" + name + "s", list.GetCount());
        for (auto i = 0; i < list.GetCount(); ++i) {
            cfg->Write(wxString::Format("%s_%d", name, i), list[i]);
        }
    }

    void ReadList(const wxString &name, wxArrayString &list) const {
        auto num = 0;
        if (cfg->Read("num" + name + "s", &num)) {
            loop(i, num) {
                wxString filename {};
                cfg->Read(wxString::Format("%s_%d", name, i), &filename);
                if (!filename.IsEmpty()) { list.Add(filename); }
            }
        }
    }

    void SaveCheck() const {
        loop(i, frame->notebook->GetPageCount()) {
            dynamic_cast<TSCanvas *>(frame->notebook->GetPage(i))
                ->doc->AutoSave(!frame->IsActive(), i);
        }
    }

    void SaveModified() const {
        loop(i, frame->notebook->GetPageCount()) {
            auto &doc = dynamic_cast<TSCanvas *>(frame->notebook->GetPage(i))->doc;
            if (doc->modified && !doc->filename.empty()) { doc->SaveDB(nullptr, false, i); }
        }
    }

    void SaveAll() const {
        loop(i, frame->notebook->GetPageCount()) {
            frame->GetCurrentTab()->doc->Save(false);
            frame->CycleTabs(1);
        }
    }

    // How to import a file with this extension (and separator in its first line), or 0.
    static int ImportAction(const wxString &filename) {
        auto ext = wxFileName(filename).GetExt().Lower();
        if (ext == "csv") {
            wxFFileInputStream file(filename);
            auto line = wxTextInputStream(file).ReadLine();
            return line.Freq(';') > line.Freq(',') ? A_IMPTXTS : A_IMPTXTC;
        }
        return ext == "xml"    ? A_IMPXML
               : ext == "opml" ? A_IMPXMLA
               : ext == "txt"  ? A_IMPTXTI
               : ext == "tsv"  ? A_IMPTXTT
                               : 0;
    }

    wxString Import(const wxString &filename, int action) {
        if (!filename.empty()) {
            wxBusyCursor wait;
            switch (action) {
                case A_IMPXML:
                case A_IMPXMLA: {
                    wxXmlDocument doc;
                    if (!doc.Load(filename)) { goto problem; }
                    unique_ptr<Cell> &root = InitDB(1);
                    Cell *c = root->grid->cells[0].get();
                    FillXML(c, doc.GetRoot(), action == A_IMPXMLA, c->Depth());
                    if (!c->HasText() && c->grid) {
                        unique_ptr<Cell> child = std::move(root->grid->cells[0]);
                        root = std::move(child);
                        root->parent = nullptr;
                    }
                    break;
                }
                case A_IMPTXTI:
                case A_IMPTXTC:
                case A_IMPTXTS:
                case A_IMPTXTT: {
                    wxFFile file(filename);
                    if (!file.IsOpened()) { goto problem; }
                    wxString content;
                    if (!file.ReadAll(&content)) { goto problem; }
                    const auto &lines = wxStringTokenize(content, LINE_DELIMITERS);

                    if (!lines.empty()) {
                        switch (action) {
                            case A_IMPTXTI: {
                                FillRows(InitDB(1)->grid.get(), lines, CountCol(lines[0]), 0, 0);
                            }; break;
                            case A_IMPTXTC:
                                InitDB(1, static_cast<int>(lines.size()))
                                    ->grid->CSVImport(lines, L',');
                                break;
                            case A_IMPTXTS:
                                InitDB(1, static_cast<int>(lines.size()))
                                    ->grid->CSVImport(lines, L';');
                                break;
                            case A_IMPTXTT:
                                InitDB(1, static_cast<int>(lines.size()))
                                    ->grid->CSVImport(lines, L'\t');
                                break;
                        }
                    }
                    break;
                }
            }
            Document *doc = frame->GetCurrentTab()->doc.get();
            doc->modified = true;
            doc->UpdateFileName();
            doc->root->ResetChildren();
            doc->UpdateLayout();
            doc->SetSelect(Selection(doc->root->grid, 0, 0, 1, 1));
            doc->canvas->Refresh();
        }
        return wxEmptyString;
    problem:
        wxMessageBox(_("couldn't import file!"), filename, wxOK, frame);
        return _("File load error.");
    }

    // <run> elements inside a TreeSheets <cell> are styled text, not sub-cells.
    static bool IsRunNode(wxXmlNode *node, wxXmlNode *child) {
        return node->GetName() == "cell" && child->GetType() == wxXML_ELEMENT_NODE &&
               child->GetName() == "run";
    }

    static int GetXMLNodes(wxXmlNode *node, vector<wxXmlNode *> &nodes,
                           vector<wxXmlAttribute *> *const attributes = nullptr,
                           bool attributestoo = false) {
        for (auto *child = node->GetChildren(); child != nullptr; child = child->GetNext()) {
            if (child->GetType() == wxXML_ELEMENT_NODE && !IsRunNode(node, child)) {
                nodes.push_back(child);
            }
        }
        if (attributestoo && attributes != nullptr) {
            for (auto *attribute = node->GetAttributes(); attribute != nullptr;
                 attribute = attribute->GetNext()) {
                attributes->push_back(attribute);
            }
        }
        return nodes.size() + (attributes != nullptr ? attributes->size() : 0);
    }

    static uint ParseColorAttribute(wxXmlNode *node, const wxString &name, uint def) {
        unsigned long color = 0;
        return node->GetAttribute(name, wxEmptyString).ToULong(&color, 0) ? static_cast<uint>(color)
                                                                         : def;
    }

    // Text with <run> elements keeps whitespace positions, since they matter at run boundaries.
    static void FillXMLRichText(Text &text, wxXmlNode *node) {
        vector<wxXmlNode *> parts;
        for (auto *child = node->GetChildren(); child != nullptr; child = child->GetNext()) {
            auto type = child->GetType();
            if (type == wxXML_TEXT_NODE || type == wxXML_CDATA_SECTION_NODE ||
                IsRunNode(node, child)) {
                parts.push_back(child);
            } else if (type == wxXML_ELEMENT_NODE) {
                break;  // what follows are sub-cells, and the indentation in front of them
            }
        }
        loopv(i, parts) {
            auto *part = parts[i];
            if (part->GetType() == wxXML_ELEMENT_NODE) {
                auto content = part->GetNodeContent();
                if (content.IsEmpty()) { continue; }
                TextRun r;
                r.start = static_cast<int>(text.t.Len());
                r.len = static_cast<int>(content.Len());
                r.stylebits = wxAtoi(part->GetAttribute("stylebits", "0"));
                r.hascolor = part->HasAttribute("colorfg");
                r.color = ParseColorAttribute(part, "colorfg", 0) & 0xFFFFFF;
                text.t.Append(content);
                text.runs.v.push_back(r);
            } else {
                auto content = part->GetContent();
                // Whatever text follows the last run is padded by the exporter.
                if (i + 1 == parts.size()) { content.Trim(); }
                text.t.Append(content);
            }
        }
    }

    // depth is at least that of c, and also counts the elements that only nest in c.
    void FillXML(Cell *c, wxXmlNode *node, bool attributestoo, int depth) {
        auto hasruns = false;
        if (node->GetName() == "cell") {
            for (auto *child = node->GetChildren(); child != nullptr; child = child->GetNext()) {
                if (IsRunNode(node, child)) { hasruns = true; }
            }
        }
        if (hasruns) {
            FillXMLRichText(c->text, node);
        } else {
            const auto &words = wxStringTokenize(node->GetType() == wxXML_ELEMENT_NODE
                                                     ? node->GetNodeContent()
                                                     : node->GetContent());
            loop(i, words.GetCount()) {
                if (!c->text.t.IsEmpty()) { c->text.t.Append(L' '); }
                c->text.t.Append(words[i]);
            }
        }
        Text::FilterControls(c->text.t);

        if (node->GetName() == "cell") {
            c->text.relsize = -wxAtoi(node->GetAttribute("relsize", "0"));
            c->text.stylebits = wxAtoi(node->GetAttribute("stylebits", "0"));
            c->cellcolor = ParseColorAttribute(node, "colorbg", g_cellcolor_default);
            c->textcolor = ParseColorAttribute(node, "colorfg", g_textcolor_default);
            c->celltype = wxAtoi(node->GetAttribute("type", "0"));
            c->note = node->GetAttribute("note");
            c->SyncFormula();
            auto align = wxAtoi(node->GetAttribute("align", "0"));
            c->textalign =
                align >= TEXTALIGN_AUTO && align <= TEXTALIGN_RIGHT ? align : TEXTALIGN_AUTO;
            auto valign = wxAtoi(node->GetAttribute("valign", "0"));
            c->vertalign =
                valign >= VERTALIGN_AUTO && valign <= VERTALIGN_BOTTOM ? valign : VERTALIGN_AUTO;
        }
        c->text.runs.Normalize(c->text.stylebits);

        vector<wxXmlNode *> nodes;
        vector<wxXmlAttribute *> attributes;
        auto numrows = GetXMLNodes(node, nodes, &attributes, attributestoo);
        if (numrows == 0 || depth >= g_max_depth) { return; }

        if (nodes.size() == 1 && (c->text.t.IsEmpty() || nodes[0]->IsWhitespaceOnly()) &&
            nodes[0]->GetName() != "row") {
            FillXML(c, nodes[0], attributestoo, depth + 1);
        } else {
            auto allrow = node->GetName() == "grid";
            for (auto *node : nodes) {
                if (node->GetName() != "row") {
                    allrow = false;
                    break;
                }
            }
            if (allrow) {
                int desiredxs = 0;
                loopv(i, nodes) {
                    vector<wxXmlNode *> ins;
                    auto xs = GetXMLNodes(nodes[i], ins);
                    if (i == 0) {
                        desiredxs = xs != 0 ? xs : 1;
                        c->AddGrid(desiredxs, nodes.size());
                        SetGridSettingsFromXML(c, node);
                    }
                    loop(j, desiredxs) if (ins.size() > j) {
                        FillXML(c->grid->C(j, i).get(), ins[j], attributestoo, depth + 1);
                    }
                }
            } else {
                c->AddGrid(1, numrows);
                SetGridSettingsFromXML(c, node);
                loopv(i, attributes) c->grid->C(0, i)->text.SetText(attributes[i]->GetValue());
                loopv(i, nodes)
                    FillXML(c->grid->C(0, i + attributes.size()).get(), nodes[i], attributestoo,
                            depth + 1);
            }
        }
    }

    static void SetGridSettingsFromXML(Cell *c, wxXmlNode *node) {
        c->grid->folded = wxAtoi(node->GetAttribute("folded", "0")) != 0;
        c->grid->bordercolor = ParseColorAttribute(node, "bordercolor", g_bordercolor_default);
        c->grid->user_grid_outer_spacing = std::clamp(
            wxAtoi(node->GetAttribute("outerspacing", wxString() << g_usergridouterspacing_default)),
            0, g_max_grid_outer_spacing);
        auto style = wxAtoi(node->GetAttribute("drawstyle", "0"));
        c->SetGridTextLayout(style >= DS_GRID && style <= DS_BLOBLINE ? style : DS_GRID,
                             wxAtoi(node->GetAttribute("vertical", "1")) != 0, false, true);
        const auto &widths = wxStringTokenize(node->GetAttribute("colwidths"));
        loop(x, min(c->grid->xs, static_cast<int>(widths.size()))) {
            c->grid->colwidths[x] = std::max(wxAtoi(widths[x]), g_min_colwidth);
        }
    }

    // Waits for the background exports of all documents, see Document::ExportHTMLInBackground().
    void FinishHTMLExports() {
        loop(i, frame->notebook->GetPageCount()) {
            dynamic_cast<TSCanvas *>(frame->notebook->GetPage(i))->doc->FinishHTMLExport();
        }
    }

    // Cells refer to images with a raw pointer, so everything that can own cells has to be
    // counted here before anything is erased: the open documents, the clones held by their undo
    // and redo lists, and the cell clipboard. lastimage is counted in as well so that inserting
    // the last image still works after the document it came from was closed.
    void PurgeUnusedImages() {
        // A background export may still read the images of its copy.
        FinishHTMLExports();
        loopv(i, imagelist) imagelist[i]->trefc = 0;
        loop(i, frame->notebook->GetPageCount()) {
            auto *doc = dynamic_cast<TSCanvas *>(frame->notebook->GetPage(i))->doc.get();
            if (doc->root) { doc->root->ImageRefCount(); }
            for (auto &undoitem : doc->undolist) { undoitem->clone->ImageRefCount(); }
            for (auto &redoitem : doc->redolist) { redoitem->clone->ImageRefCount(); }
        }
        if (cellclipboard) { cellclipboard->ImageRefCount(); }
        if (lastimage != nullptr) { lastimage->trefc++; }
        std::erase_if(imagelist, [](const unique_ptr<Image> &image) { return image->trefc == 0; });
    }

    // The bitmaps of the images shown since the last ClearUnusedBitmaps(), made when first shown.
    // Keyed by what makes an image (see AddImageToList()), so that one that is gone can't leave
    // its bitmap to another.
    struct ImageBitmap {
        wxBitmap bm;
        int pixelwidth {0};
        bool displayed {false};
    };
    std::map<tuple<uint64_t, char, double>, ImageBitmap> imagebitmaps;

    wxBitmap &Display(Image &image) {
        auto &ib = imagebitmaps[{image.hash, image.type, image.display_scale}];
        if (!ib.bm.IsOk()) {
            auto bm = ConvertBufferToWxBitmap(image.data, imagetypes.at(image.type));
            ib.pixelwidth = bm.GetWidth();
#ifndef __WXMSW__
            ib.bm = bm;
            ib.bm.SetScaleFactor(image.display_scale);
#else
            ScaleBitmap(bm, frame->FromDIP(1.0) / image.display_scale, ib.bm);
#endif
        }
        image.pixel_width = ib.pixelwidth;
        ib.displayed = true;
        return ib.bm;
    }

    void ClearUnusedBitmaps() {
        std::erase_if(imagebitmaps, [](const auto &kv) { return !kv.second.displayed; });
        for (auto &[key, ib] : imagebitmaps) { ib.displayed = false; }
    }

    static void ImageSize(wxBitmap *bm, int &xs, int &ys) {
        if (bm == nullptr) { return; }
        xs = bm->GetLogicalWidth();  // returns GetWidth on wxMSW
        ys = bm->GetLogicalHeight();
    }

    static void ImageDraw(wxBitmap *bm, wxDC &dc, int x, int y, const Image *image = nullptr) {
        dc.DrawBitmap(*bm, x, y);
    }

    #ifdef ENABLE_WXPDFDOC
        // wxPdfDC ignores wxBitmap::GetScaleFactor() and sizes images by their pixel size, but
        // it honors the DC's user scale, so shrink the user scale instead of the pixels.
        static void DrawBitmapPdf(wxPdfDC &dc, const wxBitmap &bm, int x, int y, double f) {
            double sx, sy;
            dc.GetUserScale(&sx, &sy);
            dc.SetUserScale(sx / f, sy / f);
            dc.DrawBitmap(bm, wxRound(x * f), wxRound(y * f));
            dc.SetUserScale(sx, sy);
        }

        #ifndef __WXMSW__
            static void ImageDraw(wxBitmap *bm, wxPdfDC &dc, int x, int y,
                                  const Image *image = nullptr) {
                DrawBitmapPdf(dc, *bm, x, y, bm->GetScaleFactor());
            }
        #else
            static void ImageDraw(wxBitmap *bm, wxPdfDC &dc, int x, int y,
                                  const Image *image = nullptr) {
                // Image::Display() pre-scales the bitmap on wxMSW, so decode the original
                // pixels again to avoid blurry images in the PDF.
                if (image != nullptr) {
                    auto original =
                        ConvertBufferToWxBitmap(image->data, imagetypes.at(image->type));
                    if (original.IsOk()) {
                        const double f = static_cast<double>(original.GetWidth()) /
                                         std::max(1, bm->GetWidth());
                        DrawBitmapPdf(dc, original, x, y, f);
                        return;
                    }
                }
                dc.DrawBitmap(*bm, x, y);
            }
        #endif
    #endif
};
