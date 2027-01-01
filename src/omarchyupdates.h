#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

class OmarchyUpdates final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version NOTIFY versionChanged)
public:
    explicit OmarchyUpdates(QObject *parent = nullptr);
    QString version() const { return m_version; }
    Q_INVOKABLE bool openSystemUpdate();
    static QString pendingVersion(const QByteArray &packages);

signals:
    void versionChanged();

private:
    void refresh();
    QProcess m_query;
    QTimer m_timer;
    QString m_version;
};
