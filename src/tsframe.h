// Text control for the toolbar: on Windows, menu accelerators (LEFT, HOME, BACK, CTRL+A, ...) are
// translated before the focused control sees the key. Opting out of message pre-processing for
// text editing keys lets the control handle them natively instead of emulating them in OnMenu.
struct TSTextCtrl : wxTextCtrl {
    using wxTextCtrl::wxTextCtrl;
    #ifdef __WXMSW__
        bool MSWShouldPreProcessMessage(WXMSG *msg) override {
            if (msg->message == WM_KEYDOWN) {
                switch (msg->wParam) {
                    case VK_LEFT:
                    case VK_RIGHT:
                    case VK_HOME:
                    case VK_END:
                    case VK_BACK:
                    case VK_DELETE: return false;
                    case 'A':
                        if (wxGetKeyState(WXK_CONTROL)) return false;
                        break;
                }
            }
            return wxTextCtrl::MSWShouldPreProcessMessage(msg);
        }
    #endif
};

// Suggests functions and names while typing into the formula bar. On Windows, GetCompletions()
// runs in a worker thread, so it only reads the names that the UI thread sets.
struct FormulaCompleter : wxTextCompleterSimple {
    std::mutex mutex;
    vector<wxString> names;

    void SetNames(vector<wxString> n) {
        std::lock_guard lock(mutex);
        names = std::move(n);
    }

    void GetCompletions(const wxString &prefix, wxArrayString &res) override {
        std::lock_guard lock(mutex);
        FormulaEvaluator::Completions(names, prefix, res);
    }
};

struct TSFrame : wxFrame {
    TSApp *app;
    #ifdef __WXMSW__
        // Whether Alt was used with the mouse since it was pressed, e.g. Alt+mousewheel to
        // change the width of a column (see TSCanvas::AltWithMouse()). Windows opens the menu
        // bar when Alt is released without another key in between, mouse buttons and the
        // mousewheel don't count, and then the menu bar takes the mousewheel (issue #268).
        bool altwithmouse {false};

        WXLRESULT MSWWindowProc(WXUINT message, WXWPARAM wparam, WXLPARAM lparam) override {
            // Opening the menu bar by releasing Alt: lparam is 0 when it's from the keyboard.
            if (message == WM_SYSCOMMAND && (wparam & 0xFFF0) == SC_KEYMENU && lparam == 0 &&
                altwithmouse) {
                altwithmouse = false;
                return 0;
            }
            return wxFrame::MSWWindowProc(message, wparam, lparam);
        }
    #endif
    wxIcon icon;
    wxTaskBarIcon taskbaricon;
    wxMenu *editmenupopup;
    wxMenu *templatemenu {nullptr};
    #ifdef ENABLE_LOBSTER
        wxMenu *scriptmenu {nullptr};
        wxString scriptcode;  // The last code of Script > Run Code, and the file it is from.
        wxString scriptfile;
    #endif
    wxFileHistory filehistory;
    wxFileSystemWatcher *watcher {nullptr};
    wxAuiNotebook *notebook {nullptr};
    wxAuiManager aui {this};
    wxBitmapBundle foldsvg;
    map<pair<int, int>, wxBitmap> foldicons;  // rendered from foldsvg, see GetFoldIcon()
    bool fromclosebox {true};
    bool globalkeyregistered {false};
    bool watcherwaitingforuser {false};
    TSTextCtrl *filter {nullptr};
    TSTextCtrl *replaces {nullptr};
    TSTextCtrl *formulabar {nullptr};
    FormulaCompleter *formulacompleter {nullptr};  // owned by formulabar
    static constexpr auto releasesurl = L"https://github.com/aardappel/treesheets/releases";
    #if wxUSE_WEBREQUEST
        wxWebRequest updaterequest;  // see CheckForUpdates()
    #endif
    #ifdef __WXMAC__
        bool formulabarskip {false};  // the text changes by deleting or moving in the list
        bool formulabarcompleting {false};
    #endif
    ColorDropdown *cellcolordropdown {nullptr};
    ColorDropdown *textcolordropdown {nullptr};
    ColorDropdown *bordercolordropdown {nullptr};
    ImageDropdown *imagedropdown {nullptr};

    struct ToolbarIcon {
        wxAuiToolBar *toolbar;
        int action;
        wxString icon;
    };
    std::vector<ToolbarIcon> toolbaricons;
    std::set<wxString> menustrings;  // The names of the items that can have a key.

