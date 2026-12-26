#include "View3dGl.h"

#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QSurfaceFormat>
#include <QGuiApplication>
#include <algorithm>
#include <cmath>

using namespace ctrlboard::io;

namespace {

// Per corner of a triangle: where it is, the way it faces, its colour with its opacity, what it is made of.
constexpr int kTriangleFloats = 11;
// Per end of a line: where it is and its colour.
constexpr int kLineFloats = 7;

const char* kVertex = R"(
attribute vec3 position;
attribute vec3 normal;
attribute vec4 colour;
attribute float material;
uniform mat4 mvp;
uniform mat4 lightMvp;
uniform vec3 right;
uniform vec3 up;
uniform vec3 forward;
varying vec3 viewNormal;
varying vec4 vColour;
varying float vMaterial;
varying vec4 lightPosition;
void main() {
    gl_Position = mvp * vec4(position, 1.0);
    lightPosition = lightMvp * vec4(position, 1.0);
    viewNormal = vec3(dot(normal, right), dot(normal, up), -dot(normal, forward));
    vColour = colour;
    vMaterial = material;
}
)";

// Two lights - a key light high above the board from the left of the view, which casts the shadows, and a
// weaker fill from the right of the view - a sky above and the shine of each material: dull for the board's edge and the
// print, glossy for the solder mask, bright and tinted for metal, soft for plastic. Lit in linear light.
const char* kFragment = R"(
varying vec3 viewNormal;
varying vec4 vColour;
varying float vMaterial;
varying vec4 lightPosition;
uniform sampler2D shadowMap;
uniform float shadowTexel;
uniform float shadows;
uniform vec3 keyLight;
float unpack(vec4 rgba) {
    return dot(rgba, vec4(1.0, 1.0 / 255.0, 1.0 / 65025.0, 1.0 / 16581375.0));
}
float lit(vec2 at, float depth) {
    return depth - 0.0015 <= unpack(texture2D(shadowMap, at)) ? 1.0 : 0.0;
}
void main() {
    vec3 n = normalize(viewNormal);
    if (n.z < 0.0) n = -n;
    vec3 key = normalize(keyLight);
    vec3 fill = normalize(vec3(0.62, -0.25, 0.74));
    vec3 eye = vec3(0.0, 0.0, 1.0);
    float m = vMaterial;
    float ks = 0.04;
    float shine = 10.0;
    if (m > 0.5 && m < 1.5) { ks = 0.35; shine = 90.0; }
    else if (m > 1.5 && m < 2.5) { ks = 1.0; shine = 42.0; }
    else if (m > 2.5) { ks = 0.30; shine = 40.0; }
    bool metal = m > 1.5 && m < 2.5;
    // Light that reaches here from the key light: soft edges from nine looks around the point.
    float sun = 1.0;
    if (shadows > 0.5) {
        vec3 p = lightPosition.xyz / lightPosition.w * 0.5 + 0.5;
        if (p.x > 0.0 && p.x < 1.0 && p.y > 0.0 && p.y < 1.0) {
            float sum = 0.0;
            for (int i = -1; i <= 1; i++) {
                for (int j = -1; j <= 1; j++) {
                    sum += lit(p.xy + vec2(float(i), float(j)) * shadowTexel * 1.5, p.z);
                }
            }
            sun = 0.25 + 0.75 * sum / 9.0;
        }
    }
    vec3 base = pow(vColour.rgb, vec3(2.2));
    float sky = 0.5 + 0.5 * n.y;
    float diffuse = 0.80 * max(dot(n, key), 0.0) * sun + 0.22 * max(dot(n, fill), 0.0);
    float ambient = mix(0.10, 0.22, sky);
    float spec = pow(max(dot(n, normalize(key + eye)), 0.0), shine) * sun + 0.30 * pow(max(dot(n, normalize(fill + eye)), 0.0), shine);
    vec3 shineColour = metal ? mix(base, vec3(1.0), 0.35) : vec3(1.0);
    vec3 rgb = base * (ambient + diffuse * (metal ? 0.75 : 1.0)) + ks * spec * shineColour;
    if (metal) rgb += base * 0.28 * sky;
    // A glossy surface brightens where it is seen at a slant.
    if (m > 0.5 && m < 1.5) rgb += vec3(0.05) * pow(1.0 - n.z, 4.0);
    gl_FragColor = vec4(pow(clamp(rgb, 0.0, 1.0), vec3(1.0 / 2.2)), vColour.a);
}
)";

