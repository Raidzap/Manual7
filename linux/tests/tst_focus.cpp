// A busca de foco contra uma lente simulada.
#include "core/focussweep.h"

#include <QTest>

#include <cmath>

using namespace omacam;

class TestFocus : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void findsPeak_data()
    {
        QTest::addColumn<int>("peak");
        QTest::addColumn<double>("width");
        for (double w : {18.0, 25.0, 40.0, 70.0})
            for (int p = 0; p <= 255; p += 5)
                QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(p).arg(w))) << p << w;
    }
    void findsPeak()
    {
        QFETCH(int, peak);
        QFETCH(double, width);
        FocusSweep s;
        s.start(0, 255);
        int steps = 0;
        while (s.running() && ++steps < 100)
            s.feed(0.01 + std::exp(-std::pow((s.position() - peak) / width, 2)));
        QVERIFY(steps <= 16);
        QVERIFY(s.conclusive());
        QVERIFY2(std::abs(s.best() - peak) <= 4, qPrintable(QString::number(s.best())));
    }
    void flatWallIsInconclusive()
    {
        FocusSweep s;
        s.start(0, 255);
        while (s.running())
            s.feed(1.0 + 0.01 * (s.position() % 3));
        QVERIFY(!s.conclusive());
    }
    void sharpnessIgnoresExposure()
    {
        QByteArray sharp(64 * 64, 0), dim(64 * 64, 0), soft(64 * 64, 0);
        for (int j = 0; j < 64; ++j)
            for (int i = 0; i < 64; ++i) {
                sharp[j * 64 + i] = char((i / 8) % 2 ? 200 : 100);
                dim[j * 64 + i] = char((i / 8) % 2 ? 100 : 50);
                soft[j * 64 + i] = char(150 + 50 * std::sin(i * 3.14159 / 8));
            }
        auto f = [](const QByteArray &b) { return regionSharpness(reinterpret_cast<const uchar *>(b.constData()), 64, 0, 0, 64, 64); };
        QVERIFY(std::abs(f(sharp) / f(dim) - 1) < 0.1);
        QVERIFY(f(sharp) > 2 * f(soft));
    }
};

QTEST_GUILESS_MAIN(TestFocus)
#include "tst_focus.moc"
