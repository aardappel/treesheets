struct TSCanvas : public wxScrolledCanvas {
    TSFrame *frame;
    unique_ptr<Document> doc {nullptr};
    int mousewheelaccum {0};
    // When the wheel last zoomed or resized, or turned on after that (see OnMouseWheel()).
    optional<long> wheelmodified;
    bool lastrmbwaswithctrl {false};
    wxPoint lastmousepos;
    double zoomgesturebase {1.0};
    // Scrolls while a selection is dragged beyond the edge of the canvas, which the pointer
    // standing still out there doesn't report motion events for.
    wxTimer autoscrolltimer;
    // Only a drag started on the canvas autoscrolls, not one that resizes the window.
    bool pressedoncanvas {false};
    int lastkeydown {WXK_NONE};
    // Whether the mouse moved over the document since the last idle processing, see TSApp.
    inline static bool hovered {false};

    TSCanvas(TSFrame *fr, wxWindow *parent, const wxSize &size = wxDefaultSize)
        : wxScrolledCanvas(parent, wxID_ANY, wxDefaultPosition, size,
                           wxScrolledWindowStyle | wxWANTS_CHARS | wxFULL_REPAINT_ON_RESIZE),
          frame(fr),
          autoscrolltimer(this) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetBackgroundColour(*wxWHITE);
        DisableKeyboardScrolling();
        // Without this, canvas does its own scrolling upon mousewheel events, which
        // interferes with our own.
        EnableScrolling(false, false);
        #if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
            // Overlay scrollbars fade in and out as the mouse moves, repainting for each frame.
            gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(m_widget), FALSE);
        #endif
        // Enable pinch-to-zoom (magnify) gestures where the platform supports them
        // (macOS trackpads, touch screens). A harmless no-op elsewhere.
        EnableTouchEvents(wxTOUCH_ZOOM_GESTURE);

        Bind(wxEVT_MOUSEWHEEL, &TSCanvas::OnMouseWheel, this);
        Bind(wxEVT_GESTURE_ZOOM, &TSCanvas::OnZoomGesture, this, wxID_ANY);
        Bind(wxEVT_PAINT, &TSCanvas::OnPaint, this);
        Bind(wxEVT_MOTION, &TSCanvas::OnMotion, this);
        #ifdef __WXGTK3__
            // Without a cursor of its own, wx asks the parents for one, taking two round trips to
            // the X server on each mouse move to tell them where the pointer is.
            Bind(wxEVT_SET_CURSOR, [this](wxSetCursorEvent &ce) { ce.Skip(GetCursor().IsOk()); });
        #endif
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &me) {
            if (DragsBeyondEdge(me)) {
                StartAutoScroll();
            } else {
                doc->SetHoverShade(wxRect());
            }
            me.Skip();
        });
        Bind(wxEVT_TIMER, &TSCanvas::OnAutoScroll, this);
        Bind(wxEVT_LEFT_DOWN, &TSCanvas::OnLeftDown, this);
        Bind(wxEVT_LEFT_UP, &TSCanvas::OnLeftUp, this);
        Bind(wxEVT_MIDDLE_UP, [this](wxMouseEvent &me) {
            doc->HoverUnderPointer();
            me.Skip();
        });
        Bind(wxEVT_RIGHT_DOWN, &TSCanvas::OnRightDown, this);
        Bind(wxEVT_LEFT_DCLICK, &TSCanvas::OnLeftDoubleClick, this);
        Bind(wxEVT_CHAR, &TSCanvas::OnChar, this);
        Bind(wxEVT_KEY_DOWN, &TSCanvas::OnKeyDown, this);
        #ifdef __WXMAC__
            // The menu bar flashes its title for every shortcut it handles, which is distracting
            // for keys like the arrows or ENTER. Leave only CMD+character shortcuts to it,
            // OnKeyDown() runs the others.
            Bind(wxEVT_ACCELERATOR_KEY, [](wxAcceleratorKeyEvent &ae) {
                if (ae.CmdDown() && wxIsprint(ae.GetUnicodeKey())) { ae.UseAccelerator(); }
            });
        #endif
        Bind(wxEVT_KEY_UP, &TSCanvas::OnKeyUp, this);
        Bind(wxEVT_KILL_FOCUS, &TSCanvas::OnKillFocus, this);
        Bind(wxEVT_CONTEXT_MENU, &TSCanvas::OnContextMenuClick, this);
        Bind(wxEVT_SIZE, &TSCanvas::OnSize, this);
        Bind(wxEVT_IDLE, [this](wxIdleEvent &ie) {
            if (doc) {
                doc->OnIdle();
                if (frame != nullptr && frame->GetCurrentTab() == this) {
                    frame->UpdateFormulaBar(doc.get());
                }
            }
            ie.Skip();
        });
    }

    ~TSCanvas() override { frame = nullptr; }

    void OnPaint(wxPaintEvent &event) {
        wxAutoBufferedPaintDC dc(this);
        // Layout already supplies our bounds. Avoid measuring text again after drawing it.
        dc.DisableAutomaticBoundingBoxUpdates();
        doc->Draw(dc);
        // Don't touch other widgets such as the status bar from here: on GTK their update
        // redraws them synchronously from within this draw handler and crashes in cairo.
    };

    void OnMotion(wxMouseEvent &me) {
        auto beyondedge = DragsBeyondEdge(me);
        auto panning = me.MiddleIsDown() && !me.LeftIsDown() && !me.RightIsDown();
        wxInfoDC dc(this);
        // Panning moves the cells along with the pointer. Hovering before they have caught up
        // with it would make the hover shadow flicker between neighboring cells.
        if (!beyondedge && !panning) {
            doc->UpdateHover(dc, me.GetX(), me.GetY(), true, me.LeftIsDown() || me.RightIsDown());
        }
        if (me.LeftIsDown() || me.RightIsDown()) {
            AltWithMouse(me);
            if (me.AltDown() && me.ShiftDown()) {
                doc->Copy(A_DRAGANDDROP);
                Refresh();
            } else if (beyondedge) {
                StartAutoScroll();
            } else {
                DragToHover();
            }
        } else if (panning) {
            wxPoint p = me.GetPosition() - lastmousepos;
            doc->ScrollBy(-p.x, -p.y);
        } else {
            hovered = doc->pendingzoom == 0;  // Zooming waits for the idle processing.
            pressedoncanvas = false;
            doc->EndFoldPeek();  // Released outside of the canvas.
            if (doc->hover != doc->prev && !doc->hover.Thin()) {
                sys->frame->UpdateStatus(doc->hover, false);
            }
        }
        lastmousepos = me.GetPosition();
    }

    // Extends the dragged selection, or moves the target of a ctrl/alt drag, to the hovered
    // cell.
    void DragToHover() {
        if (doc->isctrlshiftdrag != 0) {
            doc->begindrag = doc->hover;
        } else {
            auto before = doc->BeforeSelect();
            if (doc->DragTo(doc->hover)) { doc->RefreshSelect(before); }
        }
        sys->frame->UpdateStatus(doc->selected, true);
    }

    // Dragging beyond this rectangle scrolls. It leaves out a strip along the edges of the
    // canvas, since a maximized window leaves no room beyond them, and overlay scrollbars
    // cover them.
    wxRect AutoScrollFreeRect() const { return GetClientRect().Deflate(8); }

    // Beyond the edge, OnAutoScroll() hovers and drags to the cell nearest to the pointer
    // instead. Hovering what's under the pointer as well would flip the hover shadow between
    // the two on every motion event, repainting large parts of the canvas.
    bool DragsBeyondEdge(const wxMouseEvent &me) const {
        return pressedoncanvas && (me.LeftIsDown() || me.RightIsDown()) &&
               !(me.AltDown() && me.ShiftDown()) &&
               !AutoScrollFreeRect().Contains(me.GetPosition());
    }

    void StartAutoScroll() {
        if (!autoscrolltimer.IsRunning()) { autoscrolltimer.Start(30); }
    }

    // Scrolls by how far the pointer is beyond AutoScrollFreeRect(), and drags the selection
    // to the cell nearest to it in that rectangle.
    void OnAutoScroll(wxTimerEvent &) {
        auto state = wxGetMouseState();
        auto p = ScreenToClient(state.GetPosition());
        auto r = AutoScrollFreeRect();
        auto dx = p.x < r.GetLeft() ? p.x - r.GetLeft() : max(0, p.x - r.GetRight());
        auto dy = p.y < r.GetTop() ? p.y - r.GetTop() : max(0, p.y - r.GetBottom());
        if (!(state.LeftIsDown() || state.RightIsDown())) { pressedoncanvas = false; }
        if (!pressedoncanvas || (dx == 0 && dy == 0)) {
            if (!GetClientRect().Contains(p)) { doc->SetHoverShade(wxRect()); }
            autoscrolltimer.Stop();
            return;
        }
        // Start at a speed of its own, the pointer can't get far beyond a canvas at the edge of
        // the screen, and speed up with the distance from there.
        auto speed = [](int d) { return d == 0 ? 0 : d + (d > 0 ? 8 : -8); };
        doc->ScrollBy(speed(dx), speed(dy));
        // Once scrolled to the end, the edge of the canvas shows the margin around the cells.
        // Stay clear of that, and of the cells' edges, where a thin selection would be hovered.
        auto *root = doc->currentdrawroot;
        if (root != nullptr && root->grid && doc->currentviewscale == 1.0) {
            auto &grid = root->grid;
            wxRect cells = grid->GetRect(doc.get(), Selection(grid, 0, 0, grid->xs, grid->ys));
            cells.Deflate(grid->cell_margin + g_selmargin + 1);
            CalcScrolledPosition(cells.x, cells.y, &cells.x, &cells.y);
            cells.Offset(doc->centerx, doc->centery);
            if (cells.Intersects(r)) { r.Intersect(cells); }
        }
        wxInfoDC dc(this);
        doc->UpdateHover(dc, std::clamp(p.x, r.GetLeft(), r.GetRight()),
                         std::clamp(p.y, r.GetTop(), r.GetBottom()));
        DragToHover();
    }

    void SelectClick(int mx, int my, bool right, int isctrlshift, bool recursive = false) {
        wxInfoDC dc(this);
        if (mx < 0 || my < 0) {
            return;  // for some reason, using just the "menu" key sends a right-click at (-1, -1)
        }
        doc->isctrlshiftdrag = isctrlshift;
        doc->UpdateHover(dc, mx, my);
        auto before = doc->BeforeSelect();
        doc->SelectClick(right, recursive);
        sys->frame->UpdateStatus(doc->selected, true);
        doc->RefreshSelect(before);
    }

    void OnLeftDown(wxMouseEvent &me) {
        doc->FlushPendingZoom();
        AltWithMouse(me);
        #ifndef __WXMSW__
        // seems to not want to give the canvas focus otherwise (thinks its already in focus
        // when its not?)
        if (frame->filter != nullptr) { frame->filter->SetFocus(); }
        #endif
        SetFocus();
        pressedoncanvas = true;
        if (me.ShiftDown()) {
            {
                // Before the selection gets extended.
                wxInfoDC dc(this);
                doc->UpdateHover(dc, me.GetX(), me.GetY());
                doc->KeepFoldSel(me.CmdDown());
            }
            // Shift+click on a fold icon unfolds recursively instead.
            if (doc->hoverfoldicon.IsEmpty() || me.CmdDown() || me.AltDown()) {
                OnMotion(me);
                return;
            }
        }
        SelectClick(me.GetX(), me.GetY(), false,
                    static_cast<int>(me.CmdDown()) + static_cast<int>(me.AltDown()) * 2,
                    me.ShiftDown());
    }

    void OnLeftUp(wxMouseEvent &me) {
        AltWithMouse(me);
        pressedoncanvas = false;
        doc->knobdrag = false;
        doc->EndFoldPeek(true);
        if (me.CmdDown() || me.AltDown()) {
            wxInfoDC dc(this);
            doc->UpdateHover(dc, me.GetX(), me.GetY());
            doc->SelectUp();
            sys->frame->UpdateStatus(doc->selected, true);
            Refresh();
        }
    }

    void OnRightDown(wxMouseEvent &me) {
        doc->FlushPendingZoom();
        AltWithMouse(me);
        SetFocus();
        pressedoncanvas = true;
        SelectClick(me.GetX(), me.GetY(), true, 0);
        lastrmbwaswithctrl = me.CmdDown();
        #ifndef __WXMSW__
        me.Skip();  // otherwise EVT_CONTEXT_MENU won't be triggered?
        #endif
    }

    void OnLeftDoubleClick(wxMouseEvent &me) {
        wxInfoDC dc(this);
        doc->UpdateHover(dc, me.GetX(), me.GetY());
        doc->DoubleClick(me.CmdDown(), me.ShiftDown());
        sys->frame->UpdateStatus(doc->selected, true);
        Refresh();
    }

    void OnKeyDown(wxKeyEvent &ke) {
        lastkeydown = ke.GetKeyCode();
        #ifdef __WXGTK__
            // Char events can't tell CTRL+TAB from CTRL+I (see OnChar()), and letting GTK
            // have it moves the focus away from the canvas.
            if (ke.GetKeyCode() == WXK_TAB && ke.GetModifiers() & wxMOD_CONTROL) {
                sys->frame->SetStatus(doc->Action(ke.ShiftDown() ? A_PREVFILE : A_NEXTFILE));
                return;
            }
        #endif
        // Ctrl over a link shows that a click follows it.
        if (ke.GetKeyCode() == WXK_CONTROL) { doc->HoverUnderPointer(false); }
        #ifdef __WXMAC__
            if (wxAcceleratorEntry entry; FindAcceleratorForKey(ke, entry, nullptr)) {
                wxCommandEvent ce(wxEVT_MENU, entry.GetCommand());
                frame->GetEventHandler()->ProcessEvent(ce);
                return;
            }
        #endif
        ke.Skip();
    }
    // Text size / column width changes made with Shift/Alt+wheel skip relayouting until the
    // modifier is released.
    void OnKeyUp(wxKeyEvent &ke) {
        int code = ke.GetKeyCode();
        if (code == WXK_SHIFT || code == WXK_ALT) { doc->FlushPendingLayout(); }
        if (code == WXK_CONTROL) { doc->HoverUnderPointer(false); }
        ke.Skip();
    }
    void OnKillFocus(wxFocusEvent &fe) {
        if (doc) {
            doc->FlushPendingLayout();
            doc->EndFoldPeek();
        }
        fe.Skip();
    }
    void OnChar(wxKeyEvent &ce) {
        #ifndef __WXMAC__
            // Ctrl with a character arrives as an ASCII control code, e.g. CTRL+H as BACK, CTRL+M
            // as ENTER and CTRL+[ as ESCAPE. Those are only meant if their own keys were pressed.
            if (ce.GetUnicodeKey() < WXK_SPACE && lastkeydown > WXK_SPACE &&
                lastkeydown < WXK_DELETE) {
                ce.Skip();
                return;
            }
            // Without this check, Alt+[Alphanumericals], Alt+Shift+[Alphanumericals] and
            // Alt+[Shift]+cursor (scrolling) don't work. The 128 makes sure unicode entry on e.g.
            // Polish keyboards still works. (on Linux in particular).
            if ((ce.GetModifiers() == wxMOD_ALT || ce.GetModifiers() == (wxMOD_ALT | wxMOD_SHIFT)) &&
                (ce.GetUnicodeKey() < 128)) {
                ce.Skip();
                return;
            }
        #endif

        bool unprocessed = false;
        sys->frame->SetStatus(doc->Key(ce.GetUnicodeKey(), ce.GetKeyCode(), ce.AltDown(),
                                       ce.CmdDown(), ce.ShiftDown(), unprocessed));
        // Typing moves or collapses the text selection.
        sys->frame->UpdateAmountStatus(doc->selected);
        if (unprocessed) { ce.Skip(); }
    }

    // Keeps releasing Alt after using it with the mouse from opening the menu bar, see
    // TSFrame::altwithmouse.
    void AltWithMouse(const wxMouseEvent &me) {
        #ifdef __WXMSW__
            if (me.AltDown()) { frame->altwithmouse = true; }
        #endif
    }

    void OnMouseWheel(wxMouseEvent &me) {
        // Pressing the wheel to pan turns it a little, which would make the view jump.
        if (me.MiddleIsDown()) { return; }
        AltWithMouse(me);
        bool ctrl = me.CmdDown();
        bool fontsize = ctrl && me.ShiftDown() && me.AltDown();
        if (sys->zoomscroll) { ctrl = !ctrl; }
        // A wheel that still turns when the key is released would scroll away from what was zoomed
        // to, so it has to rest first.
        const auto modified = me.AltDown() || ctrl || me.ShiftDown();
        if (modified || (wheelmodified && me.GetTimestamp() - *wheelmodified < 250)) {
            wheelmodified = me.GetTimestamp();
            if (!modified) { return; }
            mousewheelaccum += me.GetWheelRotation();
            int steps = mousewheelaccum / me.GetWheelDelta();
            if (steps == 0) { return; }
            mousewheelaccum -= steps * me.GetWheelDelta();
            if (fontsize) {
                loop(i, abs(steps)) doc->Action(steps > 0 ? A_INCFONTSIZE : A_DECFONTSIZE);
                return;
            }
            // CTRL+ALT+wheel and CTRL+SHIFT+wheel leave sub-grids alone, like CTRL+ALT+PGUP/PGDN
            // and CTRL+SHIFT+PGUP/PGDN.
            sys->frame->SetStatus(doc->Wheel(steps, me.AltDown(), ctrl, me.ShiftDown(),
                                             !me.CmdDown()));
            return;
        }
        wheelmodified.reset();
        if (me.GetWheelAxis() != 0U) {
            CursorScroll(me.GetWheelRotation() * g_scrollratewheel, 0);
        } else {
            CursorScroll(0, -me.GetWheelRotation() * g_scrollratewheel);
        }
    }

    void OnZoomGesture(wxZoomGestureEvent &ge) {
        // A pinch maps to the same hierarchical zoom as Ctrl+mousewheel and the
        // Zoom In / Zoom Out menu items. wxZoomGestureEvent reports a cumulative
        // factor that is 1.0 when the gesture starts, grows as the fingers spread
        // (zoom in) and shrinks as they pinch together (zoom out). We turn that
        // continuous factor into discrete zoom steps each time it crosses a fixed
        // ratio threshold, similar to how mousewheelaccum batches wheel events.
        if (ge.IsGestureStart()) { zoomgesturebase = 1.0; }
        double factor = ge.GetZoomFactor();
        if (factor <= 0.0) { return; }
        const double stepfactor = 1.4;  // pinch ratio required per zoom step
        int steps = 0;
        while (factor / zoomgesturebase >= stepfactor) {
            steps++;
            zoomgesturebase *= stepfactor;
        }
        while (zoomgesturebase / factor >= stepfactor) {
            steps--;
            zoomgesturebase /= stepfactor;
        }
        // Zoom at the fingers: on a touch screen, they don't move the mouse pointer.
        if (steps != 0) {
            sys->frame->SetStatus(
                doc->Wheel(steps, false, true, false, true, ge.GetPosition()));
        }
    }

    void OnSize(wxSizeEvent &se) {
        doc->ResetAnchor();
        doc->UpdateLayout();
        Refresh();
        se.Skip();
    }
    void OnContextMenuClick(wxContextMenuEvent &cme) {
        if (lastrmbwaswithctrl) {
            auto tagmenu = make_unique<wxMenu>();
            doc->RecreateTagMenu(*tagmenu);
            PopupMenu(tagmenu.get());
        } else {
            PopupMenu(frame->editmenupopup);
        }
    }

    // The cells move under a pointer that stays put, so hover what's under it now.
    void CursorScroll(int dx, int dy) {
        doc->FlushPendingZoom();
        doc->ScrollBy(dx, dy);
        doc->HoverUnderPointer();
    }
};
