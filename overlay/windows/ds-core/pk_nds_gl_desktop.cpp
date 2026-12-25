// PokeDaisy Switch 2 host for melonDS NX2 3.0. The EGL context belongs
// to the DS core. Restore SDL's context after each frame.
#include "pk_nds_gl.h"
#include "pk_nds_gl_desktop.h"
#include "pk_nds_wide.h"

#include <NDS.h>
#include <GPU.h>
#include <GPU_OpenGL.h>
#include <GPU_Soft.h>
#include <EGL/egl.h> // Mesa's EGL (devkitPro's switch-mesa, which SDL already links): the GL calls are glad's
#include <EGL/eglext.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>


using namespace melonDS;
namespace {
struct {
    int scale = 1, supported = -1, maxTexture = 0;
    GLuint read = 0, draw = 0, target = 0, texture = 0;
    int width = 0, height = 0;
    GLRenderer* renderer = nullptr;
    void (*readLayers)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei,
                       GLenum, GLenum, GLsizei, void*) = nullptr;
    bool loggedLayers = false;
} gl;
namespace ctx {

void fail(const char* what) { fprintf(stderr, "DS RESOLUTION: %s\n", what); }

// The Switch: an offscreen EGL context on Mesa's driver for the console's GPU (nouveau), the same EGL display SDL's
// renderer draws through on this thread. So the context SDL had current goes back after every entry point (release),
// and the display is never terminated (SDL's would go with it). Everything here draws into framebuffers of our own: no
// window surface, surfaceless where the driver allows it, else a 1 x 1 pbuffer.
EGLDisplay dpy = EGL_NO_DISPLAY;
EGLContext rc = EGL_NO_CONTEXT;
EGLSurface surface = EGL_NO_SURFACE;
EGLDisplay beforeDpy = EGL_NO_DISPLAY;
EGLContext before = EGL_NO_CONTEXT;
EGLSurface beforeDraw = EGL_NO_SURFACE, beforeRead = EGL_NO_SURFACE;
EGLenum beforeApi = EGL_OPENGL_ES_API;
bool ours = false;

bool is_open() { return rc != EGL_NO_CONTEXT; }

bool use()
{
    if (rc == EGL_NO_CONTEXT) return false;
    if (eglGetCurrentContext() == rc) return true;
    if (!ours) {
        beforeDpy = eglGetCurrentDisplay();
        before = eglGetCurrentContext();
        beforeDraw = eglGetCurrentSurface(EGL_DRAW);
        beforeRead = eglGetCurrentSurface(EGL_READ);
        beforeApi = eglQueryAPI();
    }
    ours = true;
    eglBindAPI(EGL_OPENGL_API);
    return eglMakeCurrent(dpy, surface, surface, rc) == EGL_TRUE;
}

void release()
{
    if (!ours) return;
    ours = false;
    eglBindAPI(beforeApi);
    if (before != EGL_NO_CONTEXT)
        eglMakeCurrent(beforeDpy, beforeDraw, beforeRead, before);
    else
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    before = EGL_NO_CONTEXT;
}

void close()
{
    release();
    if (dpy != EGL_NO_DISPLAY) {
        if (rc != EGL_NO_CONTEXT) eglDestroyContext(dpy, rc);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(dpy, surface);
    }
    rc = EGL_NO_CONTEXT;
    surface = EGL_NO_SURFACE;
}

void* proc(const char* name) { return (void*) eglGetProcAddress(name); }

bool open()
{
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) {
        fail("no EGL display");
        return false;
    }
    const EGLenum api = eglQueryAPI();
    if (!eglBindAPI(EGL_OPENGL_API)) {
        fail("no desktop OpenGL in EGL");
        return false;
    }
    const char* exts = eglQueryString(dpy, EGL_EXTENSIONS);
    const bool surfaceless = exts && strstr(exts, "EGL_KHR_surfaceless_context");
    const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, surfaceless ? 0 : EGL_PBUFFER_BIT,
                           EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, want, &config, 1, &n) || n < 1) {
        eglBindAPI(api);
        fail("no EGL config for OpenGL");
        return false;
    }
    if (!surfaceless) {
        const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        surface = eglCreatePbufferSurface(dpy, config, size);
        if (surface == EGL_NO_SURFACE) {
            eglBindAPI(api);
            fail("no EGL pbuffer");
            return false;
        }
    }
    // OpenGL 3.3 core (the WGL / CGL contexts' level), else whatever the driver gives.
    const EGLint core[] = {EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 3,
                           EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, EGL_NONE};
    rc = eglCreateContext(dpy, config, EGL_NO_CONTEXT, core);
    if (rc == EGL_NO_CONTEXT) rc = eglCreateContext(dpy, config, EGL_NO_CONTEXT, nullptr);
    eglBindAPI(api);
    if (rc == EGL_NO_CONTEXT) {
        fail("no OpenGL context");
        return false;
    }
    fprintf(stderr, "DS RESOLUTION: EGL context (%s)\n", surfaceless ? "surfaceless" : "pbuffer");
    return use();
}

} // namespace ctx

