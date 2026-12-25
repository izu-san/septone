#include "element.hpp"
#include "glx_window.hpp"
#include "gpu.hpp"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <numbers>
#include <stdexcept>
#include <unordered_map>

namespace skin {
namespace {
void check(bool ok, const char *what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

constexpr auto vertex = R"(#version 300 es
layout(location=0) in vec4 position;
layout(location=1) in vec4 color;
out highp vec2 uv;
out highp vec4 tint;
void main(){
 gl_Position=vec4(position.xy,0,1);
 uv=position.zw;
 tint=color;
})";
constexpr auto fragment = R"(#version 300 es
precision highp float;
uniform highp sampler2D atlas;
uniform int mode;
uniform vec2 stepSize;
in vec2 uv;
in vec4 tint;
out vec4 result;
vec4 fetch(vec2 p) {
 return texelFetch(atlas,clamp(ivec2(floor(p)),ivec2(0),textureSize(atlas,0)-1),0).bgra;
}
vec4 weighted(vec2 p) {
 vec4 s=fetch(p);
 if(mode==1) return vec4(s.rgb*s.a,s.a);
 return s;
}
void main(){
 vec4 s=fetch(uv);
 if(mode==1 || mode==2 || mode==4){
   vec2 p=uv-0.5*stepSize;
   vec2 f=fract(p/stepSize);
   vec4 v=mix(mix(weighted(p),weighted(p+vec2(stepSize.x,0)),f.x),
              mix(weighted(p+vec2(0,stepSize.y)),weighted(p+stepSize),f.x),f.y);
   if(mode==1) s.rgb=s.a>0.0?v.rgb/s.a:vec3(0);
   else if(mode==2) s.a=v.a;
   else s=v;
 }
 result=s*tint;
})";

struct Vertex {
    float x, y, u, v, r, g, b, a;
};

struct Texture {
    GLuint id{};
    int w{}, h{};
};

struct Batch {
    GLuint texture;
    int blend, mode;
    float dx, dy;
    std::array<int, 4> clip;
    bool operator==(const Batch &) const = default;
};
} // namespace

struct Gpu::State {
    std::unique_ptr<GlxWindow> glx;
    RenderConnection connection;
    Display *x{};
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLSurface surface{EGL_NO_SURFACE};
    EGLContext context{EGL_NO_CONTEXT};
    int width{}, height{}, limit{};
    int left{}, bottom{};
    double sx = 1, sy = 1;
    GLuint program{}, buffer{};
    GLint mode{}, step{};
    std::unordered_map<const Sheet *, Texture> resident;
    Texture scratch;
    std::array<Texture, 4> images;
    Batch batch{};
    std::vector<Vertex> vertices;

    ~State() {
        // All GL names are private to this unshared context.
        if (display != EGL_NO_DISPLAY) {
            if (context != EGL_NO_CONTEXT) {
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                eglDestroyContext(display, context);
            }

            if (surface != EGL_NO_SURFACE) {
                eglDestroySurface(display, surface);
            }
            eglTerminate(display);
        }
    }

    bool compatible(EGLint id, const XWindowAttributes &attr) {
        XVisualInfo spec{};
        spec.visualid = id;
        int n{};
        auto info = XGetVisualInfo(x, VisualIDMask, &spec, &n);
        bool match = info && info->depth == attr.depth &&
                     info->screen == XScreenNumberOfScreen(attr.screen) &&
                     info->red_mask == attr.visual->red_mask &&
                     info->green_mask == attr.visual->green_mask &&
                     info->blue_mask == attr.visual->blue_mask;
        if (info) {
            XFree(info);
        }

        return match;
    }

    std::vector<EGLConfig> eglConfigs(bool window) {
        EGLint attrs[] = {EGL_SURFACE_TYPE,
                          window ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT,
                          EGL_RENDERABLE_TYPE,
                          EGL_OPENGL_ES3_BIT,
                          EGL_RED_SIZE,
                          8,
                          EGL_GREEN_SIZE,
                          8,
                          EGL_BLUE_SIZE,
                          8,
                          EGL_NONE};
        EGLint count{};
        check(eglChooseConfig(display, attrs, nullptr, 0, &count) && count,
              "No GLES3 configuration");
        std::vector<EGLConfig> configs(count);
        check(eglChooseConfig(display, attrs, configs.data(), count, &count),
              "EGL configuration failed");
        return configs;
    }

    void bindEgl(uint32_t window, int w, int h, bool sync) {
        VisualID visual = 0;
        XWindowAttributes attr{};
        if (window) {
            x = connection.open(window);
            check(XGetWindowAttributes(x, window, &attr), "GPU window unavailable");
            visual = XVisualIDFromVisual(attr.visual);
        }
        display = eglGetDisplay(x);
        check(eglInitialize(display, nullptr, nullptr) && eglBindAPI(EGL_OPENGL_ES_API),
              "EGL initialization failed");
        auto configs = eglConfigs(window != 0);
        // SDL may choose a GLX visual with a different ID but identical RGB layout.
        if (window) {
            std::stable_partition(configs.begin(), configs.end(), [&](auto config) {
                EGLint id{};
                return eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &id) &&
                       VisualID(id) == visual;
            });
        }

