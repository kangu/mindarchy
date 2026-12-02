#include "canvas.h"
#include <QGuiApplication>
#include <QQuickWindow>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#include <cstdio>
class CanvasTest {
public:
static QJsonObject run(const QString &path, const QString &style, double zoom) {
    Engine engine(nullptr, Engine::InitialContent::Blank);
    if (path.startsWith("fixture:")) { engine.loadFixture(path.mid(8).toInt()); engine.setBranchStyle("Sumi branch"); }
    else if (!engine.open(path)) return {{"error", engine.error()}};
    if (!style.isEmpty()) engine.setBranchStyle(style);
    MindCanvas canvas; canvas.setSize({1512,900}); canvas.setEngine(&engine);
    canvas.m_animating=false;canvas.m_animationTimer.stop();
    QRectF bounds; for(int id:engine.visibleIds()) bounds=bounds.united(engine.nodes().value(id).rect);
    canvas.m_zoom=zoom;
    canvas.m_pan=QPointF(756,450)-QPointF(bounds.center().x(),bounds.top()+450/zoom)*zoom;
    canvas.refresh();
    QVector<double> all,refresh,mesh; int rebuilt=0,newLabels=0,maxVisible=0;qsizetype maxVertices=0;
    const int steps=std::clamp(int(bounds.height()*zoom/24),100,300);
    for(int i=0;i<steps*2;++i) {
        auto revision=canvas.m_geometryRevision; auto key=canvas.m_nextTextureKey;
        QElapsedTimer timer; timer.start(); canvas.panBy(0,i<steps?-24:24);
        const double elapsed=timer.nsecsElapsed()/1e6;all.append(elapsed);
        maxVisible=std::max(maxVisible,int(canvas.m_draw.size()));
        newLabels+=canvas.m_nextTextureKey-key;
        if(revision!=canvas.m_geometryRevision) {
            ++rebuilt;refresh.append(elapsed);timer.restart();qsizetype vertices=0;
            for(const auto &edge:canvas.m_edges) for(const auto &stroke:edge.artistic) vertices+=MapDrawing::branchTriangles(stroke).size();
            for(const auto &node:canvas.m_draw) for(const auto &stroke:node.trunk) vertices+=MapDrawing::branchTriangles(stroke).size();
            mesh.append(timer.nsecsElapsed()/1e6);maxVertices=std::max(maxVertices,vertices);
        }
    }
    auto pct=[](QVector<double> v,double p){std::sort(v.begin(),v.end());return v.isEmpty()?0:v[std::min(v.size()-1,qsizetype(v.size()*p))];};
    return {{"nodes",engine.nodeCount()},{"style",engine.branchStyle()},{"zoom",zoom},{"pan_events",all.size()},{"refreshes",rebuilt},{"new_label_rasters",newLabels},{"max_visible",maxVisible},{"max_artistic_vertices",qint64(maxVertices)},
    {"pan_p95_ms",pct(all,.95)},{"pan_p99_ms",pct(all,.99)},{"pan_max_ms",pct(all,1)},
    {"refresh_p95_ms",pct(refresh,.95)},{"refresh_max_ms",pct(refresh,1)},{"tessellate_p95_ms",pct(mesh,.95)},{"tessellate_max_ms",pct(mesh,1)}};
}
};
int main(int argc,char **argv){QGuiApplication app(argc,argv);QJsonArray reports;for(double z:{.3,.78,1.2}) for(QString style:{QString(),QString("Rounded")}) reports.append(CanvasTest::run(QString::fromLocal8Bit(argv[1]),style,z)); auto bytes=QJsonDocument(reports).toJson();fwrite(bytes.data(),1,bytes.size(),stdout);}
