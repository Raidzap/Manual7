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
        for (int p : {0, 7, 50, 100, 128, 201, 250, 255})
            QTest::newRow(qPrintable(QString::number(p))) << p;
    }
    void findsPeak()
    {
        QFETCH(int, peak);
        FocusSweep s;
        s.start(0, 255);
        int steps = 0;
        while (s.running() && ++steps < 100)
            s.feed(0.01 + std::exp(-std::pow((s.position() - peak) / 40.0, 2)));
        QVERIFY(steps <= 16);
        QVERIFY(s.conclusive());
        QVERIFY2(std::abs(s.best() - peak) <= 8, qPrintable(QString::number(s.best())));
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
