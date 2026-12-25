#include "glx_window.hpp"
#include <GL/glx.h>
#include <atomic>
#include <cstdio>
#include <format>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string_view>

namespace skin {
namespace {
std::mutex registry;
std::map<Display *, std::atomic<unsigned> *> displays;
XErrorHandler previous{};

int report(Display *display, XErrorEvent *event) {
    {
        std::lock_guard lock(registry);
        if (auto it = displays.find(display); it != displays.end()) {
            unsigned clear = 0;
            unsigned code = unsigned(event->error_code) << 24 |
                            unsigned(event->request_code) << 16 | event->minor_code;
            it->second->compare_exchange_strong(clear, code);
            return 0;
        }
    }
    return previous(display, event);
}

void require(bool ok, const char *message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

bool supports(std::string_view list, std::string_view name) {
    while (!list.empty()) {
        auto end = list.find(' ');
        if (list.substr(0, end) == name) {
            return true;
        }
        if (end == list.npos) {
            break;
        }
        list.remove_prefix(end + 1);
    }
    return false;
}

GLXFBConfig configuration(Display *display, int screen, VisualID visual) {
    const int attributes[] = {GLX_X_RENDERABLE,
                              True,
                              GLX_DRAWABLE_TYPE,
                              GLX_WINDOW_BIT,
                              GLX_RENDER_TYPE,
                              GLX_RGBA_BIT,
                              GLX_DOUBLEBUFFER,
                              True,
                              GLX_RED_SIZE,
                              8,
                              GLX_GREEN_SIZE,
                              8,
                              GLX_BLUE_SIZE,
                              8,
                              None};
    int count{};
    std::unique_ptr<GLXFBConfig, decltype(&XFree)> configs(
        glXChooseFBConfig(display, screen, attributes, &count), XFree);
    for (int i = 0; configs && i < count; ++i) {
        auto config = configs.get()[i];
        int id{}, buffers{};
        if (!glXGetFBConfigAttrib(display, config, GLX_VISUAL_ID, &id) && VisualID(id) == visual &&
            !glXGetFBConfigAttrib(display, config, GLX_SAMPLE_BUFFERS, &buffers) && !buffers) {
            return config;
        }
    }
    throw std::runtime_error("No double-buffered GLX configuration for window visual");
}

template <class T> T function(const char *name) {
    auto proc = glXGetProcAddress(reinterpret_cast<const GLubyte *>(name));
    require(proc, "Missing GLX function");
    return reinterpret_cast<T>(proc);
}
} // namespace

void initializeX11() {
    static std::once_flag once;
    std::call_once(once, [] {
        XInitThreads();
        previous = XSetErrorHandler(report);
    });
}

Display *RenderConnection::open(uint32_t id) {
    window = id;
    display = XOpenDisplay(nullptr);
    require(display, "X11 display unavailable");
    {
        std::lock_guard lock(registry);
        displays.insert_or_assign(display, &failure);
    }
    XSelectInput(display, window, StructureNotifyMask);
    return display;
}

RenderConnection::~RenderConnection() {
    if (!display) {
        return;
    }

    XCloseDisplay(display);
    std::lock_guard lock(registry);
    auto entry = displays.find(display);
    if (entry != displays.end() && entry->second == &failure) {
        displays.erase(entry);
    }
}

void RenderConnection::check() const {
    if (!display) {
        return;
    }
    // A direct swap may never read the X socket. Drain pending notifications
    // without a synchronous round trip on every frame.
    XEvent event{};
    while (XCheckWindowEvent(display, window, StructureNotifyMask, &event)) {
        require(event.type != DestroyNotify, "Gameplay window destroyed");
    }
    if (auto code = failure.load()) {
        throw std::runtime_error(std::format("X11 error {} on request {}.{}", code >> 24,
                                             (code >> 16) & 255, code & 65535));
    }
}

struct GlxWindow::State {
    RenderConnection connection;
    Display *display{};
    GLXWindow drawable{};
    GLXContext context{};

    ~State() {
        if (!display) {
            return;
        }

        if (context) {
            if (glXGetCurrentContext() == context) {
                glXMakeContextCurrent(display, None, None, nullptr);
            }
            glXDestroyContext(display, context);
        }

        if (drawable) {
            glXDestroyWindow(display, drawable);
        }
    }

    void open(uint32_t window, bool sync) {
        display = connection.open(window);
        XWindowAttributes attr{};
        require(XGetWindowAttributes(display, window, &attr), "GLX window unavailable");
        int screen = XScreenNumberOfScreen(attr.screen);
        auto extensions = glXQueryExtensionsString(display, screen);
        require(extensions && supports(extensions, "GLX_ARB_create_context") &&
                    supports(extensions, "GLX_EXT_create_context_es2_profile") &&
                    supports(extensions, "GLX_EXT_swap_control"),
                "Missing GLX ES profile or swap control");
        auto config = configuration(display, screen, XVisualIDFromVisual(attr.visual));
        auto create = function<PFNGLXCREATECONTEXTATTRIBSARBPROC>("glXCreateContextAttribsARB");
        const int attrs[] = {GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_ES2_PROFILE_BIT_EXT,
                             GLX_CONTEXT_MAJOR_VERSION_ARB, 3, None};
        context = create(display, config, nullptr, True, attrs);
        require(context && glXIsDirect(display, context), "No direct GLX ES3 context");

        // A separate drawable keeps the gameplay interval local to this stage.
        drawable = glXCreateWindow(display, config, window, nullptr);
        require(drawable && glXMakeContextCurrent(display, drawable, drawable, context),
                "GLX context binding failed");
        auto interval = function<PFNGLXSWAPINTERVALEXTPROC>("glXSwapIntervalEXT");
        interval(display, drawable, sync ? 1 : 0);
        unsigned actual = 2;
        glXQueryDrawable(display, drawable, GLX_SWAP_INTERVAL_EXT, &actual);
        XSync(display, False);
        connection.check();
        if (actual != unsigned(sync)) {
            std::fprintf(stderr, "GLX requested swap interval %d, got %u\n", int(sync), actual);
        }
    }
};

GlxWindow::GlxWindow(uint32_t window, bool sync) : state(std::make_unique<State>()) {
    state->open(window, sync);
}

GlxWindow::~GlxWindow() = default;

void GlxWindow::check() const {
    state->connection.check();
}

void GlxWindow::present() {
    state->connection.check();
    glXSwapBuffers(state->display, state->drawable);
    state->connection.check();
}
} // namespace skin
