#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>

namespace {
QQuickWindow *loadHeader(QQmlApplicationEngine &engine, const QString &section = QStringLiteral("now"))
{
    engine.setInitialProperties({{"section", section}});
    engine.loadFromModule("MainHeaderTestUi", "MainHeaderWindow");
    return qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
}

QQuickItem *findItem(QQuickWindow *window, const QString &name)
{
    return window->findChild<QQuickItem *>(name);
}

QQuickItem *repeatedItem(QQuickItem *repeater, int index)
{
    QQuickItem *item = nullptr;
    QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index));
    return item;
}

QString textOf(QQuickItem *item)
{
    return item->property("text").toString();
}

QString symbolOf(QQuickItem *item)
{
    return item->property("symbol").toString();
}
}

class MainHeaderTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QQuickStyle::setStyle("Basic");
        qApp->setQuitOnLastWindowClosed(false);
    }

    void controlsFitAndRemainUsableAtMinimumWidth()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        window->resize(520, 70);

        auto *header = findItem(window, QStringLiteral("mainHeader"));
        auto *brand = findItem(window, QStringLiteral("brand"));
        auto *navigation = findItem(window, QStringLiteral("navigation"));
        auto *controls = findItem(window, QStringLiteral("windowControls"));
        auto *fullscreen = findItem(window, QStringLiteral("fullscreenButton"));
        auto *minimize = findItem(window, QStringLiteral("minimizeButton"));
        auto *maximize = findItem(window, QStringLiteral("maximizeButton"));
        auto *close = findItem(window, QStringLiteral("closeButton"));
        QVERIFY(header && brand && navigation && controls);
        QVERIFY(fullscreen && minimize && maximize && close);

        QTRY_COMPARE(header->width(), 520.0);
        QTRY_VERIFY(brand->x() + brand->width() <= navigation->x());
        QTRY_VERIFY(navigation->x() + navigation->width() <= controls->x());
        QTRY_VERIFY(controls->x() + controls->width() <= header->width());

        for (auto *button : {fullscreen, minimize, maximize, close}) {
            QVERIFY(button->isVisible());
            QVERIFY(button->isEnabled());
            QVERIFY(!textOf(button).isEmpty());
            QVERIFY(button->property("activeFocusOnTab").toBool());
        }
        QCOMPARE(symbolOf(fullscreen), QStringLiteral("fullscreen"));
        QCOMPARE(symbolOf(minimize), QStringLiteral("minimize"));
        QCOMPARE(symbolOf(maximize), QStringLiteral("maximize"));
        QCOMPARE(symbolOf(close), QStringLiteral("close"));
        QCOMPARE(textOf(minimize), QStringLiteral("Minimizar"));
        QCOMPARE(textOf(maximize), QStringLiteral("Maximizar"));
        QCOMPARE(textOf(close), QStringLiteral("Fechar"));

        auto *repeater = findItem(window, QStringLiteral("navigationRepeater"));
        QVERIFY(repeater);
        QCOMPARE(repeater->property("count").toInt(), 6);
        QCOMPARE(navigation->width(), 247.0);
        auto *label = repeatedItem(repeater, 0);
        QVERIFY(label);
        QVERIFY(!label->property("showLabel").toBool());

        window->resize(1160, 70);
        QTRY_COMPARE(header->width(), 1160.0);
        QTRY_VERIFY(header->property("showNavigationLabels").toBool());
        QTRY_VERIFY(label->property("showLabel").toBool());
        QTRY_VERIFY2(navigation->x() + navigation->width() <= controls->x(),
                     qPrintable(QStringLiteral("nav x=%1 w=%2 controls x=%3 w=%4 brand x=%5 w=%6 header=%7")
                                    .arg(navigation->x()).arg(navigation->width())
                                    .arg(controls->x()).arg(controls->width())
                                    .arg(brand->x()).arg(brand->width()).arg(header->width())));
    }

    void navigationRequestsSections()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        auto *repeater = findItem(window, QStringLiteral("navigationRepeater"));
        QVERIFY(repeater);

        const QList<QPair<int, QString>> sections{{2, QStringLiteral("search")}, {5, QStringLiteral("downloads")}};
        for (const auto &[index, section] : sections) {
            auto *button = repeatedItem(repeater, index);
            QVERIFY(button);
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
            QCOMPARE(window->property("requestedSection").toString(), section);
        }
    }

    void fullscreenButtonReflectsState()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        auto *fullscreen = findItem(window, QStringLiteral("fullscreenButton"));
        QVERIFY(fullscreen);

        QCOMPARE(symbolOf(fullscreen), QStringLiteral("fullscreen"));
        QVERIFY(QMetaObject::invokeMethod(fullscreen, "clicked"));
        QCOMPARE(window->property("fullscreenRequests").toInt(), 1);

        QVERIFY(window->setProperty("fullScreen", true));
        QTRY_COMPARE(symbolOf(fullscreen), QStringLiteral("restore"));
        QCOMPARE(textOf(fullscreen), QStringLiteral("Sair da tela cheia (F11)"));
        QVERIFY(QMetaObject::invokeMethod(fullscreen, "clicked"));
        QCOMPARE(window->property("fullscreenRequests").toInt(), 2);

        QVERIFY(window->setProperty("fullScreen", false));
        QTRY_COMPARE(symbolOf(fullscreen), QStringLiteral("fullscreen"));
        QCOMPARE(textOf(fullscreen), QStringLiteral("Tela cheia (F11)"));
    }

    void maximizeRestoreAndMinimizeFollowWindowState()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        auto *maximize = findItem(window, QStringLiteral("maximizeButton"));
        auto *minimize = findItem(window, QStringLiteral("minimizeButton"));
        QVERIFY(maximize && minimize);

        QCOMPARE(symbolOf(maximize), QStringLiteral("maximize"));
        QCOMPARE(textOf(maximize), QStringLiteral("Maximizar"));
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QTRY_COMPARE(symbolOf(maximize), QStringLiteral("restore"));
        QCOMPARE(textOf(maximize), QStringLiteral("Restaurar"));

        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QTRY_COMPARE(symbolOf(maximize), QStringLiteral("maximize"));
        QCOMPARE(textOf(maximize), QStringLiteral("Maximizar"));

        QVERIFY(QMetaObject::invokeMethod(minimize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        window->showNormal();
    }

    void keyboardActivatesFocusedControl()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        auto *fullscreen = findItem(window, QStringLiteral("fullscreenButton"));
        QVERIFY(fullscreen);

        fullscreen->forceActiveFocus();
        QTRY_VERIFY(fullscreen->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(window->property("fullscreenRequests").toInt(), 1);
    }

    void closeUsesTheWindowClosePath()
    {
        QQmlApplicationEngine engine;
        auto *window = loadHeader(engine);
        QVERIFY(window);
        auto *close = findItem(window, QStringLiteral("closeButton"));
        QVERIFY(close);
        QSignalSpy closing(window, &QQuickWindow::closing);

        QVERIFY(QMetaObject::invokeMethod(close, "clicked"));
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(closing.count(), 1);
    }
};

QTEST_MAIN(MainHeaderTest)
#include "MainHeaderTest.moc"
