#include "engine.h"
#include "appfont.h"
#include "preview.h"
#include "drawing.h"
#include <QFile>
#include <cmath>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
class PreviewTest : public QObject {
    Q_OBJECT
private slots:
    void pastedTextUsesBranchFont() {
        QTextDocument doc;
        QFont base(mindarchyTextFamily()); base.setPixelSize(20); doc.setDefaultFont(base);
        QTextCursor seed(&doc);
        QTextCharFormat branch; branch.setFontFamilies({base.family()}); branch.setFontWeight(QFont::Bold);
        seed.insertText("Branch", branch);
        const QString incoming="<span style=\"font-family:Papyrus;font-size:40pt;color:#ff00aa\">pasted</span>";
        QTextDocument foreign; foreign.setHtml(incoming);
        insertBranchPlainText(doc, doc.toPlainText().size(), doc.toPlainText().size(), foreign.toPlainText(), 16, QColor("#112233"));
        QCOMPARE(doc.toPlainText(), QString("Branchpasted"));
        QTextCursor cursor(&doc); cursor.setPosition(doc.toPlainText().size()-1);
        const auto format=cursor.charFormat();
        QCOMPARE(format.font().family(), base.family());
        QCOMPARE(format.fontWeight(), int(QFont::Bold));
        QCOMPARE(format.foreground().color(), QColor("#112233"));
        QCOMPARE(format.property(QTextFormat::FontPixelSize).toInt(), 16);
    }
    void automaticFontSizeFollowsHierarchy() {
        Engine e(nullptr,Engine::InitialContent::Blank);
        const QString rich="<span style='font-size:48pt;font-weight:700;font-style:italic'>Same title</span>";
        QVector<int> ids{1};
        QVERIFY(e.setText(1,rich));
        for(int i=0;i<8;++i) { e.addChild(); ids.append(e.selectedId()); QVERIFY(e.setText(e.selectedId(),rich)); }
        for(int depth=0;depth<ids.size();++depth) {
            const int id=ids[depth]; e.select(id);
            QCOMPARE(e.selectedStyle()["fontSize"].toInt(),mindarchyNodeFontSize(depth));
            QVERIFY(e.selectedStyle()["bold"].toBool()); QVERIFY(e.selectedStyle()["italic"].toBool());
            QCOMPARE(e.contentSize(id),e.previewContentSize(id,rich));
            if(depth>0) QVERIFY(e.contentSize(id).width()<=e.contentSize(ids[depth-1]).width());
        }
        const auto small=e.contentSize(ids[4]);
        e.moveNode(ids[4],1); QCOMPARE(e.appearance(ids[4]).fontSize,18);
        QVERIFY(e.contentSize(ids[4]).width()>small.width());
        QCOMPARE(e.appearance(ids[5]).fontSize,17);
        e.undo(); QCOMPARE(e.contentSize(ids[4]),small);
        QTemporaryDir dir; const auto path=dir.filePath("depth.omm"); QVERIFY(e.save(path));
        Engine loaded; QVERIFY(loaded.open(path));
        for(int id:ids) QCOMPARE(loaded.contentSize(id),e.contentSize(id));
        QVERIFY(!renderMapPreview(loaded,QSize(900,600)).isNull());
        QTextDocument doc; doc.setHtml(rich); applyMindarchyNodeSize(doc,14);
        QTextCursor cursor(&doc); cursor.movePosition(QTextCursor::NextCharacter,QTextCursor::KeepAnchor);
        QCOMPARE(cursor.charFormat().font().pixelSize(),14);
        QVERIFY(cursor.charFormat().fontItalic());
    }

