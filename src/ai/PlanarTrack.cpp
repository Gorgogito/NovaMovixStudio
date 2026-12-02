#include "ai/PlanarTrack.h"

#include "core/Homography.h"
#include "media/VideoDecoder.h"

#include <algorithm>
#include <cmath>

namespace movix::ai {

namespace {

using core::Mat3;
using core::multiply;
using core::project;
using core::squareToQuad;

constexpr int kLevels = 3;
constexpr int kMaxIterations = 30;
// Amortiguación mínima (relativa) de Levenberg–Marquardt: sin ella, las direcciones que la textura no fija
// (una escala en un plano sin detalle en esa dirección) se llevan pasos arbitrarios y la forma se deforma.
constexpr double kMinDamping = 0.02;
constexpr double kShapePrior = 0.2;       // peso relativo del paso anisótropo o inclinado
constexpr double kPerspectivePrior = 0.05; // y del de perspectiva

// Resuelve A·p = b (8 × 8) por eliminación gaussiana con pivote; false si es singular.
bool solve8(std::array<double, 64> a, std::array<double, 8> b, std::array<double, 8>& p)
{
    for (int c = 0; c < 8; ++c) {
        int best = c;
        for (int r = c + 1; r < 8; ++r)
            if (std::abs(a[size_t(r * 8 + c)]) > std::abs(a[size_t(best * 8 + c)]))
                best = r;
        if (std::abs(a[size_t(best * 8 + c)]) < 1e-12)
            return false;
        if (best != c) {
            for (int k = 0; k < 8; ++k)
                std::swap(a[size_t(c * 8 + k)], a[size_t(best * 8 + k)]);
            std::swap(b[size_t(c)], b[size_t(best)]);
        }
        for (int r = c + 1; r < 8; ++r) {
            const double f = a[size_t(r * 8 + c)] / a[size_t(c * 8 + c)];
            for (int k = c; k < 8; ++k)
                a[size_t(r * 8 + k)] -= f * a[size_t(c * 8 + k)];
            b[size_t(r)] -= f * b[size_t(c)];
        }
    }
    for (int r = 7; r >= 0; --r) {
        double s = b[size_t(r)];
        for (int k = r + 1; k < 8; ++k)
            s -= a[size_t(r * 8 + k)] * p[size_t(k)];
        p[size_t(r)] = s / a[size_t(r * 8 + r)];
    }
    return true;
}

GrayImage halve(const GrayImage& g)
{
    GrayImage s;
    s.w = std::max(1, g.w / 2);
    s.h = std::max(1, g.h / 2);
    s.v.resize(size_t(s.w) * size_t(s.h));
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const int x0 = std::min(2 * x, g.w - 1), x1 = std::min(2 * x + 1, g.w - 1);
            const int y0 = std::min(2 * y, g.h - 1), y1 = std::min(2 * y + 1, g.h - 1);
            const auto at = [&](int xx, int yy) { return g.v[size_t(yy) * size_t(g.w) + size_t(xx)]; };
            s.v[size_t(y) * size_t(s.w) + size_t(x)] = 0.25f * (at(x0, y0) + at(x1, y0) + at(x0, y1) + at(x1, y1));
        }
    return s;
}

// Valor bilinear; false si cae fuera (con un píxel de margen para el gradiente).
bool sample(const GrayImage& g, double x, double y, float& out)
{
    if (!(x >= 0 && y >= 0 && x <= g.w - 1 && y <= g.h - 1))
        return false;
    const int x0 = std::min(int(x), g.w - 2 < 0 ? 0 : g.w - 2), y0 = std::min(int(y), g.h - 2 < 0 ? 0 : g.h - 2);
    const int x1 = std::min(x0 + 1, g.w - 1), y1 = std::min(y0 + 1, g.h - 1);
    const float fx = float(x - x0), fy = float(y - y0);
    const auto at = [&](int xx, int yy) { return g.v[size_t(yy) * size_t(g.w) + size_t(xx)]; };
    out = (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
    return true;
}

struct Level {
    GrayImage first; // primer fotograma a esta resolución
    int nu = 0, nv = 0;
    std::vector<float> templ; // nu × nv
};

} // namespace

struct PlaneTracker::Impl {
    int width = 0, height = 0;
    Level levels[kLevels];
    Mat3 h{}; // plano unidad → píxeles del nivel 0
    int base = 0;

