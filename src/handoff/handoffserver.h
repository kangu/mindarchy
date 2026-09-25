#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVector>
#include <QTcpServer>
#include <functional>

class Engine;

namespace mindarchy {
class HandoffServer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(QString endpoint READ endpoint CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    using CredentialReader = std::function<QByteArray(QString *)>;
    explicit HandoffServer(QObject *parent = nullptr, CredentialReader credentialReader = {}, quint16 port = 47731,
                           int writeLimitPerMinute = 120);
    bool enabled() const { return m_enabled; }
    QString endpoint() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_port); }
    QString error() const { return m_error; }
    void setActiveEngineProvider(std::function<Engine *()> provider) { m_activeEngine = std::move(provider); }
    void setSessionEngineResolver(std::function<Engine *(const QString &)> resolver) { m_sessionEngine = std::move(resolver); }
    void setSessionKnownPredicate(std::function<bool(const QString &)> predicate) { m_sessionKnown = std::move(predicate); }
    void setSessionAcceptedCallback(std::function<void(const QString &, Engine *)> callback) { m_sessionAccepted = std::move(callback); }
    void setDocumentsProvider(std::function<QJsonArray()> provider) { m_documents = std::move(provider); }
    void setDocumentEngineResolver(std::function<Engine *(const QString &)> resolver) { m_documentEngine = std::move(resolver); }
    Q_INVOKABLE bool enable();
    Q_INVOKABLE void disable();
    Q_INVOKABLE bool rotateCredential();
    Q_INVOKABLE QString stateText() const;
    bool start(QString *error = nullptr);
    void stop();
signals:
    void changed();
    void updateAccepted(Engine *document, int rootNodeId, int newestNodeId, QString title);
private:
    void acceptConnections(QTcpServer *server);
    void readRequest(QTcpSocket *socket);
    void respond(QTcpSocket *socket, int status, const QByteArray &body);
    bool authenticated(const QByteArray &headers) const;
    QTcpServer m_ipv4;
    QTcpServer m_ipv6;
    QHash<QString, QPointer<Engine>> m_sessions;
    std::function<Engine *()> m_activeEngine;
    std::function<Engine *(const QString &)> m_sessionEngine;
    std::function<bool(const QString &)> m_sessionKnown;
    std::function<void(const QString &, Engine *)> m_sessionAccepted;
    std::function<QJsonArray()> m_documents;
    std::function<Engine *(const QString &)> m_documentEngine;
    CredentialReader m_credentialReader;
    QString m_error;
    bool m_enabled = false;
    quint16 m_port = 47731;
    int m_writeLimitPerMinute = 120;
    QVector<qint64> m_recentWrites;
};

QByteArray codingAgentCredential(QString *error = nullptr);
bool writeCodingAgentCredential(const QByteArray &credential, QString *error = nullptr);
bool removeCodingAgentCredential(QString *error = nullptr);
}