        createContext(configs, window, w, h, attr);
        if (!eglMakeCurrent(display, surface, surface, context)) {
            throw std::runtime_error(std::format("eglMakeCurrent failed ({:#x})", eglGetError()));
        }
        if (window) {
            check(eglSwapInterval(display, sync ? 1 : 0), "Cannot request synchronized swap");
            XSync(x, False);
            connection.check();
        }
    }

    void createContext(const std::vector<EGLConfig> &configs, uint32_t window, int w, int h,
                       const XWindowAttributes &attr) {
        for (auto config : configs) {
            EGLint id{}, samples{};
            if (!eglGetConfigAttrib(display, config, EGL_SAMPLES, &samples) || samples) {
                continue;
            }

            if (window && (!eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &id) ||
                           !compatible(id, attr))) {
                continue;
            }

            EGLint size[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
            surface = window ? eglCreateWindowSurface(display, config, window, nullptr)
                             : eglCreatePbufferSurface(display, config, size);
            if (surface == EGL_NO_SURFACE) {
                continue;
            }

            EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
            context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
            break;
        }

        check(surface != EGL_NO_SURFACE, "No compatible EGL surface");
        check(context != EGL_NO_CONTEXT, "Cannot create EGL context");
    }

    void pipeline(int w, int h) {
        width = w;
        height = h;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
        program = glCreateProgram();
        auto attach = [&](GLenum type, const char *source) {
            auto shader = glCreateShader(type);
            glShaderSource(shader, 1, &source, nullptr);
            glCompileShader(shader);
            GLint ok{};
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                char log[1024]{};
                glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
                throw std::runtime_error(log);
            }

            glAttachShader(program, shader);
            glDeleteShader(shader);
        };
        attach(GL_VERTEX_SHADER, vertex);
        attach(GL_FRAGMENT_SHADER, fragment);
        glLinkProgram(program);
        GLint linked{};
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        check(linked, "GPU shader link failed");
        glUseProgram(program);
        mode = glGetUniformLocation(program, "mode");
        step = glGetUniformLocation(program, "stepSize");
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void *>(offsetof(Vertex, r)));
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glDisable(GL_DITHER);
        glEnable(GL_BLEND);
        glViewport(0, 0, w, h);
        check(glGetError() == GL_NO_ERROR, "GPU initialization failed");
    }

    void flush() {
        if (vertices.empty()) {
            return;
        }

        auto &b = batch;
        glEnable(GL_SCISSOR_TEST);
        glScissor(left + std::lround(b.clip[0] * sx), bottom + std::lround(b.clip[1] * sy),
                  std::lround(b.clip[2] * sx), std::lround(b.clip[3] * sy));
        glBindTexture(GL_TEXTURE_2D, b.texture);
        glUniform1i(mode, b.mode);
        glUniform2f(step, b.dx, b.dy);
        GLenum src = b.mode >= 3 ? GL_ONE : GL_SRC_ALPHA;
        switch (b.blend) {
        case 2:
        case 3:
            glBlendFunc(src, GL_ONE);
            break;
        case 4:
            glBlendFunc(GL_DST_COLOR, GL_ZERO);
            break;
        case 9:
            glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ZERO);
            break;
        default:
            glBlendFunc(src, GL_ONE_MINUS_SRC_ALPHA);
        }
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(),
                     GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, vertices.size());
        vertices.clear();
    }

    void upload(Texture &t, const uint32_t *data, int w, int h) {
        check(w > 0 && h > 0 && w <= limit && h <= limit, "GPU texture size unsupported");
        if (!t.id) {
            glGenTextures(1, &t.id);
        } else {
            flush();
        }
        glBindTexture(GL_TEXTURE_2D, t.id);
        if (t.w != w || t.h != h) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
            t.w = w;
            t.h = h;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data);
        }
    }

    void emit(Texture t, const Element &e, const std::array<std::array<float, 2>, 4> &p, int kind,
              float dx = 1, float dy = 1) {
        auto clip = std::array{0, 0, width, height};
        if (e.clip.w > 0 && e.clip.h > 0) {
            auto round = [](double v) { return int(std::clamp(std::round(v), -1e8, 1e8)); };
            clip = {round(e.clip.x * width / 1920.), round(e.clip.y * height / 1080.),
                    round(e.clip.w * width / 1920.), round(e.clip.h * height / 1080.)};
        }
        Batch next{t.id, e.blend, kind, dx, dy, clip};
        if (batch != next || vertices.size() >= 6144) {
            flush();
        }
        batch = next;
        auto c = e.vertex.value_or(e.tint);
        float alpha = kind >= 3 ? e.tint.a / 255.f : (c.a & 254) / (kind == 1 ? 255.f : 254.f);
        for (int i : {0, 3, 1, 1, 3, 2}) {
            float u = e.sx + ((i == 1 || i == 2) ? (e.sw < 0 ? t.w : e.sw) : 0);
            float v = e.sy + (i >= 2 ? (e.sh < 0 ? t.h : e.sh) : 0);
            vertices.push_back({2 * p[i][0] / width - 1, 1 - 2 * p[i][1] / height, u, v,
                                kind >= 3 ? alpha : c.r / 255.f, kind >= 3 ? alpha : c.g / 255.f,
                                kind >= 3 ? alpha : c.b / 255.f, alpha});
        }
    }
};

