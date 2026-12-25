#include "ui/OpenGLSupport.hpp"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <GL/gl.h>

#include <cstdio>

bool hasModernOpenGL()
{
    // OpenGL only answers with a context, and a context needs a window. This one is never shown.
    const HWND window =
        CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    if (!window)
        return false;
    const HDC             device = GetDC(window);
    PIXELFORMATDESCRIPTOR format{};
    format.nSize      = sizeof(format);
    format.nVersion   = 1;
    format.dwFlags    = PFD_SUPPORT_OPENGL | PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;

    int       major = 0, minor = 0;
    const int chosen = ChoosePixelFormat(device, &format);
    if (chosen != 0 && SetPixelFormat(device, chosen, &format))
    {
        const HDC   oldDevice  = wglGetCurrentDC();
        const HGLRC oldContext = wglGetCurrentContext();
        const HGLRC context    = wglCreateContext(device);
        if (context && wglMakeCurrent(device, context))
        {
            // Without a graphics driver Windows answers with its own "1.1.0".
            const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
            if (!version || sscanf_s(version, "%d.%d", &major, &minor) != 2)
                major = 0;
            wglMakeCurrent(oldDevice, oldContext);
        }
        if (context)
            wglDeleteContext(context);
    }
    ReleaseDC(window, device);
    DestroyWindow(window);
    return major > 3 || (major == 3 && minor >= 2);
}

#else

bool hasModernOpenGL() { return true; }

#endif
