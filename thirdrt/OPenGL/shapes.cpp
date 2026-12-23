#include "library.hpp"
#include <numbers>
#include <set>
namespace easygl {
namespace {
struct V {
    double x, y, z;
    V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
    V operator*(double k) const { return {x * k, y * k, z * k}; }
    double dot(V b) const { return x * b.x + y * b.y + z * b.z; }
    V cross(V b) const { return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x}; }
    V unit() const {
        auto s = std::sqrt(dot(*this));
        return s > 0 ? *this * (1 / s) : V{};
    }
    void normal() const { glNormal3d(x, y, z); }
    void vertex() const { glVertex3d(x, y, z); }
};
struct Face {
    V normal;
    std::vector<V> points;
};
// The five Platonic solids are small. Compute their supporting planes once,
// grouping coplanar vertices into a single face to avoid wireframe diagonals.
std::vector<Face> faces(int which) {
    std::vector<V> points;
    constexpr double phi = std::numbers::phi;
    for (double x : {-1., 1.})
        for (double y : {-1., 1.}) {
            if (which == 93) {
                if (y < 0) {
                    points.push_back({x, 0, 0});
                    points.push_back({0, x, 0});
                    points.push_back({0, 0, x});
                }
                continue;
            }
            if (which == 95) {
                points.push_back({x, y, x * y});
                continue;
            }
            if (which != 97)
                for (double z : {-1., 1.})
                    points.push_back({x, y, z});
            if (which == 91 || which == 97) {
                double a = which == 91 ? x / phi : x, b = y * phi;
                points.push_back({0, a, b});
                points.push_back({b, 0, a});
                points.push_back({a, b, 0});
            }
        }
    const int count = (int)points.size();
    std::vector<Face> result;
    std::set<unsigned> used;
    for (int i = 0; i < count; ++i)
        for (int j = i + 1; j < count; ++j)
            for (int k = j + 1; k < count; ++k) {
                V p = points[i];
                auto normal = (points[j] - p).cross(points[k] - p).unit();
                if (normal.dot(normal) < .5)
                    continue;
                if (normal.dot(p) < 0)
                    normal = normal * (-1);
                unsigned mask = 0;
                for (int u = 0; u < count; u++) {
                    double distance = normal.dot(points[u] - p);
                    if (distance > 1e-8) {
                        mask = 0;
                        break;
                    }
                    if (std::abs(distance) < 1e-8)
                        mask |= 1u << u;
                }
                if (!mask || !used.insert(mask).second)
                    continue;
                auto &face = result.emplace_back();
                face.normal = normal;
                for (int u = 0; u < count; u++)
                    if (mask & (1u << u))
                        face.points.push_back(points[u]);
                auto tangent = (points[j] - p).unit();
                auto bitangent = normal.cross(tangent);
                auto angle = [&](V v) { return std::atan2(v.dot(bitangent), v.dot(tangent)); };
                std::sort(face.points.begin(), face.points.end(),
                          [&](V a, V b) { return angle(a) < angle(b); });
            }
    return result;
}
void solid(int which, double size, bool wire) {
    static const std::array meshes{faces(85), faces(91), faces(93), faces(95), faces(97)};
    for (auto &face : meshes[which == 85 ? 0 : 1 + (which - 91) / 2]) {
        glBegin(wire ? GL_LINE_LOOP : GL_POLYGON);
        face.normal.normal();
        for (auto v : face.points)
            (v * size).vertex();
        glEnd();
    }
}
void torus(double small, double large, int sides, int rings, bool wire) {
    auto vertex = [&](int u, int v) {
        auto a = 2 * std::numbers::pi * u / rings, b = 2 * std::numbers::pi * v / sides;
        double r = large + small * std::cos(b);
        glNormal3d(std::cos(a) * std::cos(b), std::sin(a) * std::cos(b), std::sin(b));
        glVertex3d(r * std::cos(a), r * std::sin(a), small * std::sin(b));
    };
    for (int i = 0; i < rings; i++) {
        glBegin(wire ? GL_LINE_LOOP : GL_QUAD_STRIP);
        for (int j = 0; j <= sides; j++) {
            vertex(i, j);
            if (!wire)
                vertex(i + 1, j);
        }
        glEnd();
    }
    if (wire)
        for (int j = 0; j < sides; j++) {
            glBegin(GL_LINE_LOOP);
            for (int i = 0; i < rings; i++)
                vertex(i, j);
            glEnd();
        }
}
} // namespace
void shape(int op, double a, double b, double c, int slices, int stacks) {
    if (!wglGetCurrentContext())
        return;
    const bool wire = op == 105 || (op < 104 && op % 2 == 0);
    int base = op - int(wire);
    if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c))
        return;
    // Only a frustum accepts zero dimensions. Zero in other solids means one.
    auto dimension = [base](double x) { return base != 104 && x == 0 ? 1.0 : std::abs(x); };
    a = dimension(a);
    b = dimension(b);
    c = dimension(c);
    if (base == 85 || (base >= 91 && base <= 97)) {
        double factor = 1;
        if (base == 85)
            factor = a / 2;
        if (base == 91)
            factor = 2.0 / 3;
        if (base == 97)
            factor = 1.0 / std::hypot(1.0, std::numbers::phi);
        solid(base, factor, wire);
        return;
    }
    if (slices < -4096 || slices > 4096 || stacks < -4096 || stacks > 4096)
        return;
    slices = std::max(1, std::abs(slices));
    stacks = std::max(1, std::abs(stacks));
    if (slices < 3 || int64_t(slices) * stacks > 4194304)
        return;
    if (base == 89) {
        if (a > b)
            std::swap(a, b);
        if (a == b)
            b += 1;
        torus(a, b, slices, stacks, wire);
        return;
    }
    if (base == 104 && a == 0 && b == 0)
        return;
    std::unique_ptr<GLUquadric, decltype(&gluDeleteQuadric)> quad(gluNewQuadric(), gluDeleteQuadric);
    if (!quad)
        return;
    auto q = quad.get();
    gluQuadricDrawStyle(q, wire ? GLU_LINE : GLU_FILL);
    gluQuadricNormals(q, GLU_SMOOTH);
    if (base == 83) {
        gluSphere(q, a, slices, stacks);
        return;
    }
    double top = base == 104 ? b : (base == 99 ? a : 0);
    double height = base == 104 ? c : b;
    gluCylinder(q, a, top, height, slices, stacks);
    if (base == 87)
        return;
    gluQuadricOrientation(q, GLU_INSIDE);
    if (a > 0)
        gluDisk(q, 0, a, slices, 1);
    if (top > 0) {
        glPushMatrix();
        glTranslated(0, 0, height);
        gluQuadricOrientation(q, GLU_OUTSIDE);
        gluDisk(q, 0, top, slices, 1);
        glPopMatrix();
    }
}
} // namespace easygl