    void artisticGeometryIsStableAndThemeAware() {
        using namespace MapDrawing;
        const QStringList styles=branchStyles(); QCOMPARE(styles.size(),10);
        QSet<QByteArray> rendered;
        for(const auto &style:styles.mid(2,5)) {
            for(bool vertical:{false,true}) for(bool reversed:{false,true}) {
                const QPointF a(20,40),b=vertical?QPointF(140,300):QPointF(reversed?-240:300,150);
                const auto light=branchGeometry(a,b,style,vertical,QColor("#56836c"),Qt::white,2,1,17);
                const auto dark=branchGeometry(a,b,style,vertical,QColor("#56836c"),QColor("#15231d"),2,1,17);
                QVERIFY(!light.isEmpty()); QCOMPARE(light.first().path.first(),a); QCOMPARE(light.first().path.last(),b);
                QVERIFY(dark.first().color.lightnessF()>light.first().color.lightnessF());
                const auto again=branchGeometry(a,b,style,vertical,QColor("#56836c"),Qt::white,2,1,17);
                QCOMPARE(light.size(),again.size());
                for(int i=0;i<light.size();++i) {
                    QCOMPARE(light[i].path,again[i].path);
                    const auto mesh=branchTriangles(light[i]); QVERIFY(!mesh.isEmpty()); QCOMPARE(mesh.size()%3,0);
                    for(const auto &p:mesh) QVERIFY(std::isfinite(p.x())&&std::isfinite(p.y()));
                }
                const auto low=branchGeometry(a,b,style,vertical,QColor("#56836c"),Qt::white,2,1,17,.2);
                QVERIFY(low.size()<light.size()); QCOMPARE(low.first().path,light.first().path);
            }
            const auto trunk=trunkGeometry({10,80},{210,80},style,QColor("#56836c"),Qt::white,2,2,17);
            QVERIFY(!trunk.isEmpty()); QCOMPARE(trunk.first().path.first(),QPointF(10,80)); QCOMPARE(trunk.first().path.last(),QPointF(210,80));
            QCOMPARE(trunk.first().startWidth,trunk.first().endWidth);
            QVERIFY(trunkGeometry({10,80},{210,80},style,Qt::black,Qt::white,0,2,1).isEmpty());
            const auto lowTrunk=trunkGeometry({10,80},{210,80},style,QColor("#56836c"),Qt::white,2,2,17,.2);
            QVERIFY(lowTrunk.size()<=trunk.size());
            QCOMPARE(seatOnTrunk({210,80},QRectF(10,40,200,40),false),QPointF(198,80));
            const auto twig=branchGeometry({20,40},{300,150},style,false,QColor("#56836c"),Qt::white,1.5,0,17);
            const auto limb=branchGeometry({20,40},{300,150},style,false,QColor("#56836c"),Qt::white,1.5,4,17,1,0);
            QCOMPARE(twig.first().startWidth,twig.first().endWidth);
            QVERIFY(limb.first().startWidth>limb.first().endWidth);
            QCOMPARE(limb.first().endWidth,twig.first().startWidth);
            const auto deepTwig=branchGeometry({20,40},{300,150},style,false,QColor("#56836c"),Qt::white,1.5,0,17);
            QCOMPARE(deepTwig.first().startWidth,twig.first().startWidth);
            QCOMPARE(seatOnTrunk({110,80},QRectF(10,40,200,40),true),QPointF(110,76.5));
            QVERIFY(branchGeometry({0,0},{0,0},style,false,Qt::black,Qt::white,2,1,1).isEmpty());
            QVERIFY(branchGeometry({0,0},{80,30},style,false,Qt::black,Qt::white,0,1,1).isEmpty());
            QImage image(360,220,QImage::Format_ARGB32_Premultiplied); image.fill(Qt::white);
            QPainter painter(&image); painter.setRenderHint(QPainter::Antialiasing);
            paintBranches(painter,branchGeometry({20,40},{330,170},style,false,QColor("#56836c"),Qt::white,2,1,17));
            painter.end(); rendered.insert(QByteArray(reinterpret_cast<const char *>(image.constBits()),image.sizeInBytes()));
        }
        QCOMPARE(rendered.size(),5);
    }
    void dockedConnectionsAttachBesideTopics() {
        using namespace MapDrawing;
        const QColor tint("#5BC0F2"), sky("#05070C");
        // The farthest any stroke reaches past a line, measured outward along `way`.
        auto reach=[](const QVector<BranchStroke> &strokes,QPointF way) {
            qreal most=-1e9;
            for(const auto &stroke:strokes) if(stroke.color.alphaF()>.6)
                for(const auto &p:branchTriangles(stroke)) most=std::max(most,QPointF::dotProduct(p,way));
            return most;
        };
        for(const auto &style:QStringList{"Light beam","Orbit","Flight path"}) {
            QVERIFY(dockedBranch(style)); QVERIFY(artisticBranch(style));
            for(int layout=0;layout<3;++layout) for(bool reversed:{false,true}) for(int below:{0,1,4}) {
                const bool vertical=layout==1, compact=layout==2; if(compact && reversed) continue;
                const QPointF a(0,0), b=vertical?QPointF(reversed?-150:150,90):compact?QPointF(44,120):QPointF(reversed?-120:120,80);
                const auto strokes=dockedGeometry(a,b,style,vertical,compact,tint,sky,1.5,below,17);
                QVERIFY(!strokes.isEmpty());
                for(const auto &stroke:strokes) for(const auto &p:branchTriangles(stroke))
                    QVERIFY(std::isfinite(p.x()) && std::isfinite(p.y()));
                // Solid shapes stop at the topic's edge instead of running under its text.
                const QPointF way=vertical?QPointF(0,1):QPointF(reversed?-1:1,0);
                QVERIFY2(reach(strokes,way)<=QPointF::dotProduct(b,way)+.01,qPrintable(style));
                QVERIFY(dockedGeometry(a,b,style,vertical,compact,tint,sky,1.5,below,17,.2).size()<strokes.size());
            }
            // Links with no room for a dock, and hidden links.
            QVERIFY(!dockedGeometry({0,0},{8,200},style,false,false,tint,sky,1.5,2,1).isEmpty());
            QVERIFY(dockedGeometry({0,0},{120,40},style,false,false,tint,sky,0,2,1).isEmpty());
            QVERIFY(dockedGeometry({5,5},{5,5},style,false,false,tint,sky,1.5,2,1).isEmpty());
            // Dashes stay bounded on extreme manual offsets.
            QVERIFY(dockedGeometry({0,0},{90000,40000},style,false,false,tint,sky,1.5,2,1).size()<100);
        }
        QVERIFY(dockedGeometry({0,0},{120,40},"Living oak",false,false,tint,sky,1.5,2,1).isEmpty());
        QCOMPARE(dockedGeometry({0,0},{120,40},"Orbit",false,false,tint,sky,1.5,3,1).size(),
                 dockedGeometry({0,0},{120,40},"Orbit",false,false,tint,sky,1.5,1,1).size()+4);
    }
    void artisticStyleRoundTripAndUndo() {
        QTemporaryDir directory;
        for (const QString name : {"Botanical graphite", "Living oak", "Sumi branch", "Silver birch", "Elven filigree", "Light beam", "Orbit", "Flight path"}) {
            Engine engine; engine.loadFixture(8); engine.setManual(true);
            const auto rect=engine.nodes()[2].rect;
            engine.setBranchStyle(name);
            QCOMPARE(engine.branchStyle(), name);
            QCOMPARE(engine.nodes()[2].rect,rect);
            engine.undo(); QCOMPARE(engine.branchStyle(),QString("Rounded"));
            engine.redo(); QCOMPARE(engine.branchStyle(),name);
            const auto path=directory.filePath("style.omm");
            QVERIFY(engine.save(path)); Engine loaded; QVERIFY(loaded.open(path));
            QCOMPARE(loaded.branchStyle(),name);
            for (const QString layout : {"Horizontal", "Vertical", "Compact"}) {
                loaded.setLayout(layout);
                QVERIFY(!renderMapPreview(loaded,QSize(512,512)).isNull());
            }
        }
    }

