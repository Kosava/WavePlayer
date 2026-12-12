#pragma once
#include <QOpenGLWidget>

struct mpv_handle;
struct mpv_render_context;

class MpvSurface final : public QOpenGLWidget {
public:
    MpvSurface(mpv_handle *handle, QWidget *parent);
    ~MpvSurface() override;
protected:
    void initializeGL() override;
    void paintGL() override;
private:
    void releaseRenderer();
    mpv_handle *m_handle;
    mpv_render_context *m_renderer = nullptr;
};
