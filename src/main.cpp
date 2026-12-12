/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Assistant.h"
#include "QrCodeItem.h"

#include <asteroidapp.h>

#include <QEvent>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>

// About 5 s after the screen goes off, the launcher asks the foreground app to
// quit. A question that is still being answered keeps the app until it is done.
class QuitGuard : public QObject
{
public:
    QuitGuard(Assistant *assistant, QObject *parent)
        : QObject(parent)
        , m_assistant(assistant)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if ((event->type() == QEvent::Quit || event->type() == QEvent::Close) && m_assistant->holdsQuit()) {
            m_assistant->noteQuitRefused();
            event->ignore();
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    Assistant *m_assistant;
};

int main(int argc, char *argv[])
{
    QGuiApplication *app = AsteroidApp::application(argc, argv);
    QQuickView *view = AsteroidApp::createView();

    auto *assistant = new Assistant(app);
    qmlRegisterSingletonInstance("org.asteroid.assistant", 1, 0, "Assistant", assistant);
    qmlRegisterType<QrCodeItem>("org.asteroid.assistant", 1, 0, "QrCode");

    auto *guard = new QuitGuard(assistant, app);
    app->installEventFilter(guard);

    view->setSource(QUrl(QStringLiteral("qrc:/Assistant/main.qml")));
    view->resize(app->primaryScreen()->size());
    view->show();
    return app->exec();
}