bool make_current() { return ctx::use(); }

#ifdef __SWITCH__
// The Switch's GPU path was put in without a console to try it on: a start that takes the program down must not do it
// at every start after. A marker while it starts (ds-gpu-starting), taken away after its first frames or when the game
// ends; found at the next start, the GPU path is off for this build (ds-gpu-off holds the build's stamp, so a new one
// tries again) and the software renderer draws.
constexpr const char* GPU_STARTING = "sdmc:/switch/pokedaisy/ds-gpu-starting";
constexpr const char* GPU_OFF = "sdmc:/switch/pokedaisy/ds-gpu-off";
constexpr const char* GPU_STAMP = __DATE__ " " __TIME__;
int gpuSettle = 0; // frames left before the marker goes

bool gpu_turned_off()
{
    char text[64] = {};
    if (FILE* f = fopen(GPU_OFF, "rb")) {
        const size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        text[n] = 0;
        if (!strcmp(text, GPU_STAMP)) return true;
    }
    if (FILE* f = fopen(GPU_STARTING, "rb")) {
        fclose(f);
        remove(GPU_STARTING);
        if (FILE* off = fopen(GPU_OFF, "wb")) {
            fputs(GPU_STAMP, off);
            fclose(off);
        }
        fprintf(stderr, "DS RESOLUTION: the last start on the GPU didn't get going: the software renderer from now on\n");
        return true;
    }
    return false;
}

void gpu_settled()
{
    if (gpuSettle > 0 && --gpuSettle == 0) remove(GPU_STARTING);
}

void gpu_start_done()
{
    if (gpuSettle > 0) {
        gpuSettle = 0;
        remove(GPU_STARTING);
    }
}
#endif

// The context and glad's functions, once per game (pk_nds_gl_end closes it).
bool ensure_gl()
{
    if (ctx::is_open()) return make_current();
    if (gl.supported == 0) return false;
    gl.supported = 0;
#ifdef __SWITCH__
    if (gpu_turned_off()) return false;
    if (FILE* f = fopen(GPU_STARTING, "wb")) {
        fputs(GPU_STAMP, f);
        fclose(f);
        gpuSettle = 300; // about 5 s of frames drawn on the GPU
    }
#endif
    if (!ctx::open()) {
        ctx::close();
        return false;
    }
    if (!gladLoadGLLoader((GLADloadproc) ctx::proc)) {
        ctx::fail("glad didn't load");
        ctx::close();
        return false;
    }
    const char* version = (const char*) glGetString(GL_VERSION);
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 3 || (major == 3 && minor < 3)) {
        fprintf(stderr, "DS RESOLUTION: OpenGL %d.%d is older than 3.3\n", major, minor);
        ctx::close();
        return false;
    }
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &gl.maxTexture);
    fprintf(stderr, "DS RESOLUTION: OpenGL %s, %s (textures up to %d)\n", version ? version : "?",
            (const char*) glGetString(GL_RENDERER), gl.maxTexture);
    if (major > 4 || (major == 4 && minor >= 5))
        gl.readLayers = reinterpret_cast<decltype(gl.readLayers)>(ctx::proc("glGetTextureSubImage"));
    gl.supported = 1;
    return true;
}

