// Busca de foco por contraste: percorre as posicoes da lente em passos largos,
// refina em volta da melhor e diz onde parar. Sem Qt GUI nem camera: testavel.
#pragma once

#include <QList>
#include <QPair>

namespace omacam {

// Nitidez de um recorte de luminancia: gradiente em blocos de 2x2 (menos
// ruido do sensor), dividido pela luz media para nao depender da exposicao.
double regionSharpness(const uchar *y, int stride, int x0, int y0, int w, int h);
double regionMean(const uchar *y, int stride, int x0, int y0, int w, int h);

class FocusSweep
{
public:
    void start(int min, int max);
    bool running() const { return m_index < m_queue.size(); }
    int position() const { return m_queue.value(m_index); } // onde medir agora
    // A seguinte, se ja for conhecida: a lente pode ir antes da medida chegar.
    int next() const { return m_queue.value(m_index + 1, -1); }
    void feed(double sharpness);                            // a medida nessa posicao
    int best() const;
    // Falso quando o recorte nao tem contraste para decidir (parede lisa).
    bool conclusive() const;
    QList<QPair<int, double>> samples() const { return m_samples; }

private:
    int peak() const;     // a melhor medida
    int estimate() const; // o pico da curva pelos tres pontos em volta do melhor

    int m_min = 0, m_max = 0, m_step = 0, m_index = 0, m_extra = 0;
    bool m_fine = false;
    QList<int> m_queue;
    QList<QPair<int, double>> m_samples;
};

} // namespace omacam
