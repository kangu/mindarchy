#include "documentrecovery.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <cstdio>
class Draft : public QObject {
    Q_OBJECT
public:
    QVariantMap state;
    Q_INVOKABLE QVariant recoveryDraft() { return state; }
    Q_INVOKABLE void restoreRecoveryDraft(QVariant) {}
};
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    if(argc!=2) return 2;
    QTemporaryDir dir;
    Engine engine(nullptr,Engine::InitialContent::Blank);
    engine.setRecentDirectory(dir.path());
    QString path=QString::fromLocal8Bit(argv[1]);
    if(path.startsWith("fixture:")) engine.loadFixture(path.mid(8).toInt());
    else if(!engine.open(path)) return 3;
    MindCanvas canvas; canvas.setSize({1512,900});canvas.setEngine(&engine);
    Draft draft;
    DocumentRecovery recovery(&engine,&draft,&canvas,dir.filePath("test.recovery"));
    canvas.initializeView();QCoreApplication::processEvents();
    QVector<double> times; int writes=0;
    auto bytes=[&] {QFile f(dir.filePath("test.recovery")); if (!f.open(QIODevice::ReadOnly)) return QByteArray();return f.readAll();};
    auto previous=bytes();
    for(int i=0;i<50;++i) {
        canvas.panBy(0,-24);
        QElapsedTimer t;t.start(); if(!recovery.checkpoint()) return 4;
        times.append(t.nsecsElapsed()/1e6);
        auto current=bytes();if(current!=previous) ++writes; previous=current;
    }
    std::sort(times.begin(),times.end());
    const auto result=QJsonDocument(QJsonObject{{"nodes",engine.nodeCount()},{"checkpoints",50},
        {"snapshot_changes",writes},{"p95_ms",times[47]},{"max_ms",times.last()},
        {"snapshot_bytes",previous.size()},{"measurement","Actual DocumentRecovery checkpoint with changing camera, no content edits; draft provider is a stub; no UI/frame timing."}}).toJson();
    fwrite(result.data(),1,result.size(),stdout);
}
#include "probe.moc"
