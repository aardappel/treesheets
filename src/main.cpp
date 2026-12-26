#include "stdafx.h"
#include "textruns.h"
#include "bidi.h"

#if defined(ENABLE_LOBSTER) && (defined(wxHAS_UNIX_DOMAIN_SOCKETS) || defined(__WXMSW__))
    #define TS_AGENT_SERVER 1
#endif

static const auto TS_VERSION = 31;
static const auto g_grid_margin = 1;
static const auto g_cell_margin = 2;
static const auto g_margin_extra = 2;  // TODO, could make this configurable: 0/2/4/6
static const auto g_usergridouterspacing_default = 3;
static const auto g_line_width = 1;
static const auto g_selmargin = 2;
static const auto g_scrollratecursor = 240;  // FIXME: must be configurable
static const auto g_scrollratewheel = 2;  // relative to 1 step on a fixed wheel usually being 120
static const auto g_max_launches = 20;
static const auto g_max_grid_cells = 4 * 1024 * 1024;
static const auto g_max_depth = 500;  // of nested grids when loading, else the stack could overflow
static const auto g_max_formula_depth = 100;  // of nesting in formulas and between them, likewise
static const auto g_min_image_scale = 1.0 / 16;  // an image drawn at most 16x its pixel size
static const auto g_max_image_scale = 100.0;
static const auto g_min_colwidth = 5;
static const auto g_max_grid_outer_spacing = 32;
static const auto g_mintextsize_delta = 8;
static const auto g_maxtextsize_delta = 32;
static const auto g_min_deftextsize = 10;
static const auto g_max_deftextsize = 20;
static const auto CUSTOMCOLORIDX = 0;
static const auto TS_SELECTION_MASK = 0x80;
static const auto g_bordercolor_default = 0xA0A0A0;
static const auto g_cellcolor_default = 0xFFFFFFU;
static const auto g_textcolor_default = 0x000000U;
static const auto g_tagtextcolor_default = 0xFF0000;
static const std::array<uint, 42> celltextcolors = {
    0xFFFFFF,  // CUSTOM COLOR!
    0xFFFFFF, 0x000000, 0x202020, 0x404040, 0x606060, 0x808080, 0xA0A0A0, 0xC0C0C0, 0xD0D0D0,
    0xE0E0E0, 0xE8E8E8, 0x000080, 0x0000FF, 0x8080FF, 0xC0C0FF, 0xC0C0E0, 0x008000, 0x00FF00,
    0x80FF80, 0xC0FFC0, 0xC0E0C0, 0x800000, 0xFF0000, 0xFF8080, 0xFFC0C0, 0xE0C0C0, 0x800080,
    0xFF00FF, 0xFF80FF, 0xFFC0FF, 0xE0C0E0, 0x008080, 0x00FFFF, 0x80FFFF, 0xC0FFFF, 0xC0E0E0,
    0x808000, 0xFFFF00, 0xFFFF80, 0xFFFFC0, 0xE0E0C0,
};

#if wxUSE_GUI
    static const std::map<char, wxBitmapType> imagetypes = {{'I', wxBITMAP_TYPE_PNG},
                                                            {'J', wxBITMAP_TYPE_JPEG}};
#endif

static auto g_deftextsize_default = 12;
static auto g_deftextsize = g_deftextsize_default;
static int g_mintextsize() { return g_deftextsize - g_mintextsize_delta; }
static int g_maxtextsize() { return g_deftextsize + g_maxtextsize_delta; }

enum { TS_TEXT = 0, TS_GRID = 1, TS_BOTH = 2, TS_NEITHER = 3 };

