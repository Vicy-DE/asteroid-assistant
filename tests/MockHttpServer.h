/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <functional>

// A minimal HTTP/1.1 server for tests: records requests and answers them
// with a programmable response, optionally sent in delayed chunks.
struct MockRequest
{
    QByteArray method;
    QByteArray path;
    QHash<QByteArray, QByteArray> headers;   // lower-case names
    QByteArray body;
};

struct MockResponse
{
    int status = 200;
    QByteArray contentType = "application/json";
    QList<QPair<QByteArray, QByteArray>> headers;
    QList<QByteArray> chunks;     // sent one after the other
    int chunkDelayMs = 0;
    bool closeEarly = false;      // close the connection after the chunks without finishing
    bool stall = false;           // never finish
};

class MockHttpServer : public QTcpServer
{
public:
    std::function<MockResponse(const MockRequest &)> handler;
    QList<MockRequest> requests;

    MockHttpServer()
    {
        listen(QHostAddress::LocalHost, 0);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                QTcpSocket *s = nextPendingConnection();
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }

private:
    void onData(QTcpSocket *s)
    {
        QByteArray buf = s->property("buf").toByteArray() + s->readAll();
        s->setProperty("buf", buf);
        const int end = buf.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        MockRequest r;
        const QList<QByteArray> lines = buf.left(end).split('\n');
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        r.method = first.value(0);
        r.path = first.value(1);
        int length = 0;
        bool chunked = false;
        for (int i = 1; i < lines.size(); ++i) {
            const int colon = lines[i].indexOf(':');
            if (colon <= 0)
                continue;
            const QByteArray k = lines[i].left(colon).trimmed().toLower();
            const QByteArray v = lines[i].mid(colon + 1).trimmed();
            r.headers.insert(k, v);
            if (k == "content-length")
                length = v.toInt();
            if (k == "transfer-encoding" && v.toLower().contains("chunked"))
                chunked = true;
        }
        QByteArray body = buf.mid(end + 4);
        if (chunked) {
            QByteArray decoded;
            int pos = 0;
            while (true) {
                const int nl = body.indexOf("\r\n", pos);
                if (nl < 0)
                    return;
                const int size = body.mid(pos, nl - pos).toInt(nullptr, 16);
                if (size == 0)
                    break;
                if (body.size() < nl + 2 + size + 2)
                    return;
                decoded += body.mid(nl + 2, size);
                pos = nl + 2 + size + 2;
            }
            body = decoded;
        } else if (body.size() < length) {
            return;
        }
        r.body = chunked ? body : body.left(length);
        s->setProperty("buf", QByteArray());
        requests.append(r);
        MockResponse resp = handler ? handler(r) : MockResponse();
        QByteArray head = "HTTP/1.1 " + QByteArray::number(resp.status) + " X\r\nContent-Type: " + resp.contentType + "\r\n";
        for (const auto &h : resp.headers)
            head += h.first + ": " + h.second + "\r\n";
        if (resp.stall || resp.closeEarly || resp.chunkDelayMs > 0) {
            head += "Connection: close\r\n\r\n";
            s->write(head);
            sendChunks(s, resp, 0);
        } else {
            const QByteArray all = resp.chunks.join();
            head += "Content-Length: " + QByteArray::number(all.size()) + "\r\nConnection: close\r\n\r\n";
            s->write(head + all);
            s->disconnectFromHost();
        }
    }

    void sendChunks(QTcpSocket *s, const MockResponse &resp, int index)
    {
        QPointer<QTcpSocket> sock(s);
        if (index >= resp.chunks.size()) {
            if (resp.stall)
                return;
            sock->disconnectFromHost();
            return;
        }
        sock->write(resp.chunks.at(index));
        sock->flush();
        QTimer::singleShot(resp.chunkDelayMs, this, [this, sock, resp, index] {
            if (sock)
                sendChunks(sock, resp, index + 1);
        });
    }
};
