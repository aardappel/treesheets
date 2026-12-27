#pragma once

#ifdef _WIN32
    #define _CRT_SECURE_NO_WARNINGS
    #define _SCL_SECURE_NO_WARNINGS
#endif

#include <ctype.h>
#include <wx/base64.h>
#include <wx/confbase.h>
#include <wx/config.h>
#include <wx/datstrm.h>
#include <wx/dir.h>
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/mstream.h>
#include <wx/stdpaths.h>
#include <wx/tokenzr.h>
#include <wx/translation.h>
#include <wx/txtstrm.h>
#include <wx/wfstream.h>
#include <wx/wx.h>
#include <wx/zstream.h>

#ifdef _WIN32
    #include <wx/msw/wrapwin.h>  // windows.h, which wx's GUI would include
    #include <winuser.h>
    #include <bcrypt.h>
    #include <imm.h>
    #include <wx/msw/dc.h>
    #include <wx/msw/regconf.h>
    // Of appmodel.h, whose PACKAGE_VERSION clashes with ours
    extern "C" LONG WINAPI GetCurrentPackageFullName(UINT32 *length, PWSTR name);
#else
    #include <fcntl.h>
    #include <sys/file.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

#if defined(__WXGTK3__) && defined(TREESHEETS_USE_PANGO)
    #include <gdk/gdk.h>
    #include <gtk/gtk.h>
    #include <pango/pangocairo.h>
    #include <wx/fontutil.h>
#endif

// Without the GUI (wxUSE_GUI=0), only the cells are compiled, to check that they do without it.
#if wxUSE_GUI
    #include <wx/aboutdlg.h>
    #include <wx/aui/aui.h>
    #include <wx/aui/serializer.h>
    #include <wx/bmpbndl.h>
    #include <wx/clipbrd.h>
    #include <wx/clrpicker.h>
    #include <wx/colordlg.h>
    #include <wx/datectrl.h>
    #include <wx/dcbuffer.h>
    #include <wx/dcgraph.h>
    #include <wx/dcsvg.h>
    #include <wx/display.h>
    #include <wx/dnd.h>
    #include <wx/docview.h>
    #include <wx/fontdlg.h>
    #include <wx/fswatcher.h>
    #include <wx/ipc.h>
    #include <wx/notebook.h>
    #include <wx/numdlg.h>
    #include <wx/odcombo.h>
    #include <wx/print.h>
    #include <wx/printdlg.h>
    #include <wx/sizer.h>
    #include <wx/snglinst.h>
    #include <wx/socket.h>
    #include <wx/spinctrl.h>
    #include <wx/srchctrl.h>
    #include <wx/sysopt.h>
    #include <wx/taskbar.h>
    #include <wx/textcompleter.h>
    #include <wx/timectrl.h>
    #include <wx/treelist.h>
    #include <wx/uilocale.h>
    #include <wx/webrequest.h>
    #include <wx/xml/xml.h>
#endif

#include "monocypher.h"
#include "linebreak.h"
extern "C" {
    #include "eastasianwidthdef.h"
}

#ifdef ENABLE_WXPDFDOC
    #include "wx/pdfdc.h"
    #include "wx/pdfform.h"
    #include "wx/pdffontmanager.h"
    #include "wx/pdfprint.h"
#endif

#include <algorithm>
#include <array>
#include <bitset>
#include <clocale>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <future>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <numeric>
#include <queue>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__WXMAC__) && wxUSE_GUI
    #include <mach-o/dyld.h>
    #include "macos.h"
#endif

using namespace std;

#ifdef ENABLE_LOBSTER
    #include <charconv>
    #include <span>
    #include "lobster/tools.h"
    #include "lobster/string_tools.h"
    #include "lobster/platform.h"
#endif

#include "tools.h"