enum {
    A_SAVEALL = 500,
    A_SETPASSWORD,
    A_COLLAPSE,
    A_ENTERGRID,
    A_ENTERGRIDN,
    A_CLRVIEW,
    A_MARKDATA,
    A_MARKVIEWH,
    A_MARKVIEWV,
    A_MARKCODE,
    A_MARKFORMULA,
    A_IMAGE,
    A_EXPIMAGE,
    A_EXPSVG,
    #ifdef ENABLE_WXPDFDOC
        A_EXPPDF,
    #endif
    A_EXPXML,
    A_EXPHTMLT,
    A_EXPHTMLTI,
    A_EXPHTMLTE,
    A_EXPHTMLO,
    A_EXPHTMLB,
    A_EXPTEXT,
    A_ZOOMIN,
    A_ZOOMOUT,
    A_INCFONTSIZE,
    A_DECFONTSIZE,
    A_RESETFONTSIZE,
    A_TRANSPOSE,
    A_DELETE,
    A_BACKSPACE,
    A_DELETE_WORD,
    A_BACKSPACE_WORD,
    A_DELGRID,
    A_LEFT,
    A_RIGHT,
    A_UP,
    A_DOWN,
    A_MLEFT,
    A_MRIGHT,
    A_MUP,
    A_MDOWN,
    A_SLEFT,
    A_SRIGHT,
    A_SUP,
    A_SDOWN,
    A_ALEFT,
    A_ARIGHT,
    A_AUP,
    A_ADOWN,
    A_SCLEFT,
    A_SCRIGHT,
    A_SCUP,
    A_SCDOWN,
    A_IMPXML,
    A_IMPXMLA,
    A_IMPTXTI,
    A_IMPTXTC,
    A_IMPTXTS,
    A_IMPTXTT,
    A_TUTORIALWEBPAGE,
    A_CHECKUPDATES,
    #ifdef ENABLE_LOBSTER
        A_SCRIPTREFERENCE,
    #endif
    A_MARKVARD,
    A_MARKVARU,
    A_SHOWSBAR,
    A_SHOWTBAR,
    A_BOTTOMTABS,
    A_HOME,
    A_END,
    A_CHOME,
    A_CEND,
    A_PAGESETUP,
    A_PRINTSCALE,
    A_NEXT,
    A_PREV,
    A_TT,
    A_TOGGLECHECK,
    A_SEARCH,
    A_RESTRICTVIEW,
    A_CASESENSITIVESEARCH,
    A_CLEARSEARCH,
    A_CLEARREPLACE,
    A_REPLACE,
    A_FORMULABAR,
    A_REPLACEONCE,
    A_REPLACEONCEJ,
    A_REPLACEALL,
    A_CANCELEDIT,
    A_BROWSE,
    A_ENTERCELL,
    A_ENTERCELL_JUMPTOSTART,
    A_ENTERCELL_JUMPTOEND,
    A_SPLITCELL,
    A_PROGRESSCELL,  // see
                     // https://github.com/aardappel/treesheets/issues/139#issuecomment-544167524
    A_CELLCOLOR,
    A_TEXTCOLOR,
    A_BORDCOLOR,
    A_INCSIZE,
    A_DECSIZE,
    A_INCWIDTH,
    A_DECWIDTH,
    A_LINK,
    A_LINKREV,
    A_LINKIMG,
    A_LINKIMGREV,
    A_SEARCHNEXT,
    A_SEARCHPREV,
    A_COLORS,
    A_COLCELL,
    A_SORT,
    A_MAKEBAKS,
    A_TOTRAY,
    A_AUTOSAVE,
    A_SAVEDISMISS,
    A_FULLSCREEN,
    A_SCALED,
    A_SCOLS,
    A_SROWS,
    A_SHOME,
    A_SEND,
    A_BORD0,
    A_BORD1,
    A_BORD2,
    A_BORD3,
    A_BORD4,
    A_BORD5,
    A_HSWAP,
    A_TEXTGRID,
    A_TAGADD,
    A_TAGREMOVE,
    A_WRAP,
    A_HIFY,
    A_FLATTEN,
    A_BROWSEF,
    A_HYPERLINK,
    A_ROUND0,
    A_ROUND1,
    A_ROUND2,
    A_ROUND3,
    A_ROUND4,
    A_ROUND5,
    A_ROUND6,
    A_FILTER5,
    A_FILTER10,
    A_FILTER20,
    A_FILTER50,
    A_FILTERM,
    A_FILTERL,
    A_FILTERS,
    A_FILTEROFF,
    A_FILTERNOTE,
    A_FILTERBYTAGS,
    A_FILTERBYCELLBG,
    A_FILTERBYSTYLE,
    A_FILTERBYTEXT,
    A_FILTERMATCHNEXT,
    A_FILTERSHOWROWS,
    A_FILTERSHOWSUBGRIDS,
    A_FILTERUNION,
    A_FILTERRANGE,
    A_FASTRENDER,
    A_INVERTRENDER,
    A_INNERBORDERCOLOR,
    A_EXPCSV,
    A_EXPTSV,
    A_PASTESTYLE,
    A_PASTENOSTYLE,
    A_PASTETEXT,
    A_PASTETSV,
    A_PREVFILE,
    A_NEXTFILE,
    A_IMAGER,
    A_INCWIDTHNH,
    A_DECWIDTHNH,
    A_INCSIZENH,
    A_DECSIZENH,
    A_ZOOMSCR,
    A_V_GS,
    A_V_BS,
    A_V_LS,
    A_H_GS,
    A_H_BS,
    A_H_LS,
    A_GS,
    A_BS,
    A_LS,
    A_RESETSIZE,
    A_RESETWIDTH,
    A_RESETSTYLE,
    A_RESETCOLOR,
    A_LASTCELLCOLOR,
    A_LASTTEXTCOLOR,
    A_LASTBORDCOLOR,
    A_LASTIMAGE,
    A_OPENCELLCOLOR,
    A_OPENTEXTCOLOR,
    A_OPENBORDCOLOR,
    A_OPENIMGDROPDOWN,
    A_DDIMAGE,
    A_MINCLOSE,
    A_SINGLETRAY,
    A_STARTMINIMIZED,
    A_GLOBALKEY,
    A_CENTERED,
    A_SHRINKTEXT,
    A_SORTD,
    A_FOLD,
    A_FOLDALL,
    A_UNFOLDALL,
    A_IMAGESCP,
    A_IMAGESCW,
    A_IMAGESCF,
    A_IMAGESCN,
    A_IMAGESVA,
    A_IMAGECOPY,
    A_SAVE_AS_JPEG,
    A_SAVE_AS_PNG,
    A_HELP_OP_REF,
    A_FSWATCH,
    A_DEFBGCOL,
    A_RESETPERSPECTIVE,
    A_THINSELC,
    A_HOVERZOOM,
    A_HOVERSHADOW,
    A_COPYCT,
    A_COPYBM,
    A_COPYSVG,
    A_COPYWI,
    A_FLATCOPY,
    A_MINISIZE,
    A_CUSTKEY,
    A_SETLANG,
    A_AUTOEXPORT_HTML_NONE,
    A_AUTOEXPORT_HTML_WITH_IMAGES,
    A_AUTOEXPORT_HTML_WITHOUT_IMAGES,
    A_AUTOEXPORT_PDF,
    A_DEFAULTIMAGE_PNG,
    A_DEFAULTIMAGE_JPEG,
    A_DRAGANDDROP,
    A_DEFAULTMAXCOLWIDTH,
    #ifdef ENABLE_LOBSTER
        A_RUNSCRIPT,
        A_RUNSCRIPTCODE,
        A_ADDSCRIPT,
        A_DETSCRIPT,
        A_AGENTSERVER,
    #endif
    A_SET_FIXED_FONT,
    A_EDITNOTE,
    A_ALIGNAUTO,
    A_ALIGNLEFT,
    A_ALIGNCENTER,
    A_ALIGNRIGHT,
    A_HELP_EXAMPLES,
    A_VALIGNAUTO,
    A_ALIGNTOP,
    A_ALIGNMIDDLE,
    A_ALIGNBOTTOM,
    A_OPENTEMPLATE,
    A_ADDTEMPLATE,
    A_ADDCURTEMPLATE,
    A_DETTEMPLATE,
    A_INDENT,
    A_OUTDENT,
    A_NOP,
    A_TAGSET = 1000,  // and all values from here on
    #ifdef ENABLE_LOBSTER
        A_SCRIPT = 2000,  // and all values from here on
    #endif
    A_TEMPLATE = 3000,  // and all values from here on
    A_MAXACTION = 4000
};

