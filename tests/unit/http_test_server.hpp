// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCryptographicHash>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

class TestHttpServer
{
public:
    TestHttpServer()
    {
        m_server.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this]() {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() { handleRead(socket); });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    bool isValid() const { return m_server.isListening(); }

    QUrl url(const QString &path) const
    {
        const QString normalized = path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path;
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(normalized));
    }

    void addFile(const QString &path, const QByteArray &data, int statusCode = 200, int delayMs = 0)
    {
        m_files.insert(normalizedPath(path), Response{data, statusCode, delayMs});
    }

    int requestCount(const QString &path) const { return m_requests.value(normalizedPath(path), 0); }
    int totalRequests() const { return m_totalRequests; }
    void resetRequests()
    {
        m_requests.clear();
        m_totalRequests = 0;
    }

    static QByteArray sha1(const QByteArray &data)
    {
        return QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex();
    }

private:
    struct Response {
        QByteArray body;
        int status = 200;
        int delayMs = 0;
    };

    static QString normalizedPath(const QString &path)
    {
        return path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path;
    }

    void handleRead(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        if (!buffer.contains("\r\n\r\n")) {
            return;
        }

        const int lineEnd = buffer.indexOf("\r\n");
        const QByteArray requestLine = buffer.left(lineEnd);
        const QList<QByteArray> parts = requestLine.split(' ');
        QString path = parts.size() >= 2 ? QString::fromLatin1(parts.at(1)) : QString();
        const int query = path.indexOf(QLatin1Char('?'));
        if (query >= 0) {
            path.truncate(query);
        }
        m_buffers.remove(socket);

        ++m_totalRequests;
        ++m_requests[path];

        const Response response = m_files.value(path, Response{QByteArrayLiteral("not found"), 404});
        auto sendResponse = [socket, response]() {
            const QByteArray statusText = response.status == 200 ? QByteArrayLiteral("OK")
                : response.status == 404                        ? QByteArrayLiteral("Not Found")
                                                                : QByteArrayLiteral("Error");
            const QByteArray header = "HTTP/1.1 " + QByteArray::number(response.status) + ' ' + statusText + "\r\n"
                + "Content-Length: " + QByteArray::number(response.body.size()) + "\r\n"
                + "Content-Type: application/octet-stream\r\n"
                + "Connection: close\r\n\r\n";
            socket->write(header + response.body);
            socket->disconnectFromHost();
        };
        if (response.delayMs > 0) {
            QTimer::singleShot(response.delayMs, socket, sendResponse);
        } else {
            sendResponse();
        }
    }

    QTcpServer m_server;
    QHash<QString, Response> m_files;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<QString, int> m_requests;
    int m_totalRequests = 0;
};
