/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "fitsviewer/fitsstackwebcast.h"
#include "fitsviewer/fitsview.h"

#include <QtTest>

#include <QEventLoop>
#include <QHostAddress>
#include <QImage>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSignalSpy>
#include <QTimer>

#include <functional>

namespace
{
/** @brief A TCP port nobody is listening on, for the server under test. */
quint16 freePort()
{
    QTcpServer server;

    if (!server.listen(QHostAddress::LocalHost, 0))
        return 0;

    const quint16 port = server.serverPort();
    server.close();
    return port;
}

/**
 * @brief GET a path from the webcast server and collect the response.
 *
 * The server runs on this thread's event loop, so the client must pump events instead of
 * blocking on waitForReadyRead. @a isComplete decides when the response is done: the whole
 * body for regular endpoints (Content-Length delimited), the first JPEG for the MJPEG stream.
 */
QByteArray httpGet(quint16 port, const QString &path, const std::function<bool(const QByteArray &)> &isComplete,
                   const int timeoutMs = 5000)
{
    QTcpSocket socket;
    QByteArray response;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);

    QObject::connect(&socket, &QTcpSocket::connected, [&]()
    {
        socket.write("GET " + path.toUtf8() + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    });

    QObject::connect(&socket, &QTcpSocket::readyRead, [&]()
    {
        response += socket.readAll();

        if (isComplete(response))
            loop.quit();
    });

    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);

    socket.connectToHost(QHostAddress::LocalHost, port);
    timeout.start(timeoutMs);
    loop.exec();

    return response;
}

/** @brief Done once the Content-Length-delimited body has arrived. */
bool bodyComplete(const QByteArray &response)
{
    static const QRegularExpression contentLength("Content-Length: (\\d+)", QRegularExpression::CaseInsensitiveOption);

    const int separator = response.indexOf("\r\n\r\n");

    if (separator < 0)
        return false;

    const QRegularExpressionMatch match = contentLength.match(response.left(separator));

    if (!match.hasMatch())
        return false;

    return response.size() >= separator + 4 + match.captured(1).toInt();
}

/** @brief Done once the stream delivered one complete JPEG (SOI...EOI). */
bool firstJpegComplete(const QByteArray &response)
{
    return response.contains("\xff\xd8\xff") && response.contains("\xff\xd9");
}

/** @brief GET a regular (connection-closed or Content-Length-delimited) endpoint. */
QByteArray httpGetBody(quint16 port, const QString &path, const int timeoutMs = 5000)
{
    return httpGet(port, path, bodyComplete, timeoutMs);
}

/** @brief GET the MJPEG stream and collect its first frame. */
QByteArray httpGetFirstChunk(quint16 port, const QString &path, const int timeoutMs = 5000)
{
    return httpGet(port, path, firstJpegComplete, timeoutMs);
}

/** @brief The payload after the HTTP headers. */
QByteArray bodyOf(const QByteArray &response)
{
    const int separator = response.indexOf("\r\n\r\n");
    return separator >= 0 ? response.mid(separator + 4) : QByteArray();
}

QImage testImage(const int width, const int height, const QColor &color)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(color);
    return image;
}
}

/**
 * The Live Stacker webcast must show the stack that is already running as soon as a viewer
 * connects — even when no new sub has been taken since the webcast started — and the dashboard
 * must let viewers zoom and pan the live image on desktop and on mobile.
 */
class TestLiveStackWebcast : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief listen()/stop() announce themselves so the view can seed the current image */
        void testListeningChangedSignal();

        /** @brief A streamed stack is cached and served to new clients right away */
        void testStreamServesCurrentImage();

        /** @brief Restarting inside the throttle window still seeds the current image */
        void testRestartSeedsWithinThrottle();

        /** @brief The dashboard offers the zoom and pan controls */
        void testDashboardHasZoomControls();

        /** @brief A view showing a live stack seeds a freshly started webcast (end to end) */
        void testViewSeedsWebcastOnStart();
};

void TestLiveStackWebcast::initTestCase()
{
    KTEST_BEGIN();
}

void TestLiveStackWebcast::cleanupTestCase()
{
    KTEST_END();
}

void TestLiveStackWebcast::testListeningChangedSignal()
{
    LiveStackWebcast webcast;
    QSignalSpy spy(&webcast, &LiveStackWebcast::listeningChanged);
    QVERIFY(spy.isValid());

    const quint16 port = freePort();
    QVERIFY(port != 0);
    QVERIFY(webcast.listen(port));
    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.at(0).at(0).toBool());
    QVERIFY(webcast.isListening());

    webcast.stop();
    QCOMPARE(spy.count(), 2);
    QVERIFY(!spy.at(1).at(0).toBool());
    QVERIFY(!webcast.isListening());
}

