#include "focussweep.h"

#include <algorithm>
#include <cmath>

namespace omacam {

double regionMean(const uchar *y, int stride, int x0, int y0, int w, int h)
{
    qint64 sum = 0, n = 0;
    for (int j = y0; j < y0 + h; j += 4)
        for (int i = x0; i < x0 + w; i += 4, ++n)
            sum += y[qsizetype(j) * stride + i];
    return n ? double(sum) / n : 0;
}

double regionSharpness(const uchar *y, int stride, int x0, int y0, int w, int h)
{
    auto block = [&](int i, int j) {
        const uchar *p = y + qsizetype(y0 + 2 * j) * stride + x0 + 2 * i;
        return int(p[0]) + p[1] + p[stride] + p[stride + 1];
    };
    const int bw = w / 2, bh = h / 2;
    double sum = 0, light = 0;
    for (int j = 0; j + 1 < bh; ++j) {
        for (int i = 0; i + 1 < bw; ++i) {
            const int c = block(i, j);
            const int gx = block(i + 1, j) - c, gy = block(i, j + 1) - c;
            sum += gx * gx + gy * gy;
            light += c;
        }
    }
    const double n = double(qMax(1, bw - 1)) * qMax(1, bh - 1);
    const double mean = light / n + 4; // +4: preto total nao divide por zero
    return sum / n / (mean * mean);
}

void FocusSweep::start(int min, int max)
{
    m_min = min;
    m_max = max;
    m_step = qMax(1, (max - min + 1) / 8);
    m_index = 0;
    m_extra = 0;
    m_fine = false;
    m_queue.clear();
    m_samples.clear();
    for (int p = min; p < max; p += m_step)
        m_queue.append(p);
    m_queue.append(max);
}

void FocusSweep::feed(double sharpness)
{
    if (!running())
        return;
    m_samples.append({position(), sharpness});
    ++m_index;
    if (running())
        return;
    const int small = qMax(1, m_step / 4);
    auto add = [this](int p) {
        const bool known = std::any_of(m_samples.cbegin(), m_samples.cend(), [p](const auto &s) { return s.first == p; });
        if (p >= m_min && p <= m_max && !known)
            m_queue.append(p);
    };
    if (!m_fine) {
        m_fine = true;
        const int centre = estimate();
        for (int p : {centre - small, centre, centre + small})
            add(p);
        return;
    }
    // O melhor ainda esta na ponta do trecho fino: segue mais um pouco.
    if (m_extra++ < 3) {
        const int top = peak();
        add(top - small);
        if (!running())
            add(top + small);
    }
}

int FocusSweep::peak() const
{
    const auto it = std::max_element(m_samples.cbegin(), m_samples.cend(),
                                     [](const auto &a, const auto &b) { return a.second < b.second; });
    return it == m_samples.cend() ? m_min : it->first;
}

int FocusSweep::best() const
{
    return m_fine && !running() ? estimate() : peak();
}

int FocusSweep::estimate() const
{
    auto sorted = m_samples;
    std::sort(sorted.begin(), sorted.end());
    const int top = peak();
    for (int i = 1; i + 1 < sorted.size(); ++i) {
        if (sorted[i].first != top)
            continue;
        // Parabola no logaritmo: exata para um pico em forma de sino.
        const double x0 = sorted[i - 1].first, x1 = top, x2 = sorted[i + 1].first;
        const double y0 = std::log(qMax(1e-9, sorted[i - 1].second)), y1 = std::log(qMax(1e-9, sorted[i].second)),
                     y2 = std::log(qMax(1e-9, sorted[i + 1].second));
        const double a = (x1 - x0) * (y1 - y2), b = (x1 - x2) * (y1 - y0);
        if (std::abs(a - b) < 1e-12)
            return top;
        const double x = x1 - 0.5 * ((x1 - x0) * a - (x1 - x2) * b) / (a - b);
        return int(std::lround(qBound(x0, x, x2)));
    }
    return top;
}

bool FocusSweep::conclusive() const
{
    if (m_samples.isEmpty())
        return false;
    const auto [lo, hi] = std::minmax_element(m_samples.cbegin(), m_samples.cend(),
                                              [](const auto &a, const auto &b) { return a.second < b.second; });
    return hi->second > lo->second * 1.6;
}

} // namespace omacam