// The depth seen from the key light, packed into the four channels of an ordinary picture, so that any
// card that can draw can also cast shadows.
const char* kShadowVertex = R"(
attribute vec3 position;
uniform mat4 lightMvp;
varying float depth;
void main() {
    gl_Position = lightMvp * vec4(position, 1.0);
    depth = gl_Position.z * 0.5 + 0.5;
}
)";

const char* kShadowFragment = R"(
varying float depth;
void main() {
    vec4 enc = fract(vec4(1.0, 255.0, 65025.0, 16581375.0) * clamp(depth, 0.0, 0.9999));
    enc -= enc.yzww * vec4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0);
    gl_FragColor = enc;
}
)";

const char* kLineVertex = R"(
attribute vec3 position;
attribute vec4 colour;
uniform mat4 mvp;
varying vec4 vColour;
void main() {
    gl_Position = mvp * vec4(position, 1.0);
    vColour = colour;
}
)";

const char* kLineFragment = R"(
varying vec4 vColour;
void main() {
    gl_FragColor = vColour;
}
)";

void putColour(std::vector<float>& out, std::uint32_t colour, float opacity) {
    out.push_back(static_cast<float>((colour >> 16) & 0xff) / 255.0f);
    out.push_back(static_cast<float>((colour >> 8) & 0xff) / 255.0f);
    out.push_back(static_cast<float>(colour & 0xff) / 255.0f);
    out.push_back(opacity);
}

}  // namespace

GlRenderer::GlRenderer() = default;

GlRenderer::~GlRenderer() {
    if (m_context && m_surface && m_context->makeCurrent(m_surface.get())) {
        m_target.reset();
        for (QOpenGLBuffer* buffer : {&m_solid, &m_glass, &m_lines, &m_onTop}) buffer->destroy();
        m_shadow.reset();
        m_program.removeAllShaders();
        m_lineProgram.removeAllShaders();
        m_shadowProgram.removeAllShaders();
        m_context->doneCurrent();
    }
}

bool GlRenderer::wanted() {
    if (qEnvironmentVariableIsSet("CTRLBOARD_NO_GL")) return false;
    if (qEnvironmentVariableIsSet("CTRLBOARD_GL")) return true;
    return QGuiApplication::platformName() != QLatin1String("offscreen") && QGuiApplication::platformName() != QLatin1String("minimal");
}

bool GlRenderer::ready() {
    if (m_tried) return m_working;
    m_tried = true;
    QSurfaceFormat format;
    format.setDepthBufferSize(24);
    m_context = std::make_unique<QOpenGLContext>();
    m_context->setFormat(format);
    if (!m_context->create()) {
        m_problem = QStringLiteral("no OpenGL context");
        return false;
    }
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->setFormat(m_context->format());
    m_surface->create();
    if (!m_context->makeCurrent(m_surface.get())) {
        m_problem = QStringLiteral("the OpenGL context cannot be used");
        return false;
    }
    initializeOpenGLFunctions();
    const QByteArray head = m_context->isOpenGLES() ? QByteArrayLiteral("#version 100\nprecision mediump float;\n") : QByteArrayLiteral("#version 120\n");
    const auto build = [&](QOpenGLShaderProgram& program, const char* vertex, const char* fragment) {
        return program.addShaderFromSourceCode(QOpenGLShader::Vertex, head + vertex) &&
               program.addShaderFromSourceCode(QOpenGLShader::Fragment, head + fragment) && program.link();
    };
    m_working = build(m_program, kVertex, kFragment) && build(m_lineProgram, kLineVertex, kLineFragment) &&
                build(m_shadowProgram, kShadowVertex, kShadowFragment);
    for (QOpenGLBuffer* buffer : {&m_solid, &m_glass, &m_lines, &m_onTop}) m_working = m_working && buffer->create();
    if (!m_working) m_problem = m_program.log() + m_lineProgram.log();
    m_context->doneCurrent();
    return m_working;
}

