// A picture of one of the app's own windows, taken with the system's own calls (no screenshot
// tool). Windows and Linux here; macOS in WindowCapture_mac.mm.
#include "ScreenTools.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #ifndef PW_RENDERFULLCONTENT
  #define PW_RENDERFULLCONTENT 0x00000002
 #endif
#elif JUCE_LINUX || JUCE_BSD
 #include <X11/Xlib.h>
 #include <X11/Xutil.h>
 #include <dlfcn.h>
#endif

namespace ScreenTools
{
#if JUCE_WINDOWS
juce::Image grabWindow (juce::Component& window, juce::String& error)
{
    auto* peer = window.getPeer();
    auto hwnd = peer != nullptr ? (HWND) peer->getNativeHandle() : nullptr;
    RECT r {};
    if (hwnd == nullptr || ! GetClientRect (hwnd, &r) || r.right <= 0 || r.bottom <= 0)
    {
        error = "The plugin's window isn't open.";
        return {};
    }
    const int w = r.right, h = r.bottom;
    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;   // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    auto screen = GetDC (nullptr);
    auto dc = CreateCompatibleDC (screen);
    auto bitmap = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    juce::Image image;
    if (bitmap != nullptr && bits != nullptr)
    {
        auto old = SelectObject (dc, bitmap);
        // PW_RENDERFULLCONTENT also gets what the graphics card draws (Superior Drummer 3 and
        // most plugins), which a plain copy of the screen shows black.
        if (PrintWindow (hwnd, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT))
        {
            GdiFlush();
            image = juce::Image (juce::Image::RGB, w, h, false);
            juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
            const auto* in = static_cast<const juce::uint8*> (bits);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto* p = in + ((size_t) y * (size_t) w + (size_t) x) * 4;   // B, G, R, unused
                    out.setPixelColour (x, y, juce::Colour (p[2], p[1], p[0]));
                }
        }
        SelectObject (dc, old);
    }
    if (bitmap != nullptr)
        DeleteObject (bitmap);
    DeleteDC (dc);
    ReleaseDC (nullptr, screen);
    if (! image.isValid())
        error = "Windows couldn't take a picture of the plugin's window.";
    return image;
}

#elif JUCE_LINUX || JUCE_BSD
namespace
{
int ignoreXError (Display*, XErrorEvent*) { return 0; }
} // namespace

juce::Image grabWindow (juce::Component& window, juce::String& error)
{
    // JUCE draws through X11 (XWayland on Wayland), and the plugin's editor (yabridge's too) sits
    // inside its window, so X11 hands over the window's picture directly. libX11 is opened at run
    // time, as JUCE itself does.
    error = "Couldn't take a picture of the plugin's window.";
    auto* peer = window.getPeer();
    const auto id = peer != nullptr ? (Window) (juce::pointer_sized_uint) peer->getNativeHandle() : (Window) 0;
    if (id == 0)
        return {};
    static void* lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (lib == nullptr)
        return {};
    auto openDisplay = (Display* (*) (const char*)) dlsym (lib, "XOpenDisplay");
    auto closeDisplay = (int (*) (Display*)) dlsym (lib, "XCloseDisplay");
    auto attributes = (Status (*) (Display*, Window, XWindowAttributes*)) dlsym (lib, "XGetWindowAttributes");
    auto translate = (Bool (*) (Display*, Window, Window, int, int, int*, int*, Window*)) dlsym (lib, "XTranslateCoordinates");
    auto getImage = (XImage* (*) (Display*, Drawable, int, int, unsigned, unsigned, unsigned long, int)) dlsym (lib, "XGetImage");
    auto setHandler = (XErrorHandler (*) (XErrorHandler)) dlsym (lib, "XSetErrorHandler");
    auto sync = (int (*) (Display*, Bool)) dlsym (lib, "XSync");
    if (! openDisplay || ! closeDisplay || ! attributes || ! translate || ! getImage || ! setHandler || ! sync)
        return {};
    auto* display = openDisplay (nullptr);
    if (display == nullptr)
        return {};

    juce::Image image;
    // A failed request must not end the app (Xlib's own handler exits).
    const auto previous = setHandler (ignoreXError);
    XWindowAttributes a {};
    if (attributes (display, id, &a) && a.map_state == IsViewable && a.width > 0 && a.height > 0)
    {
        // Only the part on the screen can be read.
        int x = 0, y = 0;
        Window child = 0;
        XWindowAttributes root {};
        if (translate (display, id, a.root, 0, 0, &x, &y, &child) && attributes (display, a.root, &root))
        {
            const auto onScreen = juce::Rectangle<int> (x, y, a.width, a.height)
                                      .getIntersection ({ 0, 0, root.width, root.height }) - juce::Point<int> (x, y);
            if (! onScreen.isEmpty())
                if (auto* xi = getImage (display, id, onScreen.getX(), onScreen.getY(), (unsigned) onScreen.getWidth(),
                                         (unsigned) onScreen.getHeight(), AllPlanes, ZPixmap))
                {
                    auto shift = [] (unsigned long mask)
                    {
                        int s = 0;
                        while (mask != 0 && (mask & 1) == 0) { mask >>= 1; ++s; }
                        return std::pair<int, unsigned long> (s, mask);
                    };
                    const auto [rs, rm] = shift (xi->red_mask);
                    const auto [gs, gm] = shift (xi->green_mask);
                    const auto [bs, bm] = shift (xi->blue_mask);
                    auto level = [] (unsigned long pixel, int s, unsigned long m)
                    {
                        return (juce::uint8) (m == 0 ? 0 : ((pixel >> s) & m) * 255 / m);
                    };
                    image = juce::Image (juce::Image::RGB, xi->width, xi->height, false);
                    juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
                    for (int py = 0; py < xi->height; ++py)
                        for (int px = 0; px < xi->width; ++px)
                        {
                            const auto pixel = XGetPixel (xi, px, py);
                            out.setPixelColour (px, py, juce::Colour (level (pixel, rs, rm), level (pixel, gs, gm),
                                                                      level (pixel, bs, bm)));
                        }
                    XDestroyImage (xi);
                }
        }
    }
    sync (display, False);
    setHandler (previous);
    closeDisplay (display);
    if (image.isValid())
        error = {};
    return image;
}

#elif ! JUCE_MAC
juce::Image grabWindow (juce::Component&, juce::String& error)
{
    error = "Not available here.";
    return {};
}
#endif
} // namespace ScreenTools
