// A frame becomes an upright picture: colours, padded rows, the turn.
#include "core/photos.h"

#include <QTest>

#include <vector>

using namespace omacam;

namespace {

// A 4x2 NV12 frame with rows padded to 8 bytes: the left half black (Y 16),
// the right half white (Y 235), the top-left pixel red-ish via its own
// chroma pair... chroma is shared by 2x2 blocks, so the left block is red,
// the right block grey.
struct Nv12
{
    std::vector<uchar> data;
    YuvFrame frame;
    Nv12()
    {
        const int stride = 8, w = 4, h = 2;
        data.assign(stride * h + stride * (h / 2), 0xEE); // padding is 0xEE
        const uchar luma[2][4] = {{82, 82, 235, 235}, {82, 82, 235, 235}};
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                data[y * stride + x] = luma[y][x];
        uchar *uv = data.data() + stride * h;
        uv[0] = 90; uv[1] = 240;   // red: Cb 90, Cr 240 (with Y 82)
        uv[2] = 128; uv[3] = 128;  // white
        frame.format = YuvFrame::NV12;
        frame.width = w;
        frame.height = h;
        frame.y = data.data();
        frame.yStride = stride;
        frame.uv = uv;
        frame.uvStride = stride;
    }
};

bool reddish(QRgb c)
{
    return qRed(c) > 200 && qGreen(c) < 60 && qBlue(c) < 60;
}
bool white(QRgb c)
{
    return qRed(c) > 250 && qGreen(c) > 250 && qBlue(c) > 250;
}

} // namespace

class ConvertTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void upright()
    {
        Nv12 f;
        const QImage img = toUprightImage(f.frame, 0);
        QCOMPARE(img.size(), QSize(4, 2));
        QVERIFY(reddish(img.pixel(0, 0)));
        QVERIFY(reddish(img.pixel(1, 1)));
        QVERIFY(white(img.pixel(3, 0)));
        QVERIFY(white(img.pixel(2, 1)));
    }

    void quarterTurn()
    {
        // Turned clockwise: the frame's left (red) half becomes the top.
        Nv12 f;
        const QImage img = toUprightImage(f.frame, 90);
        QCOMPARE(img.size(), QSize(2, 4));
        QVERIFY(reddish(img.pixel(0, 0)));
        QVERIFY(reddish(img.pixel(1, 1)));
        QVERIFY(white(img.pixel(0, 3)));
        QVERIFY(white(img.pixel(1, 2)));
    }

    void halfTurn()
    {
        Nv12 f;
        const QImage img = toUprightImage(f.frame, 180);
        QCOMPARE(img.size(), QSize(4, 2));
        QVERIFY(white(img.pixel(0, 0)));
        QVERIFY(reddish(img.pixel(3, 1)));
    }

    void threeQuarterTurn()
    {
        // Turned counter-clockwise: the red half becomes the bottom.
        Nv12 f;
        const QImage img = toUprightImage(f.frame, 270);
        QCOMPARE(img.size(), QSize(2, 4));
        QVERIFY(white(img.pixel(0, 0)));
        QVERIFY(reddish(img.pixel(1, 3)));
    }

    void orientationOfAPoint()
    {
        // One bright pixel at the frame's top right (x 3, y 0), the rest
        // black: where it lands for each turn.
        const int stride = 4, w = 4, h = 2;
        std::vector<uchar> data(stride * h + stride, 16);
        std::fill(data.begin() + stride * h, data.end(), 128);
        data[3] = 235;
        YuvFrame f;
        f.width = w;
        f.height = h;
        f.y = data.data();
        f.yStride = stride;
        f.uv = data.data() + stride * h;
        f.uvStride = stride;
        auto bright = [](const QImage &img) {
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qGray(img.pixel(x, y)) > 200)
                        return QPoint(x, y);
            return QPoint(-1, -1);
        };
        QCOMPARE(bright(toUprightImage(f, 0)), QPoint(3, 0));
        QCOMPARE(bright(toUprightImage(f, 90)), QPoint(1, 3));  // top right -> bottom right
        QCOMPARE(bright(toUprightImage(f, 180)), QPoint(0, 1)); // -> bottom left
        QCOMPARE(bright(toUprightImage(f, 270)), QPoint(0, 0)); // -> top left
    }

    void yuyv()
    {
        // 2x1: Y0 U Y1 V, black and white with neutral chroma.
        const uchar data[8] = {16, 128, 235, 128, 0, 0, 0, 0};
        YuvFrame f;
        f.format = YuvFrame::YUYV;
        f.width = 2;
        f.height = 1;
        f.y = data;
        f.yStride = 8;
        const QImage img = toUprightImage(f, 0);
        QCOMPARE(img.size(), QSize(2, 1));
        QCOMPARE(qGray(img.pixel(0, 0)), 0);
        QVERIFY(white(img.pixel(1, 0)));
    }

    void everyOtherPixel()
    {
        // Step 2: half the size, the left (red) half still on the left, and
        // turned in the same pass.
        Nv12 f;
        QImage img = toUprightImage(f.frame, 0, 2);
        QCOMPARE(img.size(), QSize(2, 1));
        QVERIFY(reddish(img.pixel(0, 0)));
        QVERIFY(white(img.pixel(1, 0)));
        img = toUprightImage(f.frame, 90, 2);
        QCOMPARE(img.size(), QSize(1, 2));
        QVERIFY(reddish(img.pixel(0, 0)));
        QVERIFY(white(img.pixel(0, 1)));
    }

    void croppedTarget()
    {
        // 4x2 rotated 90° -> 2x4 upright (top 2 rows red, bottom 2 rows white).
        // Cropped to a 2x2 square target: middle 2 rows (1 red, 1 white).
        Nv12 f;
        const QImage img = toUprightImage(f.frame, 90, QSize(2, 2));
        QCOMPARE(img.size(), QSize(2, 2));
        QVERIFY(reddish(img.pixel(0, 0)));
        QVERIFY(white(img.pixel(0, 1)));
        // Never upscales beyond the cropped source region.
        const QImage capped = toUprightImage(f.frame, 90, QSize(100, 100));
        QCOMPARE(capped.size(), QSize(2, 2));
    }

    void invalid()
    {
        QVERIFY(toUprightImage(YuvFrame{}, 0).isNull());
    }
};

QTEST_GUILESS_MAIN(ConvertTest)
#include "tst_convert.moc"