// NX2 returns the top and bottom screens as layers of one texture.
// Its first row is the top of the DS display, including for readback.
bool readScreen(int layer, int x, int y, int w, int h, int outW, int outH, uint32_t* out)
{
    if (!out || !gl.texture || w <= 0 || h <= 0 || x < 0 || y < 0 ||
        x+w > 256 || y+h > 192 || outW <= 0 || outH <= 0 ||
        outW > gl.maxTexture || outH > gl.maxTexture) return false;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.read);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, gl.texture, 0, layer);
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    if (outW != gl.width || outH != gl.height) {
        glBindTexture(GL_TEXTURE_2D, gl.target);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,outW,outH,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        gl.width=outW;
        gl.height=outH;
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.draw);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,gl.target,0);
    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    const int k=gl.scale;
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(x*k,y*k,(x+w)*k,(y+h)*k,0,0,outW,outH,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,gl.draw);
    glPixelStorei(GL_PACK_ALIGNMENT,4);
    glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glReadPixels(0,0,outW,outH,GL_RGBA,GL_UNSIGNED_BYTE,out);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    return true;
}
}

int pk_nds_gl_set_scale(NDS* nds,int scale)
{
    if (!nds) return 1;
    if (scale == 1 || !ensure_gl()) {
        if (gl.renderer) {
            make_current();
            nds->SetRenderer(std::make_unique<SoftRenderer>(*nds));
            RendererSettings settings{1,true,false,false};
            nds->GetRenderer().SetRenderSettings(settings);
        }
        gl.renderer=nullptr;
        gl.texture=0;
        gl.scale=1;
        gpu_start_done();
        return 1;
    }
    if (!gl.renderer) {
        auto renderer=std::make_unique<GLRenderer>(*nds,false);
        auto* ptr=renderer.get();
        nds->SetRenderer(std::move(renderer));
        if (&nds->GetRenderer()!=ptr) {
            gl.supported=0;
            gpu_start_done();
            fprintf(stderr,"NX2: GL initialization failed, using software\n");
            return 1;
        }
        gl.renderer=ptr;
        if (!gl.read) {
            glGenFramebuffers(1,&gl.read);
            glGenFramebuffers(1,&gl.draw);
            glGenTextures(1,&gl.target);
        }
    }
    gl.scale=std::clamp(scale,1,4);
    RendererSettings settings{gl.scale,false,false,false};
    gl.renderer->SetRenderSettings(settings);
    fprintf(stderr,"NX2 3.0: GPU 2D and 3D at %dx\n",gl.scale);
    return gl.scale;
}
bool pd_nx2_gpu_active() { return gl.renderer != nullptr; }
int pk_nds_gl_scale() { return gl.renderer ? gl.scale : 1; }

int pk_nds_gl_supported()
{
#ifdef __SWITCH__
    // Not tried until a player picks a DS RESOLUTION past ORIGINAL (pk_nds_gl_set_scale): a DS game at ORIGINAL never
    // opens a context. Until then the row is offered, unless an earlier start turned the GPU path off.
    if (gl.supported < 0) return gpu_turned_off() ? (gl.supported = 0) : 1;
#endif
    if (gl.supported < 0) ensure_gl();
    return gl.supported == 1 ? 1 : 0;
}

