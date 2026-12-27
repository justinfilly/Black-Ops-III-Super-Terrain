// A few Qt calls the MTPlugins UI API does not wrap: style sheets, a picture in a label, a widget's size and where the
// cursor is inside it. Found in Radiant's own Qt 5 DLLs by their exported names, the way MTPlugins' RadiantPlus does.
// Every one is optional: when a name is missing the panel keeps its plain look and the graph shows no canvas.
// Included by SuperTerrain.cpp inside its namespace.

namespace qx
{
    struct QPointRaw { int x, y; };
    struct Fns
    {
        void* (*stringCtor)(void* qs, const char* utf8) = nullptr;
        void  (*stringDtor)(void* qs) = nullptr;
        void  (*setStyleSheet)(void* w, const void* qs) = nullptr;
        void  (*setObjectName)(void* o, const void* qs) = nullptr;
        void  (*setAttribute)(void* w, int attr, bool on) = nullptr;
        int   (*width)(const void* w) = nullptr;
        int   (*height)(const void* w) = nullptr;
        QPointRaw* (*mapFromGlobal)(const void* w, QPointRaw* ret, const QPointRaw* pos) = nullptr;
        void  (*labelSetPixmap)(void* label, const void* pixmap) = nullptr;
        void* (*imageCtor)(void* img, const unsigned char* data, int w, int h, int bytesPerLine, int format, void* cleanup, void* info) = nullptr;
        void* (*imageCopy)(const void* img, void* out, int x, int y, int w, int h) = nullptr;
        void  (*imageDtor)(void* img) = nullptr;
        void* (*pixmapFromImage)(void* pixmap, const void* image, int flags) = nullptr;
        void  (*pixmapDtor)(void* pixmap) = nullptr;
        void* (*verticalScrollBar)(const void* area) = nullptr;
    } f;
    bool tried = false, styles = false, pictures = false;

#ifdef _WIN32
    template <class T> void Get(T& fn, HMODULE m, const char* name) { fn = m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr; }
#endif
    void Init()
    {
        if (tried) return; tried = true;
#ifdef _WIN32
        HMODULE w = GetModuleHandleW(L"Qt5Widgets64r.dll"), g = GetModuleHandleW(L"Qt5Gui64r.dll"), c = GetModuleHandleW(L"Qt5Core64r.dll");
        Get(f.stringCtor, c, "??0QString@@QEAA@PEBD@Z"); Get(f.stringDtor, c, "??1QString@@QEAA@XZ");
        Get(f.setObjectName, c, "?setObjectName@QObject@@QEAAXAEBVQString@@@Z");
        Get(f.setStyleSheet, w, "?setStyleSheet@QWidget@@QEAAXAEBVQString@@@Z");
        Get(f.setAttribute, w, "?setAttribute@QWidget@@QEAAXW4WidgetAttribute@Qt@@_N@Z");
        Get(f.width, w, "?width@QWidget@@QEBAHXZ"); Get(f.height, w, "?height@QWidget@@QEBAHXZ");
        Get(f.mapFromGlobal, w, "?mapFromGlobal@QWidget@@QEBA?AVQPoint@@AEBV2@@Z");
        Get(f.labelSetPixmap, w, "?setPixmap@QLabel@@QEAAXAEBVQPixmap@@@Z");
        Get(f.imageCtor, g, "??0QImage@@QEAA@PEBEHHHW4Format@0@P6AXPEAX@Z2@Z");
        Get(f.imageCopy, g, "?copy@QImage@@QEBA?AV1@HHHH@Z");
        Get(f.imageDtor, g, "??1QImage@@UEAA@XZ");
        Get(f.pixmapFromImage, g, "?fromImage@QPixmap@@SA?AV1@AEBVQImage@@V?$QFlags@W4ImageConversionFlag@Qt@@@@@Z");
        Get(f.pixmapDtor, g, "??1QPixmap@@UEAA@XZ");
        Get(f.verticalScrollBar, w, "?verticalScrollBar@QAbstractScrollArea@@QEBAPEAVQScrollBar@@XZ");
#endif
        styles = f.stringCtor && f.stringDtor && f.setStyleSheet && f.setObjectName && f.setAttribute;
        pictures = f.stringCtor && f.width && f.height && f.mapFromGlobal && f.labelSetPixmap && f.imageCtor && f.imageCopy && f.imageDtor && f.pixmapFromImage && f.pixmapDtor;
        rp::Log("Qt extras: styles %s, canvas %s", styles ? "on" : "off", pictures ? "on" : "off");
    }
    struct QStr { alignas(16) char b[16]; QStr(const char* s) { f.stringCtor(b, s); } ~QStr() { f.stringDtor(b); } };

    // style sheet for one widget. name scopes it with #name so the children keep Radiant's look
    void Style(ModToolsWidget w, const char* name, const char* css, bool ownBackground = false)
    {
        Init(); if (!styles || !w) return;
        if (name) { QStr n(name); f.setObjectName(w, n.b); }
        if (ownBackground) f.setAttribute(w, 93 /* Qt::WA_StyledBackground */, true);
        QStr s(css); f.setStyleSheet(w, s.b);
    }
    ModToolsWidget VerticalBar(ModToolsWidget area) { Init(); return f.verticalScrollBar && area ? f.verticalScrollBar(area) : nullptr; }
    bool Size(ModToolsWidget w, int& width, int& height) { Init(); if (!pictures || !w) return false; width = f.width(w); height = f.height(w); return width > 0 && height > 0; }
    // the cursor, in the widget's own pixels
    bool Cursor(ModToolsWidget w, int& x, int& y)
    {
        Init(); if (!pictures || !w) return false;
        POINT p{}; GetCursorPos(&p); QPointRaw g{ int(p.x), int(p.y) }, l{}; f.mapFromGlobal(w, &l, &g); x = l.x; y = l.y; return true;
    }
    // 0xAARRGGBB pixels into a label. The pixmap gets its own copy, so the buffer can go afterwards
    bool Show(ModToolsWidget label, const uint32_t* px, int w, int h)
    {
        Init(); if (!pictures || !label || w <= 0 || h <= 0) return false;
        alignas(16) char img[64], owned[64], pix[64];
        f.imageCtor(img, reinterpret_cast<const unsigned char*>(px), w, h, w * 4, 4 /* QImage::Format_RGB32 */, nullptr, nullptr);
        f.imageCopy(img, owned, 0, 0, w, h); f.pixmapFromImage(pix, owned, 0); f.labelSetPixmap(label, pix);
        f.pixmapDtor(pix); f.imageDtor(owned); f.imageDtor(img); return true;
    }

    // ---- the look of the panels
    const char* kCardCss = "#stCard { border: 1px solid #56657a; border-radius: 5px; background-color: rgba(255,255,255,10); margin-top: 2px; }";
    const char* kHeadCss = "#stHead { background-color: #3d5370; color: #f2f5f9; font-weight: bold; padding: 4px 7px; border-radius: 3px; }";
    const char* kSubCss = "#stSub { color: #b9c7da; font-weight: bold; border-bottom: 1px solid #56657a; padding: 2px 0px; }";
}