void GlRenderer::upload(const Scene& scene) {
    std::vector<float> solid, glass, lines, onTop;
    {
        solid.reserve(scene.triangles.size() * 3 * kTriangleFloats);
        for (const Triangle& t : scene.triangles) {
            if (t.opacity < 0.01f) continue;
            std::vector<float>& out = t.opacity < 0.999f ? glass : solid;
            const Vec3 face = [&] {
                const Vec3 u{t.b.x - t.a.x, t.b.y - t.a.y, t.b.z - t.a.z}, v{t.c.x - t.a.x, t.c.y - t.a.y, t.c.z - t.a.z};
                return Vec3{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
            }();
            const bool smooth = (t.na.x != 0 || t.na.y != 0 || t.na.z != 0) && (t.nb.x != 0 || t.nb.y != 0 || t.nb.z != 0) &&
                                (t.nc.x != 0 || t.nc.y != 0 || t.nc.z != 0);
            const Vec3 corners[3] = {t.a, t.b, t.c};
            const Vec3 normals[3] = {smooth ? t.na : face, smooth ? t.nb : face, smooth ? t.nc : face};
            for (int k = 0; k < 3; ++k) {
                out.push_back(static_cast<float>(corners[k].x));
                out.push_back(static_cast<float>(corners[k].y));
                out.push_back(static_cast<float>(corners[k].z));
                const double length = std::sqrt(normals[k].x * normals[k].x + normals[k].y * normals[k].y + normals[k].z * normals[k].z);
                const double scale = length > 0 ? 1 / length : 0;
                out.push_back(static_cast<float>(normals[k].x * scale));
                out.push_back(static_cast<float>(normals[k].y * scale));
                out.push_back(static_cast<float>(length > 0 ? normals[k].z * scale : 1.0));
                putColour(out, t.colour, t.opacity);
                out.push_back(static_cast<float>(static_cast<int>(t.material)));
            }
        }
        for (const Line& line : scene.lines) {
            std::vector<float>& out = pickKind(line.id) == Pick::Dimension ? onTop : lines;
            for (const Vec3& p : {line.a, line.b}) {
                out.push_back(static_cast<float>(p.x));
                out.push_back(static_cast<float>(p.y));
                out.push_back(static_cast<float>(p.z));
                putColour(out, line.colour, 1);
            }
        }
    }
    const auto send = [](QOpenGLBuffer& buffer, const std::vector<float>& data) {
        buffer.bind();
        buffer.allocate(data.data(), static_cast<int>(data.size() * sizeof(float)));
        buffer.release();
    };
    send(m_solid, solid);
    send(m_glass, glass);
    send(m_lines, lines);
    send(m_onTop, onTop);
    m_solidCount = static_cast<int>(solid.size() / kTriangleFloats);
    m_glassCount = static_cast<int>(glass.size() / kTriangleFloats);
    m_lineCount = static_cast<int>(lines.size() / kLineFloats);
    m_onTopCount = static_cast<int>(onTop.size() / kLineFloats);
}

QImage GlRenderer::render(const Scene& scene, unsigned generation, const Camera& camera, std::uint32_t background, double ratio) {
    if (!ready() || !m_context->makeCurrent(m_surface.get())) return {};
    const QSize size(std::max(1, static_cast<int>(std::lround(camera.width * ratio))), std::max(1, static_cast<int>(std::lround(camera.height * ratio))));
    if (!m_target || m_target->size() != size) {
        QOpenGLFramebufferObjectFormat target;
        target.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        target.setSamples(4);  // smooth edges
        m_target = std::make_unique<QOpenGLFramebufferObject>(size, target);
        if (!m_target->isValid()) {
            target.setSamples(0);
            m_target = std::make_unique<QOpenGLFramebufferObject>(size, target);
        }
    }
    if (!m_target->isValid()) {
        m_problem = QStringLiteral("no picture of that size on the graphics card");
        m_context->doneCurrent();
        return {};
    }
    m_target->bind();
    glViewport(0, 0, size.width(), size.height());
    const float r = static_cast<float>((background >> 16) & 0xff) / 255.0f, g = static_cast<float>((background >> 8) & 0xff) / 255.0f,
                b = static_cast<float>(background & 0xff) / 255.0f;
    glClearColor(r, g, b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    {
        if (m_uploaded != generation) {
            upload(scene);
            m_uploaded = generation;
        }
        // The projection of io::Camera: parallel, the camera's own axes, and depth across the scene.
        Vec3 right, up, forward;
        cameraAxes(camera, right, up, forward);
        const Vec3& t = camera.target;
        const auto dot = [](Vec3 a, Vec3 c) { return a.x * c.x + a.y * c.y + a.z * c.z; };
        double nearest = 1e300, farthest = -1e300;
        const ctrlboard::core::Bounds3& box = scene.bounds;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner{(i & 1 ? box.max.x : box.min.x) - t.x, (i & 2 ? box.max.y : box.min.y) - t.y, (i & 4 ? box.max.z : box.min.z) - t.z};
            nearest = std::min(nearest, dot(corner, forward));
            farthest = std::max(farthest, dot(corner, forward));
        }
        const double middle = (nearest + farthest) / 2, reach = std::max((farthest - nearest) * 0.55, 1e-3);
        const double kx = camera.scale * 2 / std::max(1, camera.width), ky = camera.scale * 2 / std::max(1, camera.height), kz = 1 / reach;
        const QMatrix4x4 mvp(static_cast<float>(right.x * kx), static_cast<float>(right.y * kx), static_cast<float>(right.z * kx),
                             static_cast<float>(-dot(t, right) * kx), static_cast<float>(up.x * ky), static_cast<float>(up.y * ky),
                             static_cast<float>(up.z * ky), static_cast<float>(-dot(t, up) * ky), static_cast<float>(forward.x * kz),
                             static_cast<float>(forward.y * kz), static_cast<float>(forward.z * kz),
                             static_cast<float>((-dot(t, forward) - middle) * kz), 0, 0, 0, 1);

        // The key light, fixed to the view as in the shader, looks at the scene along a direction of its own:
        // what it does not reach lies in shadow. Its picture of depths covers the whole scene.
        const auto along = [&](double r, double u, double toViewer) {
            return Vec3{r * right.x + u * up.x - toViewer * forward.x, r * right.y + u * up.y - toViewer * forward.y,
                        r * right.z + u * up.z - toViewer * forward.z};
        };
        const auto unit = [&](Vec3 v) {
            const double l = std::sqrt(dot(v, v));
            return l > 0 ? Vec3{v.x / l, v.y / l, v.z / l} : v;
        };
        const auto crossed = [](Vec3 a, Vec3 c) { return Vec3{a.y * c.z - a.z * c.y, a.z * c.x - a.x * c.z, a.x * c.y - a.y * c.x}; };
        // High above the board, from the left of the view and a little from behind it: the shadows fall to
        // the right and towards the viewer, where they are seen.
        Vec3 away{forward.x, forward.y, 0};
        if (dot(away, away) < 1e-9) away = up;
        away = unit(Vec3{away.x, away.y, 0});
        const Vec3 toLight = unit(Vec3{-0.60 * right.x + 0.35 * away.x, -0.60 * right.y + 0.35 * away.y, 0.62});
        (void)along;
        const Vec3 lf{-toLight.x, -toLight.y, -toLight.z};
        Vec3 lr = crossed(lf, Vec3{0, 0, 1});
        if (dot(lr, lr) < 1e-6) lr = crossed(lf, Vec3{0, 1, 0});
        lr = unit(lr);
        const Vec3 lu = unit(crossed(lr, lf));
        const Vec3 centre{(box.min.x + box.max.x) / 2, (box.min.y + box.max.y) / 2, (box.min.z + box.max.z) / 2};
        double reachR = 1e-3, reachU = 1e-3, reachF = 1e-3;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner{(i & 1 ? box.max.x : box.min.x) - centre.x, (i & 2 ? box.max.y : box.min.y) - centre.y, (i & 4 ? box.max.z : box.min.z) - centre.z};
            reachR = std::max(reachR, std::abs(dot(corner, lr)));
            reachU = std::max(reachU, std::abs(dot(corner, lu)));
            reachF = std::max(reachF, std::abs(dot(corner, lf)));
        }
        const double sr = 1 / reachR, su = 1 / reachU, sf = 1 / (reachF * 1.02);
        const QMatrix4x4 lightMvp(static_cast<float>(lr.x * sr), static_cast<float>(lr.y * sr), static_cast<float>(lr.z * sr), static_cast<float>(-dot(centre, lr) * sr),
                                  static_cast<float>(lu.x * su), static_cast<float>(lu.y * su), static_cast<float>(lu.z * su), static_cast<float>(-dot(centre, lu) * su),
                                  static_cast<float>(lf.x * sf), static_cast<float>(lf.y * sf), static_cast<float>(lf.z * sf), static_cast<float>(-dot(centre, lf) * sf),
                                  0, 0, 0, 1);
        constexpr int kShadowSize = 2048;
        bool shadows = !qEnvironmentVariableIsSet("CTRLBOARD_NO_SHADOWS");
        if (shadows && !m_shadow) {
            QOpenGLFramebufferObjectFormat depthFormat;
            depthFormat.setAttachment(QOpenGLFramebufferObject::Depth);
            m_shadow = std::make_unique<QOpenGLFramebufferObject>(QSize(kShadowSize, kShadowSize), depthFormat);
            if (m_shadow->isValid()) {
                // Packed depths must not be blended between neighbours.
                glBindTexture(GL_TEXTURE_2D, m_shadow->texture());
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glBindTexture(GL_TEXTURE_2D, 0);
            }
        }
        shadows = shadows && m_shadow && m_shadow->isValid();
        if (shadows) {
            m_shadow->bind();
            glViewport(0, 0, kShadowSize, kShadowSize);
            glClearColor(1, 1, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            m_shadowProgram.bind();
            m_shadowProgram.setUniformValue("lightMvp", lightMvp);
            m_solid.bind();
            m_shadowProgram.enableAttributeArray("position");
            m_shadowProgram.setAttributeBuffer("position", GL_FLOAT, 0, 3, kTriangleFloats * static_cast<int>(sizeof(float)));
            glDrawArrays(GL_TRIANGLES, 0, m_solidCount);
            m_shadowProgram.disableAttributeArray("position");
            m_solid.release();
            m_shadowProgram.release();
            m_target->bind();
            glViewport(0, 0, size.width(), size.height());
        }

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        const auto drawTriangles = [&](QOpenGLBuffer& buffer, int count) {
            if (count == 0) return;
            m_program.bind();
            m_program.setUniformValue("mvp", mvp);
            m_program.setUniformValue("lightMvp", lightMvp);
            m_program.setUniformValue("shadows", shadows ? 1.0f : 0.0f);
            m_program.setUniformValue("keyLight", QVector3D(static_cast<float>(dot(toLight, right)), static_cast<float>(dot(toLight, up)),
                                                            static_cast<float>(-dot(toLight, forward))));
            m_program.setUniformValue("shadowTexel", 1.0f / kShadowSize);
            m_program.setUniformValue("shadowMap", 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, shadows ? m_shadow->texture() : 0);
            m_program.setUniformValue("right", QVector3D(static_cast<float>(right.x), static_cast<float>(right.y), static_cast<float>(right.z)));
            m_program.setUniformValue("up", QVector3D(static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z)));
            m_program.setUniformValue("forward", QVector3D(static_cast<float>(forward.x), static_cast<float>(forward.y), static_cast<float>(forward.z)));
            buffer.bind();
            const int stride = kTriangleFloats * static_cast<int>(sizeof(float));
            m_program.enableAttributeArray("position");
            m_program.setAttributeBuffer("position", GL_FLOAT, 0, 3, stride);
            m_program.enableAttributeArray("normal");
            m_program.setAttributeBuffer("normal", GL_FLOAT, 3 * sizeof(float), 3, stride);
            m_program.enableAttributeArray("colour");
            m_program.setAttributeBuffer("colour", GL_FLOAT, 6 * sizeof(float), 4, stride);
            m_program.enableAttributeArray("material");
            m_program.setAttributeBuffer("material", GL_FLOAT, 10 * sizeof(float), 1, stride);
            glDrawArrays(GL_TRIANGLES, 0, count);
            m_program.disableAttributeArray("position");
            m_program.disableAttributeArray("normal");
            m_program.disableAttributeArray("colour");
            m_program.disableAttributeArray("material");
            buffer.release();
            m_program.release();
        };
        const auto drawLines = [&](QOpenGLBuffer& buffer, int count) {
            if (count == 0) return;
            m_lineProgram.bind();
            m_lineProgram.setUniformValue("mvp", mvp);
            buffer.bind();
            const int stride = kLineFloats * static_cast<int>(sizeof(float));
            m_lineProgram.enableAttributeArray("position");
            m_lineProgram.setAttributeBuffer("position", GL_FLOAT, 0, 3, stride);
            m_lineProgram.enableAttributeArray("colour");
            m_lineProgram.setAttributeBuffer("colour", GL_FLOAT, 3 * sizeof(float), 4, stride);
            glDrawArrays(GL_LINES, 0, count);
            m_lineProgram.disableAttributeArray("position");
            m_lineProgram.disableAttributeArray("colour");
            buffer.release();
            m_lineProgram.release();
        };
        // Surfaces pushed back a hair, so lines drawn on them stay in front.
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        drawTriangles(m_solid, m_solidCount);
        glDisable(GL_POLYGON_OFFSET_FILL);
        drawLines(m_lines, m_lineCount);
        // See-through parts over what is behind them, without hiding each other.
        glEnable(GL_BLEND);
        // The picture itself stays opaque: else what the window showed before is seen through the glass.
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        drawTriangles(m_glass, m_glassCount);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        // Dimensions over everything.
        glDisable(GL_DEPTH_TEST);
        drawLines(m_onTop, m_onTopCount);
    }
    glDisable(GL_DEPTH_TEST);
    m_target->release();
    QImage picture = m_target->toImage();
    picture.setDevicePixelRatio(ratio);
    m_context->doneCurrent();
    return picture;
}
