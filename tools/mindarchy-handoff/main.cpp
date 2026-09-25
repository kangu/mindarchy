#include "handoff/handoffprotocol.h"
#include "handoff/handoffserver.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpSocket>
#include <algorithm>
#include <cstdio>

using namespace mindarchy;

namespace {
constexpr quint16 DefaultPort = 47731;
struct Reply { int status = 0; QByteArray body; QString error; };

QString outboxDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("Mindarchy/coding-handoff/outbox"));
}

Reply request(const QByteArray &method, const QByteArray &path, const QByteArray &body,
              const QByteArray &credential, const QByteArray &documentId = {})
{
    Reply reply;
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, DefaultPort);
    if (!socket.waitForConnected(1200)) { reply.error = QStringLiteral("Mindarchy is not reachable."); return reply; }
    QByteArray bytes = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1:47731\r\nConnection: close\r\n";
    if (!credential.isEmpty()) bytes += "Authorization: Bearer " + credential + "\r\n";
    if (!body.isEmpty()) bytes += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    if (!documentId.isEmpty()) bytes += "X-Mindarchy-Document-ID: " + documentId + "\r\n";
    bytes += "\r\n" + body;
    socket.write(bytes);
    if (!socket.waitForBytesWritten(1200)) { reply.error = QStringLiteral("Could not send the handoff event."); return reply; }
    QByteArray response;
    while (socket.state() != QAbstractSocket::UnconnectedState) {
        if (socket.waitForReadyRead(2500)) response += socket.readAll();
        else if (socket.state() != QAbstractSocket::UnconnectedState) break;
    }
    response += socket.readAll();
    const qsizetype lineEnd = response.indexOf("\r\n");
    if (lineEnd < 0) { reply.error = QStringLiteral("Mindarchy returned no HTTP response."); return reply; }
    const QList<QByteArray> statusLine = response.left(lineEnd).split(' ');
    if (statusLine.size() < 2) { reply.error = QStringLiteral("Mindarchy returned an invalid HTTP response."); return reply; }
    reply.status = statusLine[1].toInt();
    const qsizetype bodyStart = response.indexOf("\r\n\r\n");
    if (bodyStart >= 0) reply.body = response.mid(bodyStart + 4);
    return reply;
}

bool queueEvent(const QString &path, const QByteArray &body, QString *error)
{
    QDir dir;
    const QString directory = outboxDirectory();
    if (!dir.mkpath(directory)) { *error = QStringLiteral("Could not create the local handoff outbox."); return false; }
    const auto privateDirectory = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    if (!QFile::setPermissions(directory, privateDirectory)) {
        *error = QStringLiteral("Could not protect the local handoff outbox.");
        return false;
    }
    HandoffEvent event;
    if (!parseHandoffEvent(QByteArrayView(body.constData(), body.size()), &event, error)) return false;
    const QString name = QString::fromLatin1(QCryptographicHash::hash(event.eventId.toUtf8(), QCryptographicHash::Sha256).toHex()) + QStringLiteral(".json");
    QSaveFile file(QDir(directory).filePath(name));
    const auto privateFile = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(privateFile)
        || file.write(body) != body.size() || !file.commit()) {
        *error = QStringLiteral("Could not safely queue the handoff event.");
        return false;
    }
    Q_UNUSED(path);
    return true;
}

bool sendEvent(const QByteArray &body, const QByteArray &credential, const QByteArray &documentId,
               bool allowQueue, QString *result)
{
    HandoffEvent event;
    QString error;
    if (!parseHandoffEvent(QByteArrayView(body.constData(), body.size()), &event, &error)) {
        *result = error;
        return false;
    }
    const QByteArray path = event.type == HandoffEventType::Started ? QByteArray("/v1/coding-sessions")
        : QByteArray("/v1/coding-sessions/") + event.sessionId.toUtf8() + "/events";
    const Reply reply = request("POST", path, body, credential,
        event.type == HandoffEventType::Started ? documentId : QByteArray());
    if (reply.status >= 200 && reply.status < 300) {
        *result = QStringLiteral("delivered");
        return true;
    }
    if (allowQueue && queueEvent({}, body, &error)) {
        *result = QStringLiteral("queued");
        return true;
    }
    if (!reply.error.isEmpty()) *result = reply.error;
    else *result = QString::fromUtf8(QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("error")).toString().toUtf8());
    if (result->isEmpty()) *result = QStringLiteral("Handoff request failed with HTTP %1.").arg(reply.status);
    return false;
}

int usage()
{
    fprintf(stderr, "Usage: mindarchy-handoff send EVENT.json | documents | flush --document DOCUMENT_ID\n");
    return 2;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 2) return usage();
    QString credentialError;
    const QByteArray credential = codingAgentCredential(&credentialError);
    if (credential.isEmpty()) {
        fprintf(stderr, "%s\n", qPrintable(credentialError.isEmpty() ? QStringLiteral("Enable Coding Agent Handoff in Mindarchy first.") : credentialError));
        return 1;
    }
    const QString command = args[1];
    if (command == QStringLiteral("send")) {
        if (args.size() != 3) return usage();
        QFile file(args[2]);
        if (!file.open(QIODevice::ReadOnly)) { fprintf(stderr, "Could not read event file.\n"); return 1; }
        const QByteArray body = file.readAll();
        QString result;
        if (!sendEvent(body, credential, {}, true, &result)) { fprintf(stderr, "%s\n", qPrintable(result)); return 1; }
        printf("%s\n", qPrintable(result));
        return 0;
    }
    if (command == QStringLiteral("documents")) {
        const Reply reply = request("GET", "/v1/documents", {}, credential);
        if (reply.status != 200) { fprintf(stderr, "Could not list open Mindarchy maps (HTTP %d).\n", reply.status); return 1; }
        fwrite(reply.body.constData(), 1, size_t(reply.body.size()), stdout);
        fputc('\n', stdout);
        return 0;
    }
    if (command == QStringLiteral("flush")) {
        if (args.size() != 4 || args[2] != QStringLiteral("--document")) return usage();
        const QString documentId = args[3];
        const QString directory = outboxDirectory();
        QDir outbox(directory);
        const QStringList files = outbox.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        struct Queued { QString path; HandoffEvent event; QByteArray body; };
        QVector<Queued> queue;
        for (const QString &name : files) {
            QFile file(outbox.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) continue;
            QByteArray body = file.readAll();
            HandoffEvent event;
            QString error;
            if (!parseHandoffEvent(QByteArrayView(body.constData(), body.size()), &event, &error)) continue;
            queue.append({file.fileName(), event, body});
        }
        std::sort(queue.begin(), queue.end(), [](const Queued &a, const Queued &b) {
            if (a.event.sessionId != b.event.sessionId) return a.event.sessionId < b.event.sessionId;
            return a.event.sequence < b.event.sequence;
        });
        int sent = 0;
        for (const Queued &item : queue) {
            QString result;
            if (!sendEvent(item.body, credential, documentId.toUtf8(), false, &result)) {
                fprintf(stderr, "Pending handoff remains queued: %s\n", qPrintable(result));
                return 1;
            }
            QFile::remove(item.path);
            ++sent;
        }
        printf("Flushed %d handoff event(s).\n", sent);
        return 0;
    }
    return usage();
}
