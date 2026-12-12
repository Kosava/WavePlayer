#include "mpvsurface.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <mpv/render_gl.h>

MpvSurface::MpvSurface(mpv_handle *handle, QWidget *parent)
    : QOpenGLWidget(parent), m_handle(handle)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setGeometry(parent->rect());
    lower();
}

MpvSurface::~MpvSurface()
{
    if (context())
        disconnect(context(), nullptr, this, nullptr);
    releaseRenderer();
}

void MpvSurface::releaseRenderer()
{
    if (!m_renderer)
        return;
    makeCurrent();
    mpv_render_context_set_update_callback(m_renderer, nullptr, nullptr);
    mpv_render_context_free(m_renderer);
    m_renderer = nullptr;
    doneCurrent();
}

void MpvSurface::initializeGL()
{
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &MpvSurface::releaseRenderer,
            Qt::DirectConnection);
    mpv_opengl_init_params gl{};
    gl.get_proc_address = [](void *, const char *name) -> void * {
        return reinterpret_cast<void *>(QOpenGLContext::currentContext()->getProcAddress(name));
    };
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl}, {MPV_RENDER_PARAM_INVALID, nullptr}};
    int result = mpv_render_context_create(&m_renderer, m_handle, params);
    if (result < 0) {
        qWarning() << "libmpv OpenGL:" << mpv_error_string(result);
        return;
    }
    mpv_render_context_set_update_callback(m_renderer, [](void *data) {
        QMetaObject::invokeMethod(static_cast<MpvSurface *>(data), "update", Qt::QueuedConnection);
    }, this);
    qInfo() << "Wayland: libmpv OpenGL spreman";
}

void MpvSurface::paintGL()
{
    if (!m_renderer) {
        context()->functions()->glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    mpv_render_context_update(m_renderer);
    auto size = this->size() * devicePixelRatioF();
    mpv_opengl_fbo fbo{int(defaultFramebufferObject()), size.width(), size.height(), 0};
    int flip = 1;
    mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &fbo},
                                 {MPV_RENDER_PARAM_FLIP_Y, &flip}, {MPV_RENDER_PARAM_INVALID, nullptr}};
    mpv_render_context_render(m_renderer, params);
}