Gpu::Gpu(uint32_t window, int w, int h, bool sync) : state(std::make_unique<State>()) {
    try {
        state->bindEgl(window, w, h, sync);
    } catch (const std::runtime_error &error) {
        if (!window) {
            throw;
        }

        std::fprintf(stderr, "EGL unavailable: %s. Trying GLX.\n", error.what());
        state.reset();
        state = std::make_unique<State>();
        state->glx = std::make_unique<GlxWindow>(window, sync);
    }

    state->pipeline(w, h);
    if (window) {
        std::fprintf(stderr, "Gameplay %s: %s / %s / %s\n", state->glx ? "GLX" : "EGL",
                     glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));
    }
}

Gpu::~Gpu() = default;

void Gpu::viewport(int x, int y, int w, int h) {
    state->left = x;
    state->bottom = y;
    state->sx = double(w) / state->width;
    state->sy = double(h) / state->height;
    glViewport(x, y, w, h);
}

void Gpu::begin() {
    if (state->glx) {
        state->glx->check();
    } else {
        state->connection.check();
    }

    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

void Gpu::retain(const Sheet &s) {
    if (s.pixels.empty()) {
        return;
    }

    auto [it, added] = state->resident.try_emplace(&s);
    if (added) {
        state->upload(it->second, s.pixels.data(), s.width, s.height);
        check(glGetError() == GL_NO_ERROR, "GPU sheet upload failed");
    }
}

void Gpu::quad(const Sheet &s, const Element &e, bool glyph, const Sheet *page,
               const std::array<std::array<float, 2>, 4> &p) {
    auto &g = *state;

    auto it = g.resident.find(&s);
    auto &t = it == g.resident.end() ? g.scratch : it->second;
    if (!t.id || it == g.resident.end()) {
        g.upload(t, s.pixels.data(), s.width, s.height);
    }
    bool filter = page || (e.filter && (e.w * g.width / 1920. != (e.sw < 0 ? s.width : e.sw) ||
                                        e.h * g.height / 1080. != (e.sh < 0 ? s.height : e.sh)));
    // FreeType quads and their clip rectangles already use physical pixels.
    if (glyph) {
        Element physical = e;
        physical.clip.x *= 1920.f / g.width;
        physical.clip.w *= 1920.f / g.width;
        physical.clip.y *= 1080.f / g.height;
        physical.clip.h *= 1080.f / g.height;
        g.emit(t, physical, p, e.filter && (e.w != s.width || e.h != s.height) ? 2 : 0);
        return;
    }

    g.emit(t, e, p, filter ? 1 : 0, page ? float(s.width) / page->width : 1,
           page ? float(s.height) / page->height : 1);
}

void Gpu::picture(const uint32_t *data, int w, int h, const Element &source, int slot) {
    auto &g = *state;
    auto &t = g.images.at(slot);
    if (data) {
        g.upload(t, data, w, h);
    } else {
        check(t.id && t.w == w && t.h == h, "Missing cached video frame");
    }

    auto e = source;
    if (e.sw <= 0) {
        e.sw = w;
    }

    if (e.sh <= 0) {
        e.sh = h;
    }

    std::array<std::array<float, 2>, 4> p;
    auto pivot = e.pivot();
    auto angle = e.angle * std::numbers::pi / 180.;
    for (int i = 0; i < 4; i++) {
        double x = ((i == 1 || i == 2) - pivot.x) * e.w, y = ((i >= 2) - pivot.y) * e.h;
        p[i] = {float((e.x + pivot.x * e.w + x * cos(angle) + y * sin(angle)) * g.width / 1920.),
                float((1080 - e.y - e.h + pivot.y * e.h - x * sin(angle) + y * cos(angle)) *
                      g.height / 1080.)};
    }
    g.emit(t, e, p, e.filter ? 4 : 3);
}

void Gpu::present() {
    state->flush();
    check(glGetError() == GL_NO_ERROR, "GPU drawing failed");
    if (state->glx) {
        state->glx->present();
        return;
    }
    state->connection.check();
    check(eglSwapBuffers(state->display, state->surface), "EGL presentation failed");
    state->connection.check();
}

std::vector<uint32_t> Gpu::read() {
    auto &g = *state;
    g.flush();
    std::vector<uint32_t> pixels(size_t(g.width) * g.height);
    glReadPixels(0, 0, g.width, g.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    check(glGetError() == GL_NO_ERROR, "GPU readback failed");
    for (auto &p : pixels) {
        p = 0xff000000u | ((p & 255) << 16) | (p & 0xff00) | ((p >> 16) & 255);
    }

    for (int y = 0; y < g.height / 2; y++) {
        std::swap_ranges(pixels.begin() + y * g.width, pixels.begin() + (y + 1) * g.width,
                         pixels.begin() + (g.height - y - 1) * g.width);
    }

    return pixels;
}
} // namespace skin
