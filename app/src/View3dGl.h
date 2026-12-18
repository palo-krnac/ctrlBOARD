#pragma once

#include <QImage>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <memory>

#include "ctrlboard/io/View3d.h"

class QOffscreenSurface;
class QOpenGLContext;
class QOpenGLFramebufferObject;

// The 3D picture of the board drawn by the graphics card: the same scene io::render draws point by point,
// lit with the shine of what each surface is made of (tin and gold, the gloss of the solder mask, plastic)
// and with smooth edges. It draws into a picture of its own that the board view shows as it showed the
// picture drawn point by point; what is where (for clicks) is still found by io::render.
class GlRenderer : protected QOpenGLFunctions {
public:
    GlRenderer();
    ~GlRenderer();
    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    // Whether this computer is to draw with a graphics card: not on the offscreen platform of the tests
    // unless CTRLBOARD_GL is set, never when CTRLBOARD_NO_GL is set.
    static bool wanted();
    // Sets up the card the first time; false when it cannot draw (no OpenGL, shaders refused).
    bool ready();
    // The picture of `scene` seen by `camera`, `ratio` device pixels to a pixel of the camera. `generation`
    // changes whenever the scene does, so it is sent to the card again. A null picture when it failed.
    QImage render(const ctrlboard::io::Scene& scene, unsigned generation, const ctrlboard::io::Camera& camera, std::uint32_t background,
                  double ratio = 1);
    QString problem() const { return m_problem; }

private:
    void upload(const ctrlboard::io::Scene& scene);

    bool m_tried = false, m_working = false;
    QString m_problem;
    std::unique_ptr<QOpenGLContext> m_context;
    std::unique_ptr<QOffscreenSurface> m_surface;
    std::unique_ptr<QOpenGLFramebufferObject> m_target;
    QOpenGLShaderProgram m_program, m_lineProgram, m_shadowProgram;
    std::unique_ptr<QOpenGLFramebufferObject> m_shadow;  // the depths seen from the key light
    QOpenGLBuffer m_solid{QOpenGLBuffer::VertexBuffer}, m_glass{QOpenGLBuffer::VertexBuffer}, m_lines{QOpenGLBuffer::VertexBuffer},
        m_onTop{QOpenGLBuffer::VertexBuffer};
    int m_solidCount = 0, m_glassCount = 0, m_lineCount = 0, m_onTopCount = 0;
    unsigned m_uploaded = ~0u;
};