enum {
    STYLE_BOLD = 1,
    STYLE_ITALIC = 2,
    STYLE_FIXED = 4,
    STYLE_UNDERLINE = 8,
    STYLE_STRIKETHRU = 16
};

// Horizontal alignment of a cell's text. Automatic aligns right-to-left text (e.g. Arabic or
// Hebrew) right and everything else left, by the direction of the first strong character.
enum { TEXTALIGN_AUTO = 0, TEXTALIGN_LEFT, TEXTALIGN_CENTER, TEXTALIGN_RIGHT };

// Vertical alignment of a cell's content (text and grid) in the height of its row. Automatic is
// top, except for cells without a grid in line style, which are centered.
enum { VERTALIGN_AUTO = 0, VERTALIGN_TOP, VERTALIGN_MIDDLE, VERTALIGN_BOTTOM };

// Flag in the saved color of a text run: it has its own color instead of the cell's text color.
static const uint TS_RUN_HASCOLOR = 0x1000000;

enum { TEXT_SPACE = 3, TEXT_SEP = 2, TEXT_CHAR = 1 };

// How a grid pasted into another grid makes room there, see Grid::MergeWithParent.
enum { PASTE_FIT = 0, PASTE_INSERTROWS, PASTE_INSERTCOLUMNS };

#include "aggregate.h"