    void embeddedImageIsPainted() {
        Engine engine(nullptr,Engine::InitialContent::Blank);
        QImage pixels(80,40,QImage::Format_RGB32); pixels.fill(QColor("#ff0000"));
        NodeImage image; QVERIFY(NodeImage::importPixels(pixels,image)); QVERIFY(engine.setImage(1,image));
        const auto preview=renderMapPreview(engine); int red=0;
        for(int y=0;y<preview.height();++y) for(int x=0;x<preview.width();++x) {
            const auto c=preview.pixelColor(x,y); if(c.red()>245 && c.green()<10 && c.blue()<10) ++red;
        }
        QVERIFY(red>1000);
    }
    void plainJsonRoundTripAndFreshPreview() {
        QTemporaryDir dir;
        Engine engine; engine.loadFixture(3); engine.select(2);
        QVERIFY(engine.setNodeKind(2,"date"));
        QVERIFY(engine.configureDateNode(2,"month","2026-09-01"));
        QVERIFY(engine.setDateEntry(2,"2026-09-08","125.50"));
        QVERIFY(engine.setDateEntry(2,"2026-09-09","24.50"));
        auto path=dir.filePath("Unicode café map.omm");
        QVERIFY(engine.save(path));
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
        auto json=QJsonDocument::fromJson(file.readAll());
        file.close(); // Windows cannot atomically replace a file held open by this reader.
        QVERIFY(json.isObject()); QCOMPARE(json.object()["format"].toString(),QString("mindarchy"));
        Engine loaded; QVERIFY(loaded.open(QUrl::fromLocalFile(path).toString()));
        QCOMPARE(loaded.dateEntry(2,"2026-09-08"),QString("125.50"));
        const auto before=renderMapPreview(loaded);
        QVERIFY(!before.isNull()); QVERIFY(before.width()<=1600); QVERIFY(before.height()<=1000);
        QVERIFY(loaded.setDateEntry(2,"2026-09-08","200"));
        QVERIFY(loaded.save(path)); QVERIFY(engine.open(path));
        QVERIFY(before!=renderMapPreview(engine));
        QVERIFY(QFile::copy(path,dir.filePath("same.json")));
        Engine legacy; QVERIFY(legacy.open(dir.filePath("same.json")));
        QCOMPARE(renderMapPreview(engine),renderMapPreview(legacy));
    }
    void menuPreviewPreservesMapAndEmphasizesFineLines() {
        Engine engine;
        engine.loadFixture(15);
        const QSize size(208,136);
        const auto original = renderMapPreview(engine, size);
        const auto thumbnail = renderMapPreview(engine, size, 3.2);
        QCOMPARE(thumbnail.size(), original.size());
        QVERIFY(thumbnail != original);
        QCOMPARE(renderMapPreview(engine, size), original);
    }
    void boundsAndLayouts() {
        Engine engine;
        for(auto layout:{"Horizontal","Vertical","Compact"}) {
            engine.setLayout(layout);
            const auto image=renderMapPreview(engine,QSize(256,256));
            QVERIFY(!image.isNull()); QVERIFY(image.width()<=256); QVERIFY(image.height()<=256);
        }
        engine.loadFixture(10000);
        auto overview=renderMapPreview(engine,QSize(512,512));
        QVERIFY(!overview.isNull()); QVERIFY(overview.width()<=512); QVERIFY(overview.height()<=512);
    }
};
QTEST_MAIN(PreviewTest)
#include "preview_test.moc"