    // Una pasada Lucas–Kanade en el nivel `l`; `m` es la homografía a esa resolución.
    void refine(int l, const GrayImage& image, Mat3& m) const
    {
        const Level& lv = levels[l];
        const size_t n = size_t(lv.nu) * size_t(lv.nv);
        std::vector<float> iv(n);
        std::vector<std::array<float, 8>> jac(n);
        std::vector<char> ok(n);
        double lambda = kMinDamping;
        double lastCost = 1e30;
        Mat3 best = m;
        for (int it = 0; it < kMaxIterations; ++it) {
            double meanR = 0;
            std::array<double, 8> meanJ{};
            size_t count = 0;
            std::vector<float> r(n);
            for (int j = 0; j < lv.nv; ++j)
                for (int i = 0; i < lv.nu; ++i) {
                    const size_t k = size_t(j) * size_t(lv.nu) + size_t(i);
                    const double u = (i + 0.5) / lv.nu, v = (j + 0.5) / lv.nv;
                    double qx, qy, w;
                    project(m, u, v, qx, qy, w);
                    ok[k] = 0;
                    if (w < 1e-6)
                        continue;
                    const double X = qx / w, Y = qy / w;
                    float c, xl, xr, yu, yd;
                    if (!sample(image, X, Y, c) || !sample(image, X - 1, Y, xl) || !sample(image, X + 1, Y, xr) ||
                        !sample(image, X, Y - 1, yu) || !sample(image, X, Y + 1, yd))
                        continue;
                    const double ix = 0.5 * (xr - xl), iy = 0.5 * (yd - yu);
                    const double du[8][3] = {{u, 0, 0}, {v, 0, 0}, {1, 0, 0}, {0, u, 0}, {0, v, 0}, {0, 1, 0}, {0, 0, u}, {0, 0, v}};
                    for (int p = 0; p < 8; ++p) {
                        const double dq0 = m[0] * du[p][0] + m[1] * du[p][1] + m[2] * du[p][2];
                        const double dq1 = m[3] * du[p][0] + m[4] * du[p][1] + m[5] * du[p][2];
                        const double dq2 = m[6] * du[p][0] + m[7] * du[p][1] + m[8] * du[p][2];
                        const double dX = (dq0 - X * dq2) / w, dY = (dq1 - Y * dq2) / w;
                        jac[k][size_t(p)] = float(ix * dX + iy * dY);
                        meanJ[size_t(p)] += jac[k][size_t(p)];
                    }
                    r[k] = c - lv.templ[k];
                    meanR += r[k];
                    ok[k] = 1;
                    ++count;
                }
            if (count < 30)
                return;
            meanR /= double(count);
            for (double& v : meanJ)
                v /= double(count);
            std::array<double, 64> a{};
            std::array<double, 8> b{};
            double cost = 0;
            for (size_t k = 0; k < n; ++k) {
                if (!ok[k])
                    continue;
                const double res = r[k] - meanR;
                cost += res * res;
                double row[8];
                for (int p = 0; p < 8; ++p)
                    row[p] = jac[k][size_t(p)] - meanJ[size_t(p)];
                for (int p = 0; p < 8; ++p) {
                    b[size_t(p)] -= row[p] * res;
                    for (int q = p; q < 8; ++q)
                        a[size_t(p * 8 + q)] += row[p] * row[q];
                }
            }
            cost /= double(count);
            for (int p = 0; p < 8; ++p)
                for (int q = 0; q < p; ++q)
                    a[size_t(p * 8 + q)] = a[size_t(q * 8 + p)];
            if (cost > lastCost) {
                // Empeoró: se vuelve a la mejor y se amortigua.
                m = best;
                lambda *= 10;
                if (lambda > 1e6)
                    return;
                lastCost = 1e30;
                continue;
            }
            best = m;
            lastCost = cost;
            lambda = std::max(lambda * 0.5, kMinDamping);
            // A priori: el paso se parece a una semejanza (sin cambiar la proporción ni inclinar) salvo que la
            // textura pida otra cosa. Sin él, un plano con detalle en una sola dirección (un rótulo, unas
            // franjas) se estira o se inclina sin que nada lo impida en la otra.
            const double linear = (a[0] + a[9] + a[27] + a[36]) / 4.0;
            const double aniso = kShapePrior * linear;
            a[0] += aniso; a[36] += aniso; a[4] -= aniso; a[32] -= aniso;                // p1 − p5
            a[9] += aniso; a[27] += aniso; a[11] += aniso; a[25] += aniso;               // p2 + p4
            a[54] += kPerspectivePrior * a[54]; a[63] += kPerspectivePrior * a[63];      // p7, p8
            for (int p = 0; p < 8; ++p)
                a[size_t(p * 8 + p)] += lambda * (a[size_t(p * 8 + p)] + 1.0);
            std::array<double, 8> dp{};
            if (!solve8(a, b, dp))
                return;
            const Mat3 delta = {1 + dp[0], dp[1], dp[2], dp[3], 1 + dp[4], dp[5], dp[6], dp[7], 1.0};
            Mat3 next = multiply(m, delta);
            if (std::abs(next[8]) < 1e-9)
                return;
            for (double& v : next)
                v /= next[8];
            // Desplazamiento de las esquinas con el paso: se para cuando es una fracción de píxel.
            double moved = 0;
            const double cu[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            for (const auto& c : cu) {
                double x0, y0, w0, x1, y1, w1;
                project(m, c[0], c[1], x0, y0, w0);
                project(next, c[0], c[1], x1, y1, w1);
                if (w0 > 1e-9 && w1 > 1e-9)
                    moved = std::max(moved, std::hypot(x0 / w0 - x1 / w1, y0 / w0 - y1 / w1));
            }
            m = next;
            if (moved < 0.02)
                return;
        }
    }

    // Correlación normalizada de la imagen alineada con la plantilla del nivel 0.
    float correlation(const GrayImage& image, const Mat3& m) const
    {
        const Level& lv = levels[0];
        double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
        size_t count = 0;
        for (int j = 0; j < lv.nv; ++j)
            for (int i = 0; i < lv.nu; ++i) {
                double qx, qy, w;
                project(m, (i + 0.5) / lv.nu, (j + 0.5) / lv.nv, qx, qy, w);
                float c;
                if (w < 1e-6 || !sample(image, qx / w, qy / w, c))
                    continue;
                const double t = lv.templ[size_t(j) * size_t(lv.nu) + size_t(i)];
                sa += c;
                sb += t;
                saa += c * c;
                sbb += t * t;
                sab += c * t;
                ++count;
            }
        if (count < 30)
            return 0;
        const double n = double(count);
        const double va = saa - sa * sa / n, vb = sbb - sb * sb / n;
        if (va < 1e-6 || vb < 1e-6)
            return 0;
        return float(std::clamp((sab - sa * sb / n) / std::sqrt(va * vb), 0.0, 1.0));
    }
};

PlaneTracker::PlaneTracker(const GrayImage& first, const PlaneQuad& start) : m_impl(std::make_unique<Impl>())
{
    Impl& s = *m_impl;
    s.width = first.w;
    s.height = first.h;
    std::array<double, 4> px, py;
    for (size_t i = 0; i < 4; ++i) {
        px[i] = start.x[i] * first.w;
        py[i] = start.y[i] * first.h;
    }
    s.h = squareToQuad(px, py);
    const double top = std::hypot(px[1] - px[0], py[1] - py[0]), bottom = std::hypot(px[2] - px[3], py[2] - py[3]);
    const double left = std::hypot(px[3] - px[0], py[3] - py[0]), right = std::hypot(px[2] - px[1], py[2] - py[1]);
    const double lenU = 0.5 * (top + bottom), lenV = 0.5 * (left + right);
    GrayImage image = first;
    for (int l = 0; l < kLevels; ++l) {
        Level& lv = s.levels[l];
        lv.first = image;
        const double f = double(1 << l);
        lv.nu = std::clamp(int(std::lround(lenU / f)), 8, 64);
        lv.nv = std::clamp(int(std::lround(lenV / f)), 8, 64);
        lv.templ.assign(size_t(lv.nu) * size_t(lv.nv), 0.0f);
        const Mat3 m = multiply({1.0 / f, 0, 0, 0, 1.0 / f, 0, 0, 0, 1}, s.h);
        for (int j = 0; j < lv.nv; ++j)
            for (int i = 0; i < lv.nu; ++i) {
                double qx, qy, w;
                project(m, (i + 0.5) / lv.nu, (j + 0.5) / lv.nv, qx, qy, w);
                float c = 0;
                if (w > 1e-9)
                    sample(image, qx / w, qy / w, c);
                lv.templ[size_t(j) * size_t(lv.nu) + size_t(i)] = c;
            }
        image = halve(image);
    }
}

PlaneTracker::~PlaneTracker() = default;

PlaneQuad PlaneTracker::update(const GrayImage& frame, float* confidence)
{
    Impl& s = *m_impl;
    if (frame.w != s.width || frame.h != s.height) {
        if (confidence)
            *confidence = 0;
    } else {
        GrayImage pyramid[kLevels];
        pyramid[0] = frame;
        for (int l = 1; l < kLevels; ++l)
            pyramid[l] = halve(pyramid[l - 1]);
        Mat3 m = s.h;
        for (int l = kLevels - 1; l >= 0; --l) {
            const double f = 1.0 / double(1 << l);
            Mat3 at = multiply({f, 0, 0, 0, f, 0, 0, 0, 1}, m);
            s.refine(l, pyramid[l], at);
            m = multiply({1.0 / f, 0, 0, 0, 1.0 / f, 0, 0, 0, 1}, at);
            for (double& v : m)
                v /= m[8];
        }
        const float c = s.correlation(frame, m);
        if (confidence)
            *confidence = c;
        // Una alineación sin parecido con la plantilla no se acepta: se mantiene la anterior.
        if (c > 0.25f)
            s.h = m;
    }
    PlaneQuad q;
    const double cu[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (size_t i = 0; i < 4; ++i) {
        double x, y, w;
        project(s.h, cu[i][0], cu[i][1], x, y, w);
        w = std::abs(w) < 1e-9 ? 1.0 : w;
        q.x[i] = x / w / s.width;
        q.y[i] = y / w / s.height;
    }
    return q;
}

namespace {

GrayImage toGray(const media::VideoFrame& f, int maxWidth)
{
    GrayImage g;
    const int factor = std::max(1, int(std::ceil(double(f.width) / maxWidth)));
    g.w = std::max(16, f.width / factor);
    g.h = std::max(16, f.height / factor);
    g.v.resize(size_t(g.w) * size_t(g.h));
    const int bytes = f.format == media::PixelFormat::P016 ? 2 : 1;
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) {
            double sum = 0;
            int count = 0;
            for (int dy = 0; dy < factor; ++dy)
                for (int dx = 0; dx < factor; ++dx) {
                    const int sx = std::min(f.width - 1, x * factor + dx), sy = std::min(f.height - 1, y * factor + dy);
                    sum += f.y[(size_t(sy) * size_t(f.width) + size_t(sx)) * size_t(bytes) + size_t(bytes - 1)];
                    ++count;
                }
            g.v[size_t(y) * size_t(g.w) + size_t(x)] = float(sum / count);
        }
    return g;
}

} // namespace

bool trackPlane(const std::string& mediaPath, TimeUs from, TimeUs to, const PlaneQuad& start, std::vector<PlaneKey>& out,
                std::string* error, const ProgressFn& progress, const CancelFn& cancel)
{
    out.clear();
    media::VideoDecoder decoder;
    if (!decoder.open(mediaPath, {}, error))
        return false;
    if (to <= from)
        to = decoder.duration();
    decoder.seek(from);
    std::unique_ptr<PlaneTracker> tracker;
    while (auto frame = decoder.decodeNext()) {
        if (frame->pts >= to)
            break;
        if (cancel && cancel()) {
            if (error)
                *error = "cancelado";
            return false;
        }
        if (frame->format == media::PixelFormat::RGBA) {
            if (error)
                *error = "Una imagen fija no tiene movimiento que seguir.";
            return false;
        }
        const GrayImage g = toGray(*frame, 480);
        if (!tracker) {
            tracker = std::make_unique<PlaneTracker>(g, start);
            out.push_back({frame->pts, start, 1.0f});
        } else {
            PlaneKey key;
            key.time = frame->pts;
            key.quad = tracker->update(g, &key.confidence);
            out.push_back(key);
        }
        if (progress && to > from)
            progress(std::clamp(double(frame->pts - from) / double(to - from), 0.0, 1.0));
    }
    if (out.empty()) {
        if (error)
            *error = "No hay fotogramas que seguir en ese tramo.";
        return false;
    }
    return true;
}

} // namespace movix::ai