// Files compiled into the executable by cmake/EmbedFiles.cmake, named by their relative path.
struct EmbeddedFile {
    const char *name;
    const unsigned char *data;
    size_t size;
};

#if wxUSE_GUI
    #include "embedded_examples.h"
    #include "embedded_images.h"
    #include "embedded_translations.h"
    #ifdef TREESHEETS_EMBED_WXTRANSLATIONS
        #include "embedded_wxtranslations.h"
    #endif
#else
    #include "embedded_tutorials.h"
#endif

#ifdef ENABLE_LOBSTER
    #include "embedded_lobster.h"
    #include "script_interface.h"

    using namespace script;

#endif

struct treesheets {
    #ifdef ENABLE_LOBSTER
        struct TreeSheetsScriptImpl;
    #endif

    struct Image;
    struct Text;
    struct Cell;
    struct Grid;
    struct Selection;
    struct Hit;
    struct Sheet;
    struct Document;
    struct Evaluator;

    struct Shared;
    struct System;
    struct TSCanvas;
    struct TSFrame;
    struct TSApp;

    #if wxUSE_GUI
        static inline unique_ptr<System> sys = nullptr;
    #else
        static inline unique_ptr<Shared> sys = nullptr;
    #endif

    #ifdef ENABLE_LOBSTER
        #include "treesheets_impl.h"
    #endif

    #include "drawing.h"
    #include "image.h"
    #include "text.h"
    #include "cell.h"
    #include "grid.h"
    #include "selection.h"
    #include "encryption.h"
    #include "evaluator.h"
    #include "sheet.h"

    // Without the GUI, the cells are a library for other frontends (see core.h).
    #if wxUSE_GUI
        #include "document.h"

        #include "system.h"

        #include "wxtools.h"
        #include "tscanvas.h"
        #include "commands.h"
        #include "tsframe.h"
        #ifdef TS_AGENT_SERVER
            #include "agent_server.h"
        #endif
        #include "tsapp.h"
    #else
        #include "core.h"
    #endif
};

#ifdef ENABLE_LOBSTER
    treesheets::TreeSheetsScriptImpl treesheets::tssi;
#endif

#if wxUSE_GUI
    wxIMPLEMENT_APP(treesheets::TSApp);
#else
    #include "capi.h"
#endif