    TSFrame(TSApp *_app)
        : wxFrame((wxFrame *)nullptr, wxID_ANY, "TreeSheets", wxDefaultPosition, wxDefaultSize,
                  wxDEFAULT_FRAME_STYLE),
          app(_app) {
        sys->frame = this;
        sys->dipscale = DIPScale();

        class MyLog : public wxLog {
            void DoLogText(const wxString &message) override {
                #ifdef WIN32
                OutputDebugString(message.c_str());
                OutputDebugString(L"\n");
                #else
                fputws(message.c_str(), stderr);
                fputws(L"\n", stderr);
                #endif
            }
        };

        wxLog::SetActiveTarget(new MyLog());

        wxLogMessage("%s", wxVERSION_STRING);

        aui.SetManagedWindow(this);

        wxInitAllImageHandlers();

        wxIconBundle icons;
        wxIcon iconbig;
        icon.CopyFromBitmap(LoadEmbeddedBitmap("icon16.png"));
        iconbig.CopyFromBitmap(LoadEmbeddedBitmap("icon32.png"));
        icons.AddIcon(icon);
        icons.AddIcon(iconbig);
        SetIcons(icons);

        foldsvg = LoadEmbeddedSVG("render/fold.svg", wxSize(16, 16));

        UpdateTaskBarIconEvents();

        auto *menubar = new wxMenuBar();
        for (const auto &menu : Command::MenuBar()) {
            // The menu for the right mouse button needs items of its own.
            if (menu.id == wxID_EDIT) { editmenupopup = MakeMenu(menu); }
            menubar->Append(MakeMenu(menu), menu.label);
        }
        #ifdef __WXMAC__
        // these don't seem to work anymore in the newer wxWidgets, handled in the menu event
        // handler below instead
        wxApp::s_macAboutMenuItemId = wxID_ABOUT;
        wxApp::s_macExitMenuItemId = wxID_EXIT;
        wxApp::s_macPreferencesMenuItemId =
            wxID_SELECT_FONT;  // we have no prefs, so for now just select the font
        #endif
        SetMenuBar(menubar);
        UpdateAcceleratorTable();

        RefreshToolBar();

        auto *sb = CreateStatusBar(6);
        SetStatusBarPane(0);
        SetDPIAwareStatusWidths();
        sb->Show(sys->showstatusbar);

        notebook =
            new wxAuiNotebook(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                              wxAUI_NB_TAB_MOVE | wxAUI_NB_TAB_SPLIT | wxAUI_NB_SCROLL_BUTTONS |
                                  wxAUI_NB_WINDOWLIST_BUTTON | wxAUI_NB_CLOSE_ON_ALL_TABS |
                                  GetTabPosition());
        #ifdef __WXGTK3__
            SkipHiddenPaints<wxAuiNotebook>(this);
            SkipHiddenPaints<TSCanvas>(notebook);
        #endif

        // Where the window was, on the display that showed its middle, made to fit that display.
        // If that display is gone (or nothing was saved), a default place on the primary one.
        auto rect = wxDisplay().GetClientArea().Deflate(64);
        wxRect saved;
        if (sys->cfg->Read("posx", &saved.x) && sys->cfg->Read("posy", &saved.y) &&
            sys->cfg->Read("resx", &saved.width) && sys->cfg->Read("resy", &saved.height)) {
            auto display = wxDisplay::GetFromPoint(saved.GetPosition() + saved.GetSize() / 2);
            if (display != wxNOT_FOUND) {
                auto area = wxDisplay(display).GetClientArea();
                rect.width = std::min(saved.width, area.width);
                rect.height = std::min(saved.height, area.height);
                rect.x = std::clamp(saved.x, area.x, area.x + area.width - rect.width);
                rect.y = std::clamp(saved.y, area.y, area.y + area.height - rect.height);
            }
        }
        SetSize(rect);

        bool ismax = false;
        sys->cfg->Read("maximized", &ismax, true);

        aui.AddPane(
            notebook,
            wxAuiPaneInfo().Name("notebook").Caption("Notebook").CenterPane().PaneBorder(false));
        auto perspective = sys->cfg->Read("perspective", "");
        aui.LoadPerspective(perspective);
        // LoadPerspective() hides every pane the saved layout doesn't mention, so toolbars
        // added in a later version would never show up. Show those, right after the toolbar
        // created before them.
        if (!perspective.IsEmpty()) {
            wxAuiPaneInfo *prev = nullptr;
            for (const auto &name : GetToolbarPaneNames()) {
                auto &pane = aui.GetPane(name);
                if (!perspective.Contains("name=" + name + ";")) {
                    pane.Show();
                    if (prev != nullptr) {
                        auto &panes = aui.GetAllPanes();
                        for (size_t i = 0; i < panes.GetCount(); i++) {
                            auto &p = panes.Item(i);
                            if (p.IsToolbar() && p.dock_direction == prev->dock_direction &&
                                p.dock_row == prev->dock_row && p.dock_pos > prev->dock_pos) {
                                p.dock_pos++;
                            }
                        }
                        pane.Direction(prev->dock_direction)
                            .Row(prev->dock_row)
                            .Position(prev->dock_pos + 1);
                    }
                }
                prev = &pane;
            }
            // It also has the sizes of the toolbars, which are too small for toolbars that got
            // buttons in a later version, so these would be cut off.
            for (const auto &name : GetToolbarPaneNames()) {
                auto &pane = aui.GetPane(name);
                if (pane.window != nullptr) { pane.BestSize(pane.window->GetBestSize()); }
            }
        }
        aui.Update();

        Show(!IsIconized());

        // needs to be after Show() to avoid scrollbars rendered in the wrong place?
        if (ismax && !IsIconized()) { Maximize(true); }

        // No size event necessarily follows, so fit the loaded toolbar layout to the window now.
        ReflowToolbars();

        if (sys->startminimized) {
            #ifdef __WXGTK__
                CallAfter([this]() { Iconize(true); });
            #else
                Iconize(true);
            #endif
        }

        Bind(wxEVT_DPI_CHANGED, &TSFrame::OnDPIChanged, this);
        Bind(wxEVT_MENU, &TSFrame::OnMenu, this, wxID_ANY);
        #ifdef __WXMAC__
            BypassMacMenuForFunctionKeys(
                [] { return dynamic_cast<TSCanvas *>(wxWindow::FindFocus()) != nullptr; });
        #endif
        for (int id : std::initializer_list<int> {
                 wxID_BOLD, wxID_ITALIC, A_TT, wxID_UNDERLINE, wxID_STRIKETHROUGH, A_ALIGNAUTO,
                 A_ALIGNLEFT, A_ALIGNCENTER, A_ALIGNRIGHT, A_VALIGNAUTO, A_ALIGNTOP, A_ALIGNMIDDLE,
                 A_ALIGNBOTTOM, A_BORD0, A_BORD1, A_BORD2, A_BORD3, A_BORD4, A_BORD5, A_EDITNOTE,
                 A_HYPERLINK, A_MARKDATA, A_MARKCODE, A_MARKVARD, A_MARKVARU, A_MARKVIEWH,
                 A_MARKVIEWV, A_MARKFORMULA}) {
            Bind(wxEVT_UPDATE_UI, &TSFrame::OnUpdateChecked, this, id);
        }
        Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent &ue) {
            auto *canvas = GetCurrentTab();
            ue.Check(canvas != nullptr && canvas->doc->scaledviewingmode);
        }, A_SCALED);
        #if wxUSE_WEBREQUEST
            Bind(wxEVT_WEBREQUEST_STATE, &TSFrame::OnUpdateCheck, this, A_CHECKUPDATES);
        #endif
        Bind(wxEVT_CHAR_HOOK, &TSFrame::OnCharHook, this, A_SEARCH);
        Bind(wxEVT_CHAR_HOOK, &TSFrame::OnCharHook, this, A_REPLACE);
        Bind(wxEVT_CHAR_HOOK, &TSFrame::OnCharHook, this, A_FORMULABAR);
        #ifdef __WXMSW__
            // Wherever the focus is. Holding Alt repeats it, also while using it with the mouse.
            Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent &ke) {
                if (ke.GetKeyCode() == WXK_ALT && !ke.IsAutoRepeat()) { altwithmouse = false; }
                ke.Skip();
            });
        #endif
        Bind(wxEVT_TEXT, &TSFrame::OnSearch, this, A_SEARCH);
        Bind(wxEVT_CLOSE_WINDOW, &TSFrame::OnClosing, this);
        Bind(wxEVT_MAXIMIZE, &TSFrame::OnMaximize, this);
        Bind(wxEVT_ACTIVATE_APP, &TSFrame::OnActivate, this);
        Bind(wxEVT_COMBOBOX, &TSFrame::OnChangeColor, this, A_CELLCOLOR);
        Bind(wxEVT_COMBOBOX, &TSFrame::OnChangeColor, this, A_TEXTCOLOR);
        Bind(wxEVT_COMBOBOX, &TSFrame::OnChangeColor, this, A_BORDCOLOR);
        Bind(wxEVT_COMBOBOX, &TSFrame::OnDDImage, this, A_DDIMAGE);
        // Also give the keyboard back to the document when a dropdown closes without a choice.
        Bind(wxEVT_COMBOBOX_CLOSEUP, [this](wxCommandEvent &) { ReFocus(); });
        Bind(wxEVT_ICONIZE, &TSFrame::OnIconize, this);
        #if wxUSE_HOTKEY
            Bind(wxEVT_HOTKEY, [this](wxKeyEvent &) { ToggleShown(); });
            UpdateGlobalKey();
        #endif
        Bind(wxEVT_SIZE, &TSFrame::OnSize, this);
        Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &TSFrame::OnTabChange, this, wxID_ANY);
        Bind(wxEVT_MENU_OPEN, &TSFrame::OnMenuOpen, this);
        Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSE, &TSFrame::OnTabClose, this, wxID_ANY);
        Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSED, &TSFrame::OnTabClosed, this, wxID_ANY);
        Bind(wxEVT_SYS_COLOUR_CHANGED, &TSFrame::OnSysColourChanged, this);

        wxSafeYield();
    }

    long GetTabPosition() const { return sys->bottomtabs ? wxAUI_NB_BOTTOM : wxAUI_NB_TOP; }

    wxArrayString GetToolbarPaneNames() {
        wxArrayString toolbarNames;
        wxAuiPaneInfoArray &all_panes = aui.GetAllPanes();
        for (size_t i = 0; i < all_panes.GetCount(); ++i) {
            wxAuiPaneInfo &pane = all_panes.Item(i);
            if (pane.IsToolbar()) { toolbarNames.Add(pane.name); }
        }
        return toolbarNames;
    }

    void DestroyToolbarPane(const wxString &name) {
        wxAuiPaneInfo &pane = aui.GetPane(name);
        if (pane.IsOk()) {
            wxWindow *wnd = pane.window;
            aui.DetachPane(wnd);
            if (wnd != nullptr) { wnd->Destroy(); }
        }
    }

    wxBitmapBundle LoadToolbarIcon(const wxString &icon) const {
        auto suffix = wxSystemSettings::GetAppearance().IsDark() ? "_dark.svg" : ".svg";
        return LoadEmbeddedSVG("material/toolbar/" + icon + suffix, wxSize(24, 24));
    }

    void UpdateToolbarIcons() {
        for (const auto &icon : toolbaricons) {
            icon.toolbar->SetToolBitmap(icon.action, LoadToolbarIcon(icon.icon));
        }
        for (const auto &name : GetToolbarPaneNames()) {
            auto *wnd = aui.GetPane(name).window;
            if (wnd != nullptr) { wnd->Refresh(); }
        }
    }

    // wxAuiToolBar and wxAuiManager cache pixel sizes, so after a DPI change (e.g. moving the
    // window to a display with another scale factor) toolbars would keep stale, differing heights.
    void RefitToolbars() {
        UpdateToolbarIcons();
        for (const auto &name : GetToolbarPaneNames()) {
            auto &pane = aui.GetPane(name);
            if (pane.window == nullptr) { continue; }
            auto *tb = wxDynamicCast(pane.window, wxAuiToolBar);
            if (tb != nullptr) { tb->Realize(); }
            pane.window->InvalidateBestSize();
            // Not wxDefaultSize: only AddPane() measures that again, Update() would use it as is.
            pane.BestSize(pane.window->GetBestSize())
                .MinSize(wxDefaultSize)
                .FloatingSize(wxDefaultSize);
        }
        aui.Update();
        ReflowToolbars();
    }

    void RefreshToolBar() {
        for (const auto &name : GetToolbarPaneNames()) { DestroyToolbarPane(name); }
        toolbaricons.clear();
        auto AddToolbarIcon = [&](wxAuiToolBar *tb, const wxChar *name, int action,
                                  const wxString &icon, wxItemKind kind = wxITEM_NORMAL) {
            toolbaricons.push_back({tb, action, icon});
            tb->AddTool(action, name, LoadToolbarIcon(icon), name, kind);
        };

        auto NewToolbar = [&]() {
            return new wxAuiToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                    wxAUI_TB_DEFAULT_STYLE | wxAUI_TB_PLAIN_BACKGROUND);
        };
        auto FinishToolbar = [&](wxAuiToolBar *tb, const char *name, const wxString &caption) {
            tb->Realize();
            aui.AddPane(tb, wxAuiPaneInfo()
                                .Name(name)
                                .Caption(caption)
                                .ToolbarPane()
                                .Top()
                                .Row(0)
                                .LeftDockable(false)
                                .RightDockable(false)
                                .Gripper(true));
        };
        auto AddToolbarLabel = [&](wxAuiToolBar *tb, const wxString &label) {
            tb->AddControl(new wxStaticText(tb, wxID_ANY, label));
        };

        auto *filetb = NewToolbar();
        AddToolbarIcon(filetb, _("New (CTRL+n)"), wxID_NEW, "filenew");
        AddToolbarIcon(filetb, _("Open (CTRL+o)"), wxID_OPEN, "fileopen");
        AddToolbarIcon(filetb, _("Save (CTRL+s)"), wxID_SAVE, "filesave");
        AddToolbarIcon(filetb, _("Save as..."), wxID_SAVEAS, "filesaveas");
        FinishToolbar(filetb, "filetb", _("File operations"));

        auto *edittb = NewToolbar();
        AddToolbarIcon(edittb, _("Undo (CTRL+z)"), wxID_UNDO, "undo");
        AddToolbarIcon(edittb, _("Copy (CTRL+c)"), wxID_COPY, "editcopy");
        AddToolbarIcon(edittb, _("Paste (CTRL+v)"), wxID_PASTE, "editpaste");
        AddToolbarIcon(edittb, _("Paste Style Only (CTRL+SHIFT+v)"), A_PASTESTYLE, "pastestyle");
        FinishToolbar(edittb, "edittb", _("Edit operations"));

        auto *zoomtb = NewToolbar();
        AddToolbarIcon(zoomtb, _("Zoom In (CTRL+mousewheel)"), A_ZOOMIN, "zoomin");
        AddToolbarIcon(zoomtb, _("Zoom Out (CTRL+mousewheel)"), A_ZOOMOUT, "zoomout");
        FinishToolbar(zoomtb, "zoomtb", _("Zoom operations"));

        auto *celltb = NewToolbar();
        AddToolbarIcon(celltb, _("New Grid (INS)"), A_ENTERGRID, "newgrid");
        AddToolbarIcon(celltb, _("Add Image"), A_IMAGE, "image");
        AddToolbarIcon(celltb, _("Run"), wxID_EXECUTE, "run");
        FinishToolbar(celltb, "celltb", _("Cell operations"));

        auto *findtb = NewToolbar();
        AddToolbarLabel(findtb, _("Search "));
        findtb->AddControl(filter = new TSTextCtrl(findtb, A_SEARCH, "", wxDefaultPosition,
                                                   FromDIP(wxSize(80, 22)), wxWANTS_CHARS));
        AddToolbarIcon(findtb, _("Clear search"), A_CLEARSEARCH, "cancel");
        AddToolbarIcon(findtb, _("Go to Next Search Result"), A_SEARCHNEXT, "search");
        FinishToolbar(findtb, "findtb", _("Find operations"));

        auto *repltb = NewToolbar();
        AddToolbarLabel(repltb, _("Replace "));
        repltb->AddControl(replaces = new TSTextCtrl(repltb, A_REPLACE, "", wxDefaultPosition,
                                                     FromDIP(wxSize(80, 22)), wxWANTS_CHARS));
        AddToolbarIcon(repltb, _("Clear replace"), A_CLEARREPLACE, "cancel");
        AddToolbarIcon(repltb, _("Replace in selection"), A_REPLACEONCE, "replace");
        AddToolbarIcon(repltb, _("Replace All"), A_REPLACEALL, "replaceall");
        FinishToolbar(repltb, "repltb", _("Replace operations"));

        for (auto *field : {filter, replaces}) {
            field->Bind(wxEVT_TEXT, [this](wxCommandEvent &ce) {
                ce.Skip();
                ReflowToolbars();
            });
        }

        auto *formulatb = NewToolbar();
        AddToolbarLabel(formulatb, _("Formula "));
        #if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
            // wxGTK turns wxTE_PROCESS_ENTER off while the suggestions are shown, but can lose
            // count of them, so that ENTER applies the formula rather than picking a suggestion.
            // GTK emits "activate" only for an ENTER that the suggestions don't take.
            formulatb->AddControl(formulabar = new TSTextCtrl(formulatb, A_FORMULABAR, "",
                                                              wxDefaultPosition,
                                                              FromDIP(wxSize(240, 22)),
                                                              wxWANTS_CHARS));
            g_signal_connect(formulabar->GetHandle(), "activate",
                             G_CALLBACK(+[](GtkEntry *, TSFrame *frame) {
                                 frame->OnFormulaBarEnter();
                             }),
                             this);
        #else
            formulatb->AddControl(formulabar = new TSTextCtrl(
                                      formulatb, A_FORMULABAR, "", wxDefaultPosition,
                                      FromDIP(wxSize(240, 22)), wxWANTS_CHARS | wxTE_PROCESS_ENTER));
            formulabar->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent &) { OnFormulaBarEnter(); });
        #endif
        formulabar->AutoComplete(formulacompleter = new FormulaCompleter);
        #ifdef __WXMAC__
            // wxOSX shows the suggestions only for Cocoa's complete: (ESCAPE, which leaves the
            // formula bar), so show them after each change, as on the other platforms, but not
            // after deleting or while moving in the list. complete: inserts the first one, also
            // a change, and only works after Cocoa is done with the key or the chosen one.
            // wxOSX drops suggestions that don't start with the text, also by case.
            formulabar->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent &ke) {
                auto k = ke.GetKeyCode();
                formulabarskip = k == WXK_BACK || k == WXK_DELETE || k == WXK_UP || k == WXK_DOWN;
                ke.Skip();
            });
            formulabar->Bind(wxEVT_TEXT, [this](wxCommandEvent &ce) {
                ce.Skip();
                if (std::exchange(formulabarskip, false) || formulabarcompleting) { return; }
                CallAfter([this] {
                    auto s = formulabar->GetValue();
                    wxArrayString res;
                    formulacompleter->GetCompletions(s, res);
                    if (res.empty()) { return; }
                    if (!res[0].StartsWith(s)) {
                        formulabar->ChangeValue(res[0].Left(s.Len()));
                        formulabar->SetInsertionPointEnd();
                    }
                    formulabarcompleting = true;
                    ShowMacCompletions(formulabar->GetHandle());
                    formulabarcompleting = false;
                });
            });
        #endif
        // Keys without CTRL or ALT, such as ENTER and the arrows, are for the formula bar and its
        // suggestions rather than the menu shortcuts. Others are as in any text control.
        formulabar->Bind(wxEVT_ACCELERATOR_KEY, [](wxAcceleratorKeyEvent &ae) {
            if (ae.CmdDown() || ae.AltDown()) { ae.Skip(); }
        });
        // The document doesn't change while typing in the formula bar, so its names don't either.
        formulabar->Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &fe) {
            auto *canvas = GetCurrentTab();
            auto *c = canvas != nullptr ? canvas->doc->selected.GetCell() : nullptr;
            formulacompleter->SetNames(c != nullptr ? FormulaEvaluator::Names(c)
                                                    : vector<wxString>());
            fe.Skip();
        });
        FinishToolbar(formulatb, "formulatb", _("Formula bar"));

        auto GetColorIndex = [&](int targetcolor, int defaultindex) {
            for (auto i = 1; i < celltextcolors.size(); ++i) {
                if (celltextcolors[i] == targetcolor) { return i; }
            }
            if (sys->customcolor == targetcolor) { return 0; }
            return defaultindex;
        };

        auto *cellcolortb = NewToolbar();
        AddToolbarLabel(cellcolortb, _("Cell "));
        cellcolortb->AddControl(cellcolordropdown = new ColorDropdown(
            cellcolortb, A_CELLCOLOR, GetColorIndex(sys->lastcellcolor, 1)));
        FinishToolbar(cellcolortb, "cellcolortb", _("Cell color operations"));

        auto *textcolortb = NewToolbar();
        AddToolbarLabel(textcolortb, _("Text "));
        textcolortb->AddControl(textcolordropdown = new ColorDropdown(
            textcolortb, A_TEXTCOLOR, GetColorIndex(sys->lasttextcolor, 2)));
        FinishToolbar(textcolortb, "textcolortb", _("Text color operations"));

        auto *bordercolortb = NewToolbar();
        AddToolbarLabel(bordercolortb, _("Border "));
        bordercolortb->AddControl(bordercolordropdown = new ColorDropdown(
            bordercolortb, A_BORDCOLOR, GetColorIndex(sys->lastbordcolor, 7)));
        FinishToolbar(bordercolortb, "bordercolortb", _("Border color operations"));

        auto *imagetb = NewToolbar();
        AddToolbarLabel(imagetb, _("Image "));
        imagetb->AddControl(imagedropdown = new ImageDropdown(imagetb, "nuvola/dropdown/"));
        FinishToolbar(imagetb, "imagetb", _("Image operations"));

        // Last, so that on narrow windows, where toolbars get cut off, it doesn't push the others
        // out. The pressed state of these follows the selected text, see OnUpdateChecked.
        auto *styletb = NewToolbar();
        AddToolbarIcon(styletb, _("Bold (CTRL+b)"), wxID_BOLD, "bold", wxITEM_CHECK);
        AddToolbarIcon(styletb, _("Italic (CTRL+i)"), wxID_ITALIC, "italic", wxITEM_CHECK);
        AddToolbarIcon(styletb, _("Underline (CTRL+u)"), wxID_UNDERLINE, "underline",
                       wxITEM_CHECK);
        AddToolbarIcon(styletb, _("Strikethrough (CTRL+t)"), wxID_STRIKETHROUGH, "strikethrough",
                       wxITEM_CHECK);
        AddToolbarIcon(styletb, _("Typewriter (CTRL+ALT+t)"), A_TT, "typewriter", wxITEM_CHECK);
        // Pressed when the selected text has a link, see OnUpdateChecked.
        AddToolbarIcon(styletb, _("Link (CTRL+K)"), A_HYPERLINK, "link", wxITEM_CHECK);
        FinishToolbar(styletb, "styletb", _("Text style operations"));

        auto *notetb = NewToolbar();
        // Pressed when the selected cell has a note, see OnUpdateChecked.
        AddToolbarIcon(notetb, _("Edit Note (CTRL+e)"), A_EDITNOTE, "note", wxITEM_CHECK);
        FinishToolbar(notetb, "notetb", _("Note operations"));

        // The pressed state of these follows the selected cells, see OnUpdateChecked.
        auto *aligntb = NewToolbar();
        AddToolbarIcon(aligntb, _("Align automatically (CTRL+SHIFT+d)"), A_ALIGNAUTO, "alignauto",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Align left (CTRL+SHIFT+l)"), A_ALIGNLEFT, "alignleft",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Center (CTRL+SHIFT+e)"), A_ALIGNCENTER, "aligncenter",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Align right (CTRL+SHIFT+r)"), A_ALIGNRIGHT, "alignright",
                       wxITEM_CHECK);
        aligntb->AddSeparator();
        AddToolbarIcon(aligntb, _("Align vertically automatically"), A_VALIGNAUTO, "valignauto",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Align top (CTRL+SHIFT+y)"), A_ALIGNTOP, "aligntop",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Align middle (CTRL+SHIFT+h)"), A_ALIGNMIDDLE, "alignmiddle",
                       wxITEM_CHECK);
        AddToolbarIcon(aligntb, _("Align bottom (CTRL+SHIFT+n)"), A_ALIGNBOTTOM, "alignbottom",
                       wxITEM_CHECK);
        FinishToolbar(aligntb, "aligntb", _("Text alignment operations"));

        auto *artprovider = aui.GetArtProvider();
        artprovider->SetMetric(wxAUI_DOCKART_PANE_BORDER_SIZE, 0);
    }

    using ToolbarLayout = std::map<wxString, std::pair<int, int>>;
    ToolbarLayout preferredlayout;  // rows as arranged by the user, ignoring window width
    ToolbarLayout appliedlayout;    // what the last reflow produced

    // wxAuiManager never wraps docked toolbars, those that don't fit in a row are cut off. So
    // split rows that are too wide ourselves. Rows the user arranged are remembered and restored
    // once the window is wide enough again. The search and replace fields grow with their text, as
    // long as they stay in their row and no row is added, which would move the document.
    void ReflowToolbars() {
        std::vector<wxAuiPaneInfo *> toolbars;
        ToolbarLayout current;
        auto &panes = aui.GetAllPanes();
        for (size_t i = 0; i < panes.GetCount(); i++) {
            auto &pane = panes.Item(i);
            if (pane.IsToolbar() && pane.IsShown() && pane.IsDocked() &&
                pane.dock_direction == wxAUI_DOCK_TOP && pane.window != nullptr) {
                toolbars.push_back(&pane);
                current[pane.name] = {pane.dock_row, pane.dock_pos};
            }
        }
        if (toolbars.empty()) { return; }
        // If the layout is not what we produced, the user (or a perspective) changed it.
        if (current != appliedlayout) { preferredlayout = current; }
        auto preferred = [&](const wxAuiPaneInfo *p) {
            auto it = preferredlayout.find(p->name);
            return it != preferredlayout.end() ? it->second : current[p->name];
        };
        std::stable_sort(toolbars.begin(), toolbars.end(),
                         [&](const wxAuiPaneInfo *a, const wxAuiPaneInfo *b) {
                             return preferred(a) < preferred(b);
                         });
        auto FieldOf = [&](const wxAuiPaneInfo *pane) {
            for (auto *field : {filter, replaces}) {
                if (field->GetParent() == pane->window) { return field; }
            }
            return static_cast<TSTextCtrl *>(nullptr);
        };
        auto ItemOf = [](TSTextCtrl *field) {
            return static_cast<wxAuiToolBar *>(field->GetParent())->FindTool(field->GetId());
        };
        const auto minfield = FromDIP(80);
        const auto maxfield = FromDIP(320);
        const auto step = FromDIP(40);  // not with each character, which would be restless
        std::vector<int> widths;        // with the fields at their minimum
        for (auto *pane : toolbars) {
            // Includes the toolbar's own gripper, wxAuiManager's is turned off for toolbars.
            widths.push_back(pane->window->GetBestSize().x);
            if (auto *field = FieldOf(pane)) {
                widths.back() += minfield - ItemOf(field)->GetMinSize().x;
            }
        }
        auto Rows = [&]() {
            std::vector<int> rows;
            auto used = 0;
            for (size_t i = 0; i < toolbars.size(); i++) {
                auto wrap =
                    i > 0 && (preferred(toolbars[i]).first != preferred(toolbars[i - 1]).first ||
                              used + widths[i] > GetClientSize().x);
                rows.push_back(i == 0 ? 0 : rows.back() + wrap);
                used = wrap ? widths[i] : used + widths[i];
            }
            return rows;
        };
        auto rows = Rows();
        auto resized = false;
        for (size_t i = 0; i < toolbars.size(); i++) {
            auto *field = FieldOf(toolbars[i]);
            if (field == nullptr) { continue; }
            auto textwidth =
                field->GetSizeFromTextSize(field->GetTextExtent(field->GetValue()).x).x;
            auto width = minfield;
            while (width < textwidth && width < maxfield) {
                widths[i] += step;
                auto grown = Rows();
                auto fits = grown.back() == rows.back();
                for (size_t j = 0; j < toolbars.size(); j++) {
                    if (FieldOf(toolbars[j]) != nullptr && grown[j] != rows[j]) { fits = false; }
                }
                // A toolbar that is wider than the window has a row of its own, but is cut off.
                if (!fits || widths[i] > GetClientSize().x) {
                    widths[i] -= step;
                    break;
                }
                rows = grown;
                width += step;
            }
            auto *item = ItemOf(field);
            if (item->GetMinSize().x == width) { continue; }
            item->SetMinSize(wxSize(width, item->GetMinSize().y));
            auto *tb = static_cast<wxAuiToolBar *>(toolbars[i]->window);
            tb->Realize();
            // Not GetBestSize(), as wxAuiManager set the last size as the minimum of the window.
            toolbars[i]->BestSize(tb->GetHintSize(wxAUI_DOCK_TOP));
            resized = true;
        }
        for (size_t i = 0, pos = 0; i < toolbars.size(); i++) {
            pos = i > 0 && rows[i] == rows[i - 1] ? pos + 1 : 0;
            toolbars[i]->Row(rows[i]).Position(static_cast<int>(pos));
        }
        ToolbarLayout wanted;
        for (auto *pane : toolbars) { wanted[pane->name] = {pane->dock_row, pane->dock_pos}; }
        if (resized || wanted != current) { aui.Update(); }
        appliedlayout.clear();
        for (auto *pane : toolbars) { appliedlayout[pane->name] = {pane->dock_row, pane->dock_pos}; }
    }

    // The perspective to persist: like the current one, but with toolbar rows as arranged by the
    // user rather than as split up by ReflowToolbars for the current window width.
    wxString SavePreferredPerspective() {
        auto &panes = aui.GetAllPanes();
        std::vector<std::tuple<wxAuiPaneInfo *, int, int>> restore;
        ToolbarLayout current;
        for (size_t i = 0; i < panes.GetCount(); i++) {
            auto &pane = panes.Item(i);
            if (pane.IsToolbar() && pane.IsShown() && pane.IsDocked() &&
                pane.dock_direction == wxAUI_DOCK_TOP && pane.window != nullptr)
                current[pane.name] = {pane.dock_row, pane.dock_pos};
        }
        // Only if the layout is still what the last reflow produced, otherwise the user changed
        // it since and it is the preferred one.
        if (current == appliedlayout) {
            for (size_t i = 0; i < panes.GetCount(); i++) {
                auto &pane = panes.Item(i);
                auto it = preferredlayout.find(pane.name);
                if (it == preferredlayout.end() || !current.count(pane.name)) continue;
                restore.emplace_back(&pane, pane.dock_row, pane.dock_pos);
                pane.Row(it->second.first).Position(it->second.second);
            }
        }
        auto perspective = aui.SavePerspective();
        for (auto &[pane, row, pos] : restore) pane->Row(row).Position(pos);
        return perspective;
    }

    void OnSize(wxSizeEvent &se) {
        se.Skip();
        ReflowToolbars();
    }

    void AppOnEventLoopEnter() {
        watcher = new wxFileSystemWatcher();
        watcher->SetOwner(this);
        Connect(wxEVT_FSWATCHER, wxFileSystemWatcherEventHandler(TSFrame::OnFileSystemEvent));
    }

    // event handling functions

    // Asks GitHub for the latest release, see OnUpdateCheck(). Without wxWebRequest, opens the
    // releases page instead. The Microsoft Store updates what it installed.
    wxString CheckForUpdates() {
        #ifdef __WXMSW__
            UINT32 length {0};
            if (GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE) {
                wxLaunchDefaultBrowser("ms-windows-store://downloadsandupdates");
                return wxEmptyString;
            }
        #endif
        #if wxUSE_WEBREQUEST
            if (updaterequest.IsOk() && updaterequest.GetState() == wxWebRequest::State_Active) {
                return _("Checking for updates...");
            }
            updaterequest = wxWebSession::GetDefault().CreateRequest(
                this, "https://api.github.com/repos/aardappel/treesheets/releases/latest",
                A_CHECKUPDATES);
            updaterequest.SetHeader("Accept", "application/vnd.github+json");
            updaterequest.SetHeader("User-Agent", "TreeSheets/" PACKAGE_VERSION);
            updaterequest.Start();
            return _("Checking for updates...");
        #else
            wxLaunchDefaultBrowser(releasesurl);
            return wxEmptyString;
        #endif
    }

    #if wxUSE_WEBREQUEST
        // Tells whether the latest release is newer than this version, and offers to open its
        // page. A version that is not a release, e.g. of a local build, counts as older.
        void OnUpdateCheck(wxWebRequestEvent &we) {
            auto state = we.GetState();
            if (state != wxWebRequest::State_Completed && state != wxWebRequest::State_Failed) {
                return;
            }
            SetStatus(wxEmptyString);
            const auto title = _("Check for Updates");
            if (state == wxWebRequest::State_Failed) {
                wxMessageBox(wxString::Format(_("Could not check for updates: %s"),
                                              we.GetErrorDescription()),
                             title, wxOK | wxICON_ERROR, this);
                return;
            }
            // The release is a JSON object with one "tag_name": "vX.Y.Z".
            auto json = we.GetResponse().AsString();
            auto key = json.find("\"tag_name\"");
            auto start = key == wxString::npos ? key : json.find('"', json.find(':', key) + 1);
            auto end = start == wxString::npos ? start : json.find('"', start + 1);
            auto tag = end == wxString::npos ? wxString() : json.Mid(start + 1, end - start - 1);
            wxString available;
            auto version = [](const wxString &s, std::array<int, 3> &v) {
                return wxSscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]) == 3;
            };
            std::array<int, 3> latest {}, current {};
            if (!tag.StartsWith("v", &available) || !version(available, latest)) {
                wxMessageBox(_("Could not check for updates: no release found."), title,
                             wxOK | wxICON_ERROR, this);
            } else if (version(PACKAGE_VERSION, current) && !(current < latest)) {
                wxMessageBox(wxString::Format(_("TreeSheets %s is the latest version."),
                                              PACKAGE_VERSION),
                             title, wxOK | wxICON_INFORMATION, this);
            } else if (wxMessageBox(wxString::Format(_("TreeSheets %s is available, you have "
                                                       "%s.\nDo you want to open its download "
                                                       "page?"),
                                                     available, PACKAGE_VERSION),
                                    title, wxYES_NO | wxICON_INFORMATION, this) == wxYES) {
                wxLaunchDefaultBrowser(wxString(releasesurl) + "/tag/" + tag);
            }
        }
    #endif

    // Shows whether the selection is as the command makes it, by checking its menu item, and its
    // toolbar button if it has one. The menu items for notes and links can't be checked.
    void OnUpdateChecked(wxUpdateUIEvent &ue) {
        if ((ue.GetId() == A_EDITNOTE || ue.GetId() == A_HYPERLINK) &&
            wxDynamicCast(ue.GetEventObject(), wxAuiToolBar) == nullptr) {
            return;
        }
        auto *canvas = GetCurrentTab();
        ue.Check(canvas != nullptr && canvas->doc->Checked(ue.GetId()));
    }

    void OnMenu(wxCommandEvent &ce) {
        auto *canvas = GetCurrentTab();
        if (canvas == nullptr) { return; }
        auto *focus = wxWindow::FindFocus();
        if (focus != nullptr && (focus == filter || focus == replaces || focus == formulabar)) {
            auto *tc = static_cast<wxTextCtrl *>(focus);
            long from = 0;
            long to = 0;
            tc->GetSelection(&from, &to);
            switch (ce.GetId()) {
                #if defined(__WXMAC__)
                // FIXME: have to emulate this behavior on Mac because menu always captures these events (??)
                // (on Windows this is handled by TSTextCtrl::MSWShouldPreProcessMessage)
                case A_MLEFT:
                case A_LEFT:
                    if (from != to)
                        tc->SetInsertionPoint(from);
                    else if (from)
                        tc->SetInsertionPoint(from - 1);
                    return;
                case A_MRIGHT:
                case A_RIGHT:
                    if (from != to)
                        tc->SetInsertionPoint(to);
                    else if (to < tc->GetLineLength(0))
                        tc->SetInsertionPoint(to + 1);
                    return;

                case A_SHOME: tc->SetSelection(0, to); return;
                case A_SEND: tc->SetSelection(from, 1000); return;

                case A_SCLEFT:
                case A_SLEFT:
                    if (from) tc->SetSelection(from - 1, to);
                    return;
                case A_SCRIGHT:
                case A_SRIGHT:
                    if (to < tc->GetLineLength(0)) tc->SetSelection(from, to + 1);
                    return;

                case A_BACKSPACE: tc->Remove(from - (from == to), to); return;
                case A_DELETE: tc->Remove(from, to + (from == to)); return;
                case A_HOME: tc->SetSelection(0, 0); return;
                case A_END: tc->SetSelection(1000, 1000); return;
                case wxID_SELECTALL: tc->SetSelection(0, 1000); return;
                #endif
            }
        }
        // Store a checkbox menu item in a system variable and persist it in the config.
        auto Toggle = [&](const wxString &cfg, auto &var) {
            sys->cfg->Write(cfg, var = ce.IsChecked());
        };
        // Persist a radio menu item group whose ids start at `first`.
        auto Choose = [&](const wxString &cfg, auto &var, int first) {
            sys->cfg->Write(cfg, static_cast<long>(var = ce.GetId() - first));
        };
        switch (ce.GetId()) {
            case A_NOP: break;

            case A_ALEFT: canvas->CursorScroll(-g_scrollratecursor, 0); break;
            case A_ARIGHT: canvas->CursorScroll(g_scrollratecursor, 0); break;
            case A_AUP: canvas->CursorScroll(0, -g_scrollratecursor); break;
            case A_ADOWN: canvas->CursorScroll(0, g_scrollratecursor); break;
            case A_RESETPERSPECTIVE:
                RefreshToolBar();
                sys->showtoolbar = true;
                aui.Update();
                ReflowToolbars();
                break;
            case A_SHOWSBAR:
                if (!IsFullScreen()) {
                    sys->cfg->Write("showstatusbar", sys->showstatusbar = ce.IsChecked());
                    auto *wsb = GetStatusBar();
                    wsb->Show(sys->showstatusbar);
                    SendSizeEvent();
                    Refresh();
                    wsb->Refresh();
                }
                break;
            case A_SHOWTBAR:
                if (!IsFullScreen()) {
                    sys->cfg->Write("showtoolbar", sys->showtoolbar = ce.IsChecked());
                    for (const auto &name : GetToolbarPaneNames()) {
                        aui.GetPane(name).Show(sys->showtoolbar);
                    }
                    aui.Update();
                }
                break;
            case A_COLORS:
                if (ColorsDialog dlg(this); dlg.ShowModal() == wxID_OK) {
                    dlg.Apply();
                    Refresh();
                }
                break;

            #ifdef ENABLE_LOBSTER
                case A_RUNSCRIPT: {
                    auto filename = ::wxFileSelector(
                        _("Please select the Lobster script to run:"), ScriptDir(), "", "lobster",
                        _("Lobster Files (*.lobster)|*.lobster|All Files (*.*)|*.*"),
                        wxFD_OPEN | wxFD_FILE_MUST_EXIST, this);
                    if (!filename.IsEmpty()) { RunScript(filename); }
                    break;
                }

                case A_RUNSCRIPTCODE: {
                    wxDialog dlg(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
                    wxButton *openfrommenu {nullptr}, *saveadd {nullptr};
                    // Shows the file the code came from, and what can be done with it.
                    auto update = [&] {
                        dlg.SetTitle(scriptfile.IsEmpty() ? _("Run Lobster code")
                                                          : _("Run Lobster code") + " - " +
                                                                scriptfile);
                        openfrommenu->Enable(!sys->scripts.IsEmpty());
                        saveadd->Enable(sys->scripts.Index(scriptfile) == wxNOT_FOUND);
                    };
                    auto *sizer = new wxBoxSizer(wxVERTICAL);
                    wxTextCtrl text(&dlg, wxID_ANY, scriptcode, wxDefaultPosition, wxDefaultSize,
                                    wxTE_MULTILINE | wxTE_DONTWRAP);
                    text.SetFont(wxFont(wxFontInfo().Family(wxFONTFAMILY_TELETYPE)));
                    sizer->Add(&text, 1, wxEXPAND | wxALL, 10);
                    auto openscript = [&](const wxString &filename) {
                        wxString code;
                        if (wxFFile file(filename); !file.IsOpened() || !file.ReadAll(&code)) {
                            wxMessageBox(_("Cannot open file."), filename, wxOK, &dlg);
                            return;
                        }
                        text.SetValue(code);
                        scriptfile = filename;
                        update();
                    };
                    // Saves to the file the code came from, or else asks for one.
                    auto savescript = [&](bool addtomenu) {
                        auto filename = scriptfile;
                        if (filename.IsEmpty()) {
                            filename = ::wxFileSelector(
                                _("Choose Lobster file to write"),
                                sys->scripts.IsEmpty() ? wxString() : ScriptDir(), "", "lobster",
                                _("Lobster Files (*.lobster)|*.lobster|All Files (*.*)|*.*"),
                                wxFD_SAVE | wxFD_OVERWRITE_PROMPT, &dlg);
                            if (filename.IsEmpty()) return;
                            if (!wxFileName(filename).HasExt()) { filename.Append(".lobster"); }
                        }
                        if (wxFile file; !file.Create(filename, true) ||
                                         !file.Write(text.GetValue())) {
                            wxMessageBox(_("Error writing to file!"), filename, wxOK, &dlg);
                            return;
                        }
                        scriptfile = filename;
                        if (addtomenu) {
                            AddToList(sys->scripts, filename);
                            UpdateScriptMenu(scriptmenu);
                        }
                        update();
                    };
                    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
                    auto addbutton = [&](const wxString &label, auto onclick) {
                        auto *button = new wxButton(&dlg, wxID_ANY, label);
                        button->Bind(wxEVT_BUTTON, [=](wxCommandEvent &) { onclick(); });
                        buttons->Add(button, 0, wxRIGHT, 5);
                        return button;
                    };
                    addbutton(_("&Open..."), [&] {
                        auto filename = ::wxFileSelector(
                            _("Please select the Lobster script to open:"), ScriptDir(), "",
                            "lobster", _("Lobster Files (*.lobster)|*.lobster|All Files (*.*)|*.*"),
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST, &dlg);
                        if (!filename.IsEmpty()) { openscript(filename); }
                    });
                    openfrommenu = addbutton(_("Open from &Menu..."), [&] {
                        wxSingleChoiceDialog choice(&dlg, _("Please select the script to open:"),
                                                    _("Open from Menu"), sys->scripts);
                        if (choice.ShowModal() == wxID_OK && choice.GetSelection() >= 0) {
                            openscript(sys->scripts[choice.GetSelection()]);
                        }
                    });
                    addbutton(_("&Save"), [&] { savescript(false); });
                    saveadd = addbutton(_("Save and &Add to Menu"), [&] { savescript(true); });
                    update();
                    buttons->AddStretchSpacer();
                    buttons->Add(dlg.CreateButtonSizer(wxOK | wxCANCEL));
                    sizer->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
                    dlg.FindWindow(wxID_OK)->SetLabel(_("&Run"));
                    // At least as wide as the buttons, which are wider in some languages.
                    dlg.SetSizerAndFit(sizer);
                    auto size = dlg.GetSize();
                    size.IncTo(FromDIP(wxSize(760, 480)));
                    dlg.SetSize(size);
                    text.SetFocus();
                    auto run = dlg.ShowModal() == wxID_OK;
                    scriptcode = text.GetValue();
                    if (run && !scriptcode.IsEmpty()) {
                        RunScript(scriptfile.IsEmpty() ? wxString("code") : scriptfile,
                                  scriptcode.utf8_string());
                    }
                    break;
                }

                case A_ADDSCRIPT: {
                    wxArrayString filenames;
                    GetFilesFromUser(filenames, this, _("Please select Lobster script file(s):"),
                                     _("Lobster Files (*.lobster)|*.lobster|All Files (*.*)|*.*"),
                                     ScriptDir());
                    if (!filenames.IsEmpty()) {
                        for (auto &filename : filenames) { AddToList(sys->scripts, filename); }
                        UpdateScriptMenu(scriptmenu);
                    }
                    break;
                }

                case A_DETSCRIPT:
                    if (RemoveFromList(
                            sys->scripts,
                            _("Please select the script you want to remove from the list:"),
                            _("Remove script from list..."))) {
                        UpdateScriptMenu(scriptmenu);
                    }
                    break;
            #endif
            #ifdef TS_AGENT_SERVER
                case A_AGENTSERVER:
                    scriptmenu->Check(A_AGENTSERVER, app->ToggleAgentServer());
                    sys->cfg->Write("agentsocket", app->agent_server != nullptr);
                    SetStatus(app->agent_server ? wxString::Format(_("Agent socket: %s"),
                                                                   app->agent_server->endpoint_path)
                                                : _("Agent socket closed"));
                    break;
            #endif

            case A_OPENTEMPLATE: {
                wxArrayString filenames;
                GetFilesFromUser(
                    filenames, this,
                    _("Please select the TreeSheets file(s) to create documents from:"),
                    _("TreeSheets Files (*.cts)|*.cts|All Files (*.*)|*.*"), TemplateDir());
                for (auto &filename : filenames) { sys->Open(filename, true); }
                break;
            }

            case A_ADDTEMPLATE: {
                wxArrayString filenames;
                GetFilesFromUser(filenames, this,
                                 _("Please select the TreeSheets file(s) to add as templates:"),
                                 _("TreeSheets Files (*.cts)|*.cts|All Files (*.*)|*.*"),
                                 TemplateDir());
                for (auto &filename : filenames) { AddToList(sys->templates, filename); }
                UpdateTemplateMenu();
                break;
            }

            case A_ADDCURTEMPLATE:
                // A template is a file, so the document needs one.
                if (canvas->doc->filename.IsEmpty()) {
                    SetStatus(_("Please save the document first."));
                    break;
                }
                AddToList(sys->templates, canvas->doc->filename);
                UpdateTemplateMenu();
                break;

            case A_DETTEMPLATE:
                if (RemoveFromList(
                        sys->templates,
                        _("Please select the template you want to remove from the list:"),
                        _("Remove template from list..."))) {
                    UpdateTemplateMenu();
                }
                break;

            case A_DEFAULTMAXCOLWIDTH: {
                int w = wxGetNumberFromUser(_("Please enter the default column width:"),
                                            _("Width"), _("Default column width"),
                                            sys->defaultmaxcolwidth, 1, 1000, sys->frame);
                if (w > 0) { sys->cfg->Write("defaultmaxcolwidth", sys->defaultmaxcolwidth = w); }
                break;
            }

            case A_BOTTOMTABS: {
                Toggle("bottomtabs", sys->bottomtabs);
                auto style = notebook->GetWindowStyleFlag() & ~(wxAUI_NB_TOP | wxAUI_NB_BOTTOM);
                notebook->SetWindowStyleFlag(style | GetTabPosition());
                notebook->SendSizeEvent();
                notebook->Refresh();
                break;
            }
            case A_SINGLETRAY:
                Toggle("singletray", sys->singletray);
                UpdateTaskBarIconEvents();
                break;
            case A_MAKEBAKS: Toggle("makebaks", sys->makebaks); break;
            case A_TOTRAY: Toggle("totray", sys->totray); break;
            case A_MINCLOSE: Toggle("minclose", sys->minclose); break;
            case A_STARTMINIMIZED: Toggle("startminimized", sys->startminimized); break;
            case A_GLOBALKEY:
                Toggle("globalkey", sys->globalkey);
                UpdateGlobalKey();
                break;
            case A_ZOOMSCR: Toggle("zoomscroll", sys->zoomscroll); break;
            case A_THINSELC: Toggle("thinselc", sys->thinselc); break;
            case A_HOVERZOOM: Toggle("hoverzoom", sys->hoverzoom); break;
            case A_HOVERSHADOW:
                Toggle("hovershadow", sys->hovershadow);
                if (!sys->hovershadow) {
                    loop(i, notebook->GetPageCount()) {
                        auto *tab = dynamic_cast<TSCanvas *>(notebook->GetPage(i));
                        tab->doc->SetHoverShade(wxRect());
                    }
                }
                break;
            case A_AUTOSAVE: Toggle("autosave", sys->autosave); break;
            case A_SAVEDISMISS: Toggle("savedismiss", sys->savedismiss); break;
            case A_CENTERED:
                Toggle("centered", sys->centered);
                if (notebook != nullptr) {
                    loop(i, notebook->GetPageCount()) {
                        dynamic_cast<TSCanvas *>(notebook->GetPage(i))->doc->ResetAnchor();
                    }
                }
                Refresh();
                break;
            case A_SHRINKTEXT:
                Toggle("shrinktext", sys->shrinktext);
                if (notebook != nullptr) {
                    loop(i, notebook->GetPageCount()) {
                        auto *canvas = dynamic_cast<TSCanvas *>(notebook->GetPage(i));
                        canvas->doc->cursorposcache = {};
                    }
                }
                TabsReset();
                break;
            case A_FSWATCH:
                Toggle("fswatch", sys->fswatch);
                sys->UpdateFileSystemWatching();
                break;
            case A_DEFAULTIMAGE_PNG:
            case A_DEFAULTIMAGE_JPEG:
                Choose("defaultimageformat", sys->defaultimageformat, A_DEFAULTIMAGE_PNG);
                break;
            case A_FASTRENDER:
                Toggle("fastrender", sys->fastrender);
                Refresh();
                break;
            case A_INNERBORDERCOLOR:
                Toggle("innerbordercolor", sys->innerbordercolor);
                Refresh();
                break;
            case A_INVERTRENDER:
                Toggle("followdarkmode", sys->followdarkmode);
                sys->UpdateColors();
                Refresh();
                break;
            case A_FULLSCREEN:
                ShowFullScreen(!IsFullScreen());
                if (IsFullScreen()) { SetStatus(_("Press F11 to exit fullscreen mode.")); }
                break;
            case wxID_FIND:
                if (filter != nullptr) {
                    filter->SetFocus();
                    filter->SetSelection(0, 1000);
                } else {
                    SetStatus(_("Please enable (Options -> Show Toolbar) to use search."));
                }
                break;
            case A_RESTRICTVIEW:
                Toggle("restrictview", sys->restrictview);
                break;
            case A_FLATCOPY: Toggle("flatcopy", sys->flatcopy); break;
            case wxID_REPLACE:
                if (replaces != nullptr) {
                    replaces->SetFocus();
                    replaces->SetSelection(0, 1000);
                } else {
                    SetStatus(_("Please enable (Options -> Show Toolbar) to use replace."));
                }
                break;
            #ifdef __WXMAC__
                case wxID_OSX_HIDE:
                case wxID_OSX_HIDEOTHERS:
                case wxID_OSX_SHOWALL: ce.Skip(); break;  // wxOSX does these itself
                case wxID_ABOUT: canvas->doc->Action(wxID_ABOUT); break;
                case wxID_PREFERENCES: canvas->doc->Action(wxID_SELECT_FONT); break;
            #endif
            case wxID_EXIT:
                fromclosebox = false;
                Close();
                break;
            case wxID_CLOSE:
                canvas->doc->Action(ce.GetId());
                break;  // canvas dangling pointer on return
            default: {
                auto id = ce.GetId();
                #ifdef ENABLE_LOBSTER
                    const int tagsend = A_SCRIPT;
                #else
                    const int tagsend = A_TEMPLATE;
                #endif
                if (id >= wxID_FILE1 && id <= wxID_FILE9) {
                    SetStatus(sys->Open(filehistory.GetHistoryFile(id - wxID_FILE1)));
                } else if (id >= A_TAGSET && id < tagsend) {
                    SetStatus(canvas->doc->TagSet(id - A_TAGSET));
                #ifdef ENABLE_LOBSTER
                } else if (id >= A_SCRIPT && id < A_TEMPLATE) {
                    RunScript(sys->scripts[id - A_SCRIPT]);
                #endif
                } else if (id >= A_TEMPLATE && id < A_MAXACTION) {
                    sys->Open(sys->templates[id - A_TEMPLATE], true);
                } else {
                    // Shift on a toolbar button or menu item. The shortcuts with Shift for what this
                    // changes have another modifier as well.
                    auto recursive = wxGetMouseState().GetModifiers() == wxMOD_SHIFT;
                    SetStatus(canvas->doc->Action(id, recursive));
                }
                // Actions such as cursor movement or select all change the text selection.
                if (auto *tab = GetCurrentTab()) { UpdateAmountStatus(tab->doc->selected); }
                break;
            }
        }
    }

    // Shows the per document settings of the current document.
    void OnMenuOpen(wxMenuEvent &me) {
        if (auto *canvas = GetCurrentTab()) {
            auto *menubar = GetMenuBar();
            menubar->Check(A_AUTOEXPORT_HTML_NONE + canvas->doc->autohtmlexport, true);
            #ifdef ENABLE_WXPDFDOC
                menubar->Check(A_AUTOEXPORT_PDF, canvas->doc->autopdfexport);
            #endif
        }
        me.Skip();
    }

    void OnTabChange(wxAuiNotebookEvent &nbe) {
        nbe.Skip();
        // wx also sends this when the last page was deleted.
        if (nbe.GetSelection() == wxNOT_FOUND) { return; }
        ActivateTab(dynamic_cast<TSCanvas *>(notebook->GetPage(nbe.GetSelection())));
    }

    static void LayOutIfStale(Document *doc) {
        if (!doc->layoutstale) { return; }
        doc->layoutstale = false;
        doc->UpdateLayout();
        doc->ScrollIfSelectionOutOfView();
    }

    void ActivateTab(TSCanvas *canvas) {
        LayOutIfStale(canvas->doc.get());
        canvas->SetFocus();
        canvas->doc->UpdateFileName();
        UpdateStatus(canvas->doc->selected, true);
    }

    void OnTabClose(wxAuiNotebookEvent &nbe) {
        auto *canvas = dynamic_cast<TSCanvas *>(notebook->GetPage(nbe.GetSelection()));
        if (notebook->GetPageCount() <= 1) {
            nbe.Veto();
            Close();
        } else if (canvas->doc->CloseDocument()) {
            nbe.Veto();
        } else {
            nbe.Skip();
        }
    }

    void OnTabClosed(wxAuiNotebookEvent &nbe) {
        sys->PurgeUnusedImages();
        nbe.Skip();
    }

    void OnSearch(wxCommandEvent &ce) {
        sys->Search(ce.GetString());
        GetCurrentTab()->Refresh();
    }

    void OnCharHook(wxKeyEvent &ke) {
        auto *canvas = GetCurrentTab();
        if (!canvas) return;
        auto *textctrl = wxDynamicCast(ke.GetEventObject(), wxTextCtrl);
        if (ke.GetId() == A_FORMULABAR) {
            // ESCAPE leaves the selected cell unchanged, see OnFormulaBarEnter() for ENTER.
            if (ke.GetKeyCode() == WXK_ESCAPE) {
                canvas->SetFocus();
            } else {
                ke.Skip();
            }
            return;
        }
        switch (ke.GetKeyCode()) {
            case WXK_RETURN: {
                auto issearch = ke.GetId() == A_SEARCH;
                if (issearch) {
                    if (textctrl && textctrl->IsEmpty()) {
                        canvas->SetFocus();
                        return;
                    }
                }
                if (canvas->doc) {
                    canvas->doc->Action(issearch ? ke.ShiftDown() ? A_SEARCHPREV : A_SEARCHNEXT
                                                 : A_REPLACEONCEJ);
                    UpdateAmountStatus(canvas->doc->selected);
                }
                return;
            }
            case WXK_ESCAPE: {
                if (textctrl) { textctrl->Clear(); }
                canvas->SetFocus();
                return;
            }
            default: {
                ke.Skip();
            }
        }
    }

    // ENTER applies the formula bar to the selected cell. It's not handled in OnCharHook(), since
    // ENTER in the list of suggestions only picks one.
    void OnFormulaBarEnter() {
        auto *canvas = GetCurrentTab();
        if (canvas == nullptr) { return; }
        SetStatus(canvas->doc->SetFormulaBarText(formulabar->GetValue()));
        canvas->SetFocus();
    }

    void OnChangeColor(wxCommandEvent &ce) {
        GetCurrentTab()->doc->ColorChange(ce.GetId(), ce.GetInt());
        ReFocus();
    }

    void OnDDImage(wxCommandEvent &ce) {
        if (auto *image = GetEmbeddedImage(imagedropdown->filenames[ce.GetInt()])) {
            GetCurrentTab()->doc->ImageChange(*image, dd_icon_res_scale);
        }
        ReFocus();
    }

    void OnActivate(wxActivateEvent &ae) {
        // This causes warnings in the debug log, but without it keyboard entry upon window select
        // doesn't work.
        ReFocus();
    }

    void OnMaximize(wxMaximizeEvent &me) {
        ReFocus();
        me.Skip();
    }

    void OnIconize(wxIconizeEvent &me) {
        if (me.IsIconized()) {
            if (sys->savedismiss) { sys->SaveModified(); }
            #ifndef __WXMAC__
            if (sys->totray) {
                taskbaricon.SetIcon(icon, "TreeSheets");
                Show(false);
                Iconize();
            }
            #endif
        } else {
            #ifdef __WXGTK__
            if (sys->totray) {
                Show(true);
            }
            #endif
            if (TSCanvas *canvas = GetCurrentTab()) { canvas->SetFocus(); }
        }
    }

    void OnTBIDBLClick(wxTaskBarIconEvent &e) { DeIconize(); }

    void UpdateTaskBarIconEvents() {
        taskbaricon.Unbind(wxEVT_TASKBAR_LEFT_UP, &TSFrame::OnTBIDBLClick, this);
        taskbaricon.Unbind(wxEVT_TASKBAR_LEFT_DCLICK, &TSFrame::OnTBIDBLClick, this);
        taskbaricon.Bind(sys->singletray ? wxEVT_TASKBAR_LEFT_UP : wxEVT_TASKBAR_LEFT_DCLICK,
                         &TSFrame::OnTBIDBLClick, this);
    }

    void OnClosing(wxCloseEvent &ce) {
        bool fcb = fromclosebox;
        fromclosebox = true;
        if (fcb && sys->minclose) {
            ce.Veto();
            Iconize();
            return;
        }
        sys->RememberOpenFiles();
        #ifdef ENABLE_LOBSTER
            sys->WriteList("script", sys->scripts);
        #endif
        sys->WriteList("template", sys->templates);
        if (sys->savedismiss) { sys->SaveModified(); }
        if (ce.CanVeto()) {
            // ask to save/discard all files before closing any
            loop(i, notebook->GetPageCount()) {
                auto *canvas = dynamic_cast<TSCanvas *>(notebook->GetPage(i));
                canvas->doc->FinishSave();
                if (canvas->doc->modified) {
                    notebook->SetSelection(i);
                    if (canvas->doc->CheckForChanges()) {
                        ce.Veto();
                        return;
                    }
                }
            }
            // all files have been saved/discarded
            while (notebook->GetPageCount() != 0U) {
                GetCurrentTab()->doc->RemoveTmpFile();
                notebook->DeletePage(notebook->GetSelection());
            }
        }
        sys->every_second_timer.Stop();
        filehistory.Save(*sys->cfg);
        if (!IsIconized()) {
            sys->cfg->Write("maximized", IsMaximized());
            if (!IsMaximized()) {
                sys->cfg->Write("resx", GetSize().x);
                sys->cfg->Write("resy", GetSize().y);
                sys->cfg->Write("posx", GetPosition().x);
                sys->cfg->Write("posy", GetPosition().y);
            }
        }
        sys->cfg->Write("notesizex", sys->notesizex);
        sys->cfg->Write("notesizey", sys->notesizey);
        sys->cfg->Write("perspective", SavePreferredPerspective());
        sys->cfg->Write("lastcellcolor", sys->lastcellcolor);
        sys->cfg->Write("lasttextcolor", sys->lasttextcolor);
        sys->cfg->Write("lastbordcolor", sys->lastbordcolor);
        aui.ClearEventHashTable();
        aui.UnInit();
        DELETEP(editmenupopup);
        DELETEP(watcher);
        Destroy();
    }

    void OnFileSystemEvent(wxFileSystemWatcherEvent &event) {
        // 0xF == create/delete/rename/modify
        if ((event.GetChangeType() & 0xF) == 0 || watcherwaitingforuser || notebook == nullptr) {
            return;
        }
        const auto &modfile = event.GetPath().GetFullPath();
        loop(i, notebook->GetPageCount()) {
            Document *doc = dynamic_cast<TSCanvas *>(notebook->GetPage(i))->doc.get();
            if (modfile == doc->filename) {
                // A save of its own, which takes the time of the file as the last one.
                doc->FinishSave();
                auto modtime = wxFileName(modfile).GetModificationTime();
                // Compare with last modified to trigger multiple times.
                if (!modtime.IsValid() || !doc->lastmodificationtime.IsValid() ||
                    modtime == doc->lastmodificationtime) {
                    return;
                }
                if (doc->modified) {
                    // TODO: this dialog is problematic since it may be on an unattended
                    // computer and more of these events may fire. since the occurrence of this
                    // situation is rare, it may be better to just take the most
                    // recently changed version (which is the one that has just been modified
                    // on disk) this potentially throws away local changes, but this can only
                    // happen if the user left changes unsaved, then decided to go edit an older
                    // version on another computer.
                    // for now, we leave this code active, and guard it with
                    // watcherwaitingforuser
                    auto message = wxString::Format(
                        _("%s\nhas been modified on disk by another program / computer:\nWould you like to discard your changes and re-load from disk?"),
                        doc->filename);
                    watcherwaitingforuser = true;
                    int res = wxMessageBox(message, _("File modification conflict!"),
                                           wxYES_NO | wxICON_QUESTION, this);
                    watcherwaitingforuser = false;
                    if (res != wxYES) { return; }
                }
                auto message = sys->LoadDB(doc->filename, true, i);
                if (!message.IsEmpty()) {
                    SetStatus(message);
                } else {
                    notebook->DeletePage(i + 1);
                    sys->PurgeUnusedImages();
                    ::wxRemoveFile(treesheets::System::TmpName(modfile));
                    SetStatus(
                        _("File has been re-loaded because of modifications of another program / computer"));
                }
                return;
            }
        }
    }

    void OnDPIChanged(wxDPIChangedEvent &dce) {
        // block all other events until we finished preparing
        wxEventBlocker blocker(this);
        wxBusyCursor wait;
        sys->imagebitmaps.clear();
        foldicons.clear();
        // Re-layout after child windows have received their new DPI as well.
        CallAfter([this]() {
            sys->dipscale = DIPScale();
            RefitToolbars();
            TabsReset();
        });
        dce.Skip();
    }

    void OnSysColourChanged(wxSysColourChangedEvent &se) {
        sys->UpdateColors();
        UpdateToolbarIcons();
        se.Skip();
    }

    // helper functions

    // FromDIP(1) would round to a whole number, such as 2 on a display scaled by 150%.
    double DIPScale() const { return FromDIP(96) / 96.0; }

    void CycleTabs(int offset = 1) const {
        auto numtabs = static_cast<int>(notebook->GetPageCount());
        if (numtabs == 0) { return; }
        offset = offset >= 0 ? 1 : numtabs - 1;  // normalize to non-negative wrt modulo
        notebook->SetSelection((notebook->GetSelection() + offset) % numtabs);
    }

    void ToggleShown() {
        if (IsActive() && !IsIconized()) {
            Iconize();
            return;
        }
        #ifdef __WXMAC__
            ActivateMacApp();
        #endif
        if (IsIconized()) {
            DeIconize();
        } else {
            Raise();
        }
    }

    void UpdateGlobalKey() {
        #if wxUSE_HOTKEY
            if (globalkeyregistered) { UnregisterHotKey(0); }
            globalkeyregistered = false;
            if (!sys->globalkey) { return; }
            wxAcceleratorEntry key;
            if (!key.FromString(sys->globalkeyname) ||
                !(globalkeyregistered = RegisterHotKey(
                      0,
                      (key.GetFlags() & wxACCEL_ALT ? wxMOD_ALT : 0) |
                          (key.GetFlags() & wxACCEL_CTRL ? wxMOD_CONTROL : 0) |
                          (key.GetFlags() & wxACCEL_RAW_CTRL ? wxMOD_RAW_CONTROL : 0) |
                          (key.GetFlags() & wxACCEL_SHIFT ? wxMOD_SHIFT : 0),
                      key.GetKeyCode()))) {
                SetStatus(wxString::Format(_("Could not register the shortcut %s."),
                                           sys->globalkeyname));
            }
        #endif
    }

    void DeIconize() {
        if (!IsIconized()) {
            RequestUserAttention();
            return;
        }
        Show(true);
        Iconize(false);
        taskbaricon.RemoveIcon();
    }

    TSCanvas *GetCurrentTab() const {
        return notebook != nullptr ? dynamic_cast<TSCanvas *>(notebook->GetCurrentPage()) : nullptr;
    }

    TSCanvas *GetTabByFileName(const wxString &filename) const {
        if (notebook != nullptr) {
            loop(i, notebook->GetPageCount()) {
                auto *canvas = dynamic_cast<TSCanvas *>(notebook->GetPage(i));
                if (!canvas->doc->filename.IsEmpty() &&
                    wxFileName(canvas->doc->filename).SameAs(filename)) {
                    // Selecting the current tab again focuses it, which raises the window.
                    if (i != notebook->GetSelection()) { notebook->SetSelection(i); }
                    return canvas;
                }
            }
        }
        return nullptr;
    }

    void MyAppend(wxMenu *menu, int tag, const wxString &item, wxString key = "",
                  const wxString &help = "", wxItemKind kind = wxITEM_NORMAL) {
        key = sys->cfg->Read(item, key);
        SetItemKey(menu->Append(tag, item, help, kind), item, key);
        menustrings.insert(item);
    }

    static void SetItemKey(wxMenuItem *mi, const wxString &name, const wxString &key) {
        auto label = key.IsEmpty() ? name : name + "\t" + key;
        #ifdef __WXGTK__
            // Items without a key get that of GTK for their id, such as CTRL+N for wxID_NEW. This
            // replaces it by another one, which is then removed while the item has no such id.
            mi->SetItemLabel(name + "\tCTRL+ALT+SHIFT+F12");
            auto id = mi->GetId();
            mi->SetId(wxID_NONE);
            mi->SetItemLabel(label);
            mi->SetId(id);
        #else
            mi->SetItemLabel(label);
        #endif
    }

    static void ForMenuItems(const wxMenu *menu, const std::function<void(wxMenuItem *)> &f) {
        for (auto *mi : menu->GetMenuItems()) {
            if (mi->IsSubMenu()) {
                ForMenuItems(mi->GetSubMenu(), f);
            } else {
                f(mi);
            }
        }
    }

    void ForMenuItems(const std::function<void(wxMenuItem *)> &f) const {
        loop(i, static_cast<int>(GetMenuBar()->GetMenuCount())) {
            ForMenuItems(GetMenuBar()->GetMenu(i), f);
        }
    }

    // Changes the key of the menu items of that name, right away and for the next runs.
    void SetKey(const wxString &name, const wxString &key) {
        sys->cfg->Write(name, key);
        auto set = [&](wxMenuItem *mi) {
            if (mi->GetItemLabel().BeforeFirst('\t') == name) { SetItemKey(mi, name, key); }
        };
        ForMenuItems(set);
        ForMenuItems(editmenupopup, set);
        UpdateAcceleratorTable();
    }

    // The menu items with that key which do something else than id, and whether it is the one that
    // SetKey() changes rather than an additional one.
    vector<pair<wxMenuItem *, bool>> FindKey(const wxAcceleratorEntry &key, int id) const {
        vector<pair<wxMenuItem *, bool>> found;
        auto same = [&](const wxAcceleratorEntry &other) {
            return key.GetFlags() == other.GetFlags() && key.GetKeyCode() == other.GetKeyCode();
        };
        ForMenuItems([&](wxMenuItem *mi) {
            if (mi->GetId() == id) { return; }
            unique_ptr<wxAcceleratorEntry> own(mi->GetAccel());
            const auto &extra = mi->GetExtraAccels();
            if (own && same(*own)) {
                found.emplace_back(mi, true);
            } else if (std::any_of(extra.begin(), extra.end(), same)) {
                found.emplace_back(mi, false);
            }
        });
        return found;
    }

    // Keys that work whatever those in the menu are, unless they are used for something else.
    void UpdateAcceleratorTable() {
        vector<wxAcceleratorEntry> entries;
        for (const auto &key : {wxAcceleratorEntry(wxACCEL_SHIFT, WXK_DELETE, A_DELGRID),
                                wxAcceleratorEntry(wxACCEL_NORMAL, WXK_INSERT, A_ENTERGRID)}) {
            if (FindKey(key, key.GetCommand()).empty()) { entries.push_back(key); }
        }
        SetAcceleratorTable(entries.empty() ? wxNullAcceleratorTable
                                            : wxAcceleratorTable(static_cast<int>(entries.size()),
                                                                 entries.data()));
    }

    void AppendCommands(wxMenu *menu, const vector<Command> &commands) {
        for (const auto &c : commands) {
            switch (c.kind) {
                case Command::Kind::Item: MyAppend(menu, c.id, c.label, c.key, c.help); break;
                case Command::Kind::Check:
                    MyAppend(menu, c.id, c.label, c.key, c.help, wxITEM_CHECK);
                    break;
                case Command::Kind::Toggle:
                    menu->AppendCheckItem(c.id, c.label, c.help)->Check(c.checked);
                    break;
                case Command::Kind::Radio:
                    menu->AppendRadioItem(c.id, c.label, c.help);
                    if (c.checked) { menu->Check(c.id, true); }
                    break;
                case Command::Kind::Separator: menu->AppendSeparator(); break;
                case Command::Kind::Menu: MakeMenu(c, menu); break;
            }
        }
    }

    wxMenu *MakeMenu(const Command &c, wxMenu *parent = nullptr) {
        auto *menu = new wxMenu();
        // GTK keeps the keys with the topmost menu, so it has to be known before adding items.
        if (parent != nullptr) { parent->AppendSubMenu(menu, c.label, c.help); }
        AppendCommands(menu, c.sub);
        switch (c.id) {
            case A_TEMPLATE:
                templatemenu = menu;
                UpdateTemplateMenu();
                break;
            case wxID_FILE1:
                filehistory.UseMenu(menu);
                filehistory.AddFilesToMenu();
                break;
            #ifdef ENABLE_LOBSTER
                case A_SCRIPT:
                    scriptmenu = menu;
                    UpdateScriptMenu(menu);
                    break;
            #endif
            case wxID_EDIT: {
                // ALT+UP/DOWN scroll.
                const int width = wxACCEL_ALT | wxACCEL_SHIFT;
                // Mac keyboards mostly lack Page Up/Down. Elsewhere, CTRL+ALT+UP/DOWN often switch
                // workspaces.
                #ifdef __WXMAC__
                    const int widthnh = wxACCEL_CTRL | wxACCEL_ALT;
                #else
                    const int widthnh = wxACCEL_CTRL | wxACCEL_ALT | wxACCEL_SHIFT;
                #endif
                menu->FindItem(A_INCWIDTH)->AddExtraAccel({width, WXK_UP});
                menu->FindItem(A_DECWIDTH)->AddExtraAccel({width, WXK_DOWN});
                menu->FindItem(A_INCWIDTHNH)->AddExtraAccel({widthnh, WXK_UP});
                menu->FindItem(A_DECWIDTHNH)->AddExtraAccel({widthnh, WXK_DOWN});
                break;
            }
        }
        return menu;
    }

    TSCanvas *NewTab(unique_ptr<Document> doc, int insert_at = -1) {
        auto *canvas = new TSCanvas(this, notebook);
        doc->canvas = canvas;
        canvas->doc = std::move(doc);
        canvas->SetScrollRate(1, 1);
        if (insert_at >= 0) {
            notebook->InsertPage(insert_at, canvas, _("<unnamed>"), true, wxNullBitmap);
        } else {
            notebook->AddPage(canvas, _("<unnamed>"), true, wxNullBitmap);
        }
        canvas->SetDropTarget(new DropTarget(canvas->doc->dndobjc));
        canvas->SetFocus();
        SetStatusText("", 0);  // what it says is about the previous tab
        return canvas;
    }

    void ReFocus() const {
        if (TSCanvas *canvas = GetCurrentTab()) { canvas->SetFocus(); }
    }

    // The fold icon sized relative to the default text size, so it matches the displayed text,
    // and rendered at the pixels of the display, or detail times as many.
    wxBitmap *GetFoldIcon(int textsize, int detail = 1) {
        auto it = foldicons.find({textsize, detail});
        if (it == foldicons.end()) {
            const auto f = GetContentScaleFactor();  // 1 on wxMSW, where FromDIP() scales
            const auto s = max(1, wxRound(FromDIP(16) * f * textsize / g_deftextsize));
            auto bm = foldsvg.GetBitmap(wxSize(s, s) * detail);
            if (bm.IsOk()) { bm.SetScaleFactor(f * detail); }
            it = foldicons.emplace(pair(textsize, detail), bm).first;
        }
        return &it->second;
    }

    // Makes the fields as wide as what they usually show, with the same space between them, which
    // also leaves room for longer texts.
    void SetDPIAwareStatusWidths() {
        auto *sb = GetStatusBar();
        auto width = [&](const wxString &text, int space = 40) {
            return sb->GetTextExtent(text).x + FromDIP(space);
        };
        auto now = wxDateTime::Now();
        int statusbarfieldwidths[] = {
            -1,
            width(wxString::Format(_("Edited %s %s"), now.FormatDate(), now.FormatTime())),
            width(wxString::Format(_("Width %s"), "100")),
            width(wxString::Format(_("Size %s"), "10")),
            max(width(wxString::Format(_("%d cell(s)"), 10)),
                width(wxString::Format(_("%d character(s)"), 1000), 12)),
            width(wxString::Format(_("Zoom %s"), "0/0"))};
        SetStatusWidths(6, statusbarfieldwidths);
    }

    void SetFileAssoc(const wxString &exename) {
        #ifdef WIN32
        SetRegistryKey("HKEY_CURRENT_USER\\Software\\Classes\\.cts", "TreeSheets");
        SetRegistryKey("HKEY_CURRENT_USER\\Software\\Classes\\TreeSheets", "TreeSheets file");
        SetRegistryKey("HKEY_CURRENT_USER\\Software\\Classes\\TreeSheets\\Shell\\Open\\Command",
                       "\"" + exename + "\" \"%1\"");
        SetRegistryKey("HKEY_CURRENT_USER\\Software\\Classes\\TreeSheets\\DefaultIcon",
                       "\"" + exename + "\",0");
        #else
        // TODO: do something similar for mac/kde/gnome?
        #endif
    }

    void SetPageTitle(const wxString &filename, const wxString &mods, int page = -1) {
        if (page < 0) { page = notebook->GetSelection(); }
        if (page < 0) { return; }
        if (page == notebook->GetSelection()) {
            SetTitle("TreeSheets - " + wxFileName(filename).GetFullName() + mods);
            SetRepresentedFilename(filename);
        }
        notebook->SetPageText(
            page,
            (filename.empty() ? wxString(_("<unnamed>")) : wxFileName(filename).GetName()) + mods);
    }

    #ifdef WIN32
    void SetRegistryKey(const wxString &key, wxString value) {
        wxRegKey registrykey(key);
        registrykey.Create();
        registrykey.SetValue("", value);
    }
    #endif

    void SetStatus(const wxString &message) {
        if (GetStatusBar() != nullptr && !message.IsEmpty()) { SetStatusText(message, 0); }
    }

    void TabsReset() const {
        if (notebook != nullptr) {
            // Tabs that aren't shown are laid out once they are, see ActivateTab().
            auto *current = GetCurrentTab();
            loop(i, notebook->GetPageCount()) {
                auto *doc = dynamic_cast<TSCanvas *>(notebook->GetPage(i))->doc.get();
                doc->root->ResetChildren();
                doc->layoutstale = true;
                if (doc->canvas == current) { LayOutIfStale(doc); }
            }
            notebook->Refresh();
            notebook->Update();
        }
    }

    // Shows the formula, or else the text, of the selected cell, unless it's being typed in.
    void UpdateFormulaBar(Document *doc) {
        if (formulabar == nullptr || wxWindow::FindFocus() == formulabar) { return; }
        auto *c = doc->selected.GetCell();
        auto s = c == nullptr                       ? wxString()
                 : c->formula && c != doc->editcell ? *c->formula
                                                    : c->text.t;
        if (formulabar->GetValue() != s) { formulabar->ChangeValue(s); }
    }

    #ifdef __WXGTK3__
        // GTK repaints a window along with each part of its children. For a child of type T, which
        // is opaque, spare wxAUI from drawing all its panes and borders behind it, and wx from
        // preparing to erase the background, which wxAUI paints itself.
        template<typename T> static void SkipHiddenPaints(wxWindow *window) {
            window->SetBackgroundStyle(wxBG_STYLE_PAINT);
            window->Bind(wxEVT_PAINT, [window](wxPaintEvent &pe) {
                auto box = window->GetUpdateRegion().GetBox();
                pe.Skip(ranges::none_of(window->GetChildren(), [&](wxWindow *child) {
                    return dynamic_cast<T *>(child) != nullptr && child->IsShown() &&
                           child->GetRect().Contains(box);
                }));
            });
        }
    #endif

    void UpdateStatus(const Selection &s, bool updateamount) {
        if (GetStatusBar() != nullptr && s.grid != nullptr) {
            if (!s.Thin()) {
                // Aggregate over the selection; for a single cell this is just its own values.
                int minsize = INT_MAX, maxsize = INT_MIN, minwidth = INT_MAX, maxwidth = INT_MIN;
                wxDateTime lastedit;
                for (int x = s.x; x < s.x + s.xs; x++) {
                    minwidth = min(minwidth, s.grid->colwidths[x]);
                    maxwidth = max(maxwidth, s.grid->colwidths[x]);
                    for (int y = s.y; y < s.y + s.ys; y++) {
                        const Cell *c = s.grid->C(x, y).get();
                        minsize = min(minsize, -c->text.relsize);
                        maxsize = max(maxsize, -c->text.relsize);
                        if (!lastedit.IsValid() || c->text.lastedit > lastedit) {
                            lastedit = c->text.lastedit;
                        }
                    }
                }
                auto range = [](int lo, int hi) {
                    return lo == hi ? wxString::Format("%d", lo) : wxString::Format("%d-%d", lo, hi);
                };
                SetStatusText(wxString::Format(_("Size %s"), range(minsize, maxsize)), 3);
                SetStatusText(wxString::Format(_("Width %s"), range(minwidth, maxwidth)), 2);
                SetStatusText(
                    wxString::Format(_("Edited %s %s"), lastedit.FormatDate(), lastedit.FormatTime()),
                    1);
            } else {
                for (int field : {1, 2, 3}) { SetStatusText("", field); }
            }
            if (updateamount) { UpdateAmountStatus(s); }
        }
    }

    // Shows the number of selected characters while text inside a cell is selected, and the
    // number of selected cells otherwise.
    void UpdateAmountStatus(const Selection &s) {
        UpdateZoomStatus();
        if (GetStatusBar() == nullptr || s.grid == nullptr) { return; }
        auto amount = s.TextEdit() && s.cursor != s.cursorend
                          ? wxString::Format(_("%d character(s)"), abs(s.cursorend - s.cursor))
                          : wxString::Format(_("%d cell(s)"), s.xs * s.ys);
        // Avoid touching the status bar when nothing changed.
        if (GetStatusBar()->GetStatusText(4) != amount) { SetStatusText(amount, 4); }
    }

    // Shows how many levels below the root the view of the current tab is zoomed in, of those that
    // lead to the selection.
    void UpdateZoomStatus() {
        auto *canvas = GetCurrentTab();
        if (GetStatusBar() == nullptr || canvas == nullptr) { return; }
        auto *doc = canvas->doc.get();
        auto level = wxString::Format("%d", static_cast<int>(doc->drawpath.size()));
        if (doc->selected.grid != nullptr) { level << "/" << doc->ZoomTarget()->Depth(); }
        auto zoom = wxString::Format(_("Zoom %s"), level);
        if (GetStatusBar()->GetStatusText(5) != zoom) { SetStatusText(zoom, 5); }
    }

    static void AddToList(wxArrayString &list, const wxString &filename) {
        if (list.Index(filename) == wxNOT_FOUND) { list.Add(filename); }
    }

    // Asks which file to remove from list, and returns whether one was.
    bool RemoveFromList(wxArrayString &list, const wxString &message, const wxString &caption) {
        wxSingleChoiceDialog dialog(this, message, caption, list);
        if (dialog.ShowModal() != wxID_OK || dialog.GetSelection() < 0) { return false; }
        list.RemoveAt(dialog.GetSelection());
        return true;
    }

    // The folder of the most recently added template.
    wxString TemplateDir() const {
        return sys->templates.IsEmpty() ? wxString()
                                        : wxFileName(sys->templates.Last()).GetPath();
    }

    void UpdateTemplateMenu() {
        auto *menu = templatemenu;
        while (menu->GetMenuItemCount() > 0) { menu->Destroy(menu->FindItemByPosition(0)); }
        AppendCommands(menu, Command::Templates());
        if (!sys->templates.IsEmpty()) { menu->AppendSeparator(); }
        loop(i, static_cast<int>(sys->templates.GetCount())) {
            MyAppend(menu, A_TEMPLATE + i,
                     wxControl::EscapeMnemonics(wxFileName(sys->templates[i]).GetName()), "",
                     sys->templates[i]);
        }
    }

    #ifdef ENABLE_LOBSTER
        // If code is non-empty it is run, and filename only labels its errors.
        void RunScript(const wxString &filename, std::string_view code = {}) {
            auto message = tssi.ScriptRun(filename.c_str(), code);
            message.erase(std::remove(message.begin(), message.end(), '\n'), message.end());
            SetStatus(wxString(message));
        }

        // The folder of the most recently added script, or else the bundled scripts.
        wxString ScriptDir() {
            wxString path;
            if (!sys->scripts.IsEmpty()) { path = wxFileName(sys->scripts.Last()).GetPath(); }
            if (path.IsEmpty() || !wxDirExists(path)) {
                path = app->GetDataPath("scripts/");
                if (!wxDirExists(path)) path.Clear();
            }
            return path;
        }

        void UpdateScriptMenu(wxMenu *menu) {
            if (!menu) return;
            while (menu->GetMenuItemCount() > 0) { menu->Destroy(menu->FindItemByPosition(0)); }
            AppendCommands(menu, Command::Scripts());
            #ifdef TS_AGENT_SERVER
                menu->Check(A_AGENTSERVER, app->agent_server != nullptr);
            #endif
            if (!sys->scripts.IsEmpty()) { menu->AppendSeparator(); }
            for (size_t i = 0; i < sys->scripts.GetCount(); ++i) {
                MyAppend(menu, A_SCRIPT + static_cast<int>(i),
                         wxFileName(sys->scripts[i]).GetFullName(),
                         wxString::Format("CTRL+ALT+%zu", i + 1));
            }
        }
    #endif
};