void pk_nds_gl_end(NDS* nds)
{
#ifdef __SWITCH__
    gpu_start_done();
#endif
    if (!ctx::is_open()) return;
    make_current();
    if (nds && gl.renderer) pk_nds_gl_set_scale(nds, 1);

    glDeleteFramebuffers(1,&gl.read);
    glDeleteFramebuffers(1,&gl.draw);
    glDeleteTextures(1,&gl.target);
    gl={};
    ctx::close();
}
void pk_nds_gl_release() { ctx::release(); }

void pk_nds_gl_begin_frame()
{
    if (gl.renderer) make_current();
}

void pk_nds_gl_set_window(ANativeWindow*) {}

void pk_nds_gl_capture(bool) {}
const uint32_t* pk_nds_gl_captured(int* w, int* h)
{
    if (w) *w = 0;
    if (h) *h = 0;
    return nullptr;
}
bool pk_nds_gl_frame_info(int64_t, int32_t*) { return false; }
extern "C" {
// BananaDS's own hooks (pk_nds_cores.h declares them with C linkage): that third DS core isn't built for the desktop.
void pk_ndsb_set_window(struct ANativeWindow*) {}
void pk_ndsb_set_wild_rates(const int32_t*, int) {}
void pk_ndsb_set_hm_owned(uint32_t) {}
}

#ifdef __APPLE__
// The iPhone app's way out of the GPU (an IOSurface, its Metal fence): the Mac core reads its frames back instead.
void* pk_nds_gl_iosurface_acquire(int32_t*, int64_t*, void** outSharedEvent, uint64_t* outSignalValue)
{
    if (outSharedEvent) *outSharedEvent = nullptr;
    if (outSignalValue) *outSignalValue = 0;
    return nullptr;
}
void pk_nds_gl_iosurface_release(int64_t) {}
void pk_nds_gl_disable(NDS* nds)
{
    gl.supported = 0;
    pk_nds_gl_set_scale(nds, 1);
}
#endif

bool pk_nds_gl_frame(NDS* nds,int,int,int,int,uint32_t* top,uint32_t* bottom)
{
    if (!gl.renderer || !make_current()) return false;
    void *a=nullptr,*b=nullptr;
    if (nds->GPU.GetFramebuffers(&a,&b) || !a) return false;
    gl.texture=*static_cast<GLuint*>(a);
    // At 1x the CPU compositor needs both layers unchanged. Read them in
    // one bounded transfer, skipping the two intermediate FBO blits.
    if (gl.scale == 1 && gl.readLayers && bottom == top + 256*192) {
        glPixelStorei(GL_PACK_ALIGNMENT,4);
        glPixelStorei(GL_PACK_ROW_LENGTH,0);
        glPixelStorei(GL_PACK_IMAGE_HEIGHT,0);
        gl.readLayers(gl.texture,0,0,0,0,256,192,2,GL_RGBA,GL_UNSIGNED_BYTE,
                      2*256*192*sizeof(uint32_t),top);
        if (glGetError() == GL_NO_ERROR) {
            if (!gl.loggedLayers) fprintf(stderr,"NX2: single transfer for both DS screens at 1x\n");
            gl.loggedLayers = true;
            gpu_settled();
            return true;
        }
        gl.readLayers = nullptr;
        fprintf(stderr,"NX2: reverting to per-screen GPU transfers\n");
    }
    if (!readScreen(0,0,0,256,192,256,192,top) || !readScreen(1,0,0,256,192,256,192,bottom)) {
        fprintf(stderr,"NX2: failed GPU readback, switching to software\n");
        pk_nds_gl_set_scale(nds,1);
        return false;
    }
    gpu_settled();
    return true;
}
void pk_nds_gl_describe(NDS*, char* out,int cap) {
    snprintf(out,cap,"melonDS NX2 3.0 GL %dx",gl.scale);
}
bool pk_nds_gl_window(int x,int y,int w,int h,int outW,int outH,uint32_t* out) {
    return gl.renderer && make_current() && readScreen(0,x,y,w,h,outW,outH,out);
}
