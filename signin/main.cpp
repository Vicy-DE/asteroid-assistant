/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Config.h"
#include "SignInController.h"

#include <QFile>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

// "Continue with ChatGPT" on the watch: the sign-in page runs in its own
// process, so the browser engine is loaded only for it and fully released after.
int main(int argc, char *argv[])
{
    const Config config = Config::load();
    // libhybris EGL cannot share textures with Chromium's GPU process: draw
    // the page in software and keep a single renderer process.
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS")) {
        const QString flags = config.chatgpt.webFlags.isEmpty()
                                  ? QStringLiteral("--disable-gpu --enable-low-end-device-mode --renderer-process-limit=1")
                                  : config.chatgpt.webFlags;
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags.toUtf8());
    }
    // Chromium's sandbox needs user namespaces (CONFIG_USER_NS).
    if (!QFile::exists(QStringLiteral("/proc/self/ns/user")))
        qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
    qunsetenv("NOTIFY_SOCKET");
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QtWebEngineQuick::initialize();

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("asteroid-assistant-signin"));
    app.setOrganizationName(QStringLiteral("asteroid-assistant"));

    SignInController controller(config);
    QQuickView view;
    view.setTitle(QStringLiteral("Ask"));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("signIn"), &controller);
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QGuiApplication::quit);
    view.setSource(QUrl(QStringLiteral("qrc:/Signin/SignIn.qml")));
    view.resize(app.primaryScreen()->size());
    view.show();
    controller.start();
    return app.exec();
}
