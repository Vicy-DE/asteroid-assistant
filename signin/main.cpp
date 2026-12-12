/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Config.h"
#include "SignInController.h"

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
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS") && !config.chatgpt.webFlags.isEmpty())
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", config.chatgpt.webFlags.toUtf8());
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QtWebEngineQuick::initialize();

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("asteroid-assistant-signin"));
    app.setOrganizationName(QStringLiteral("asteroid-assistant"));

    SignInController controller(config);
    QQuickView view;
    view.setTitle(QStringLiteral("Ask"));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("SignIn"), &controller);
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QGuiApplication::quit);
    view.setSource(QUrl(QStringLiteral("qrc:/Signin/SignIn.qml")));
    view.resize(app.primaryScreen()->size());
    view.show();
    controller.start();
    return app.exec();
}