void TestLiveStackWebcast::testStreamServesCurrentImage()
{
    LiveStackWebcast webcast;
    const quint16 port = freePort();
    QVERIFY(port != 0);
    QVERIFY(webcast.listen(port));

    LiveStackMetadata meta;
    meta.targetName = "M 42";
    meta.subCount = 7;
    webcast.processIncomingStack("/tmp/kstars-test-stacks/m42", meta, testImage(64, 48, QColor(120, 200, 60)));

    // The lobby is served
    const QByteArray lobby = httpGetBody(port, "/");
    QVERIFY(lobby.contains("200 OK"));

    // The stack that just arrived is cached and served to a client that connects now
    QImage decoded;
    QVERIFY(decoded.loadFromData(bodyOf(httpGetBody(port, "/thumb/active")), "JPEG"));
    QCOMPARE(decoded.width(), 64);
    QCOMPARE(decoded.height(), 48);

    // The MJPEG stream delivers the current image as its first frame, not a placeholder
    const QByteArray stream = httpGetFirstChunk(port, "/stream?id=active");
    QVERIFY(stream.contains("multipart/x-mixed-replace"));
    QVERIFY(stream.contains("\xff\xd8\xff"));
}

void TestLiveStackWebcast::testRestartSeedsWithinThrottle()
{
    LiveStackWebcast webcast;
    webcast.setThrottle(60000); // a minute: the restart below lands inside the throttle window

    const quint16 port = freePort();
    QVERIFY(port != 0);
    QVERIFY(webcast.listen(port));

    const QImage image = testImage(32, 32, Qt::red);
    webcast.processIncomingStack("/tmp/kstars-test-stacks/x", LiveStackMetadata(), image);

    // Restarting the webcast clears the image cache. A plain push right after the restart
    // would be throttled away and leave viewers with a placeholder, so the seed forces it.
    webcast.stop();
    QVERIFY(webcast.listen(port));
    webcast.processIncomingStack("/tmp/kstars-test-stacks/x", LiveStackMetadata(), image, true);

    QImage decoded;
    QVERIFY(decoded.loadFromData(bodyOf(httpGetBody(port, "/thumb/active")), "JPEG"));
    QCOMPARE(decoded.width(), 32);
    QCOMPARE(decoded.height(), 32);
}

void TestLiveStackWebcast::testDashboardHasZoomControls()
{
    LiveStackWebcast webcast;
    const quint16 port = freePort();
    QVERIFY(port != 0);
    QVERIFY(webcast.listen(port));

    const QByteArray dashboard = httpGetBody(port, "/dashboard");
    QVERIFY(dashboard.contains("200 OK"));

    // The zoom controls ...
    QVERIFY(dashboard.contains("zoom-controls"));
    QVERIFY(dashboard.contains("id=\"zoom-in\""));
    QVERIFY(dashboard.contains("id=\"zoom-out\""));
    QVERIFY(dashboard.contains("id=\"zoom-reset\""));

    // ... and the drag/pinch engine behind them (pointer events for touch, wheel for desktop)
    QVERIFY(dashboard.contains("pointerdown"));
    QVERIFY(dashboard.contains("pointermove"));
    QVERIFY(dashboard.contains("wheel"));
    QVERIFY(dashboard.contains("touch-action:none"));
}

void TestLiveStackWebcast::testViewSeedsWebcastOnStart()
{
    // A live-stack view that already shows an image, like a stack that has been running a while
    FITSView view;
    view.updateMode(FITS_LIVESTACKING);
    view.loadFile("m47_sim_stars.fits");
    QTRY_VERIFY(!view.imageData().isNull());
    QTRY_VERIFY(!view.getDisplayImage().isNull());

    LiveStackWebcast webcast;
    const quint16 port = freePort();
    QVERIFY(port != 0);

    // Wired up before the start: starting the webcast must push the current image itself
    view.setLiveStackWebcast(&webcast);
    QVERIFY(webcast.listen(port));

    // A viewer that connects now gets the running stack right away, without a new sub
    QImage decoded;
    QVERIFY(decoded.loadFromData(bodyOf(httpGetBody(port, "/thumb/active")), "JPEG"));
    QCOMPARE(decoded.size(), view.getDisplayImage().size());
}

QTEST_MAIN(TestLiveStackWebcast)

#include "test_livestackwebcast.moc"