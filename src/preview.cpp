#include "appfont.h"
#include "preview.h"
#include "drawing.h"
#include "engine.h"
#include <QAbstractTextDocumentLayout>
#include <QTextDocument>
#include <algorithm>

namespace {
class PreviewText : public QTextDocument {
    QVariant loadResource(int, const QUrl &) override { return {}; }
};
}
QImage renderMapPreview(const Engine &engine, QSize maximum, qreal minimumStroke) {
    maximum = maximum.boundedTo(QSize(4096,4096)).expandedTo(QSize(32,32));
    const QRectF bounds = engine.bounds().adjusted(-32,-32,32,32);
    const qreal scale = std::min({2., maximum.width()/bounds.width(), maximum.height()/bounds.height()});
    QImage image(QSize(qMax(1,int(bounds.width()*scale)),qMax(1,int(bounds.height()*scale))), QImage::Format_ARGB32_Premultiplied);
    image.fill(engine.canvasColor());
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    painter.scale(scale,scale); painter.translate(-bounds.topLeft());
    // Keep fine strokes visible after a thumbnail is scaled down. Cap the
    // adjustment in map coordinates so dense branches don't merge together.
    const auto appearance = [&](int id) {
        auto style = engine.appearance(id);
        const auto width = std::min(qreal(14), minimumStroke / scale);
        if (style.branchWidth > 0) style.branchWidth = std::max(style.branchWidth, width);
        if (style.borderWidth > 0) style.borderWidth = std::max(style.borderWidth, width);
        return style;
    };
    const auto &nodes=engine.nodes();
    const bool vertical=engine.layout()=="Vertical", compact=engine.layout()=="Compact";
    QSet<int> visible(engine.visibleIds().begin(),engine.visibleIds().end());
    QHash<int,int> reachBelow;
    for(auto it=nodes.cbegin(); it!=nodes.cend(); ++it) {
        int id=it.key();
        for(int guard=0; nodes.contains(id) && guard<64; ++guard) {
            if(reachBelow.contains(id)) break;
            int pending=-1, below=0;
            for(int child:nodes[id].children) if(nodes.contains(child)) {
                const int childReach=reachBelow.value(child,-1);
                if(childReach<0) { pending=child; break; }
                below=std::max(below,1+childReach);
            }
            if(pending>=0) { id=pending; continue; }
            reachBelow.insert(id,below);
            id=nodes[id].parent;
        }
    }
    for(int id:engine.visibleIds()) {
        const auto &n=nodes[id]; if(!visible.contains(n.parent)) continue;
        const auto r=n.rect, parent=nodes[n.parent].rect;
        const auto style=appearance(id);
        QPointF a,b;
        if(vertical) { a={parent.center().x(),parent.bottom()}; b={r.center().x(),r.top()}; }
        else if(compact) { a={parent.left()+12,parent.bottom()}; b={r.left(),r.center().y()}; }
        else { const bool left=engine.manual() && r.center().x()<parent.center().x();
            a={left ? parent.left():parent.right(),parent.center().y()};
            b={left ? r.right():r.left(),r.center().y()}; }
        if(!vertical) {
            if(style.shape==NodeShape::Underline) b.setY(r.bottom());
            if(!compact && engine.appearance(n.parent).shape==NodeShape::Underline) a.setY(parent.bottom());
        }
        const bool docked=MapDrawing::dockedBranch(engine.branchStyle());
        if(MapDrawing::artisticBranch(engine.branchStyle()) && !docked) {
            if(engine.appearance(n.parent).shape==NodeShape::Underline)
                a=MapDrawing::seatOnTrunk(a,parent,vertical);
            if(style.shape==NodeShape::Underline) b=MapDrawing::seatOnTrunk(b,r,false);
        }
        if(style.branchWidth>0) {
            if(docked)
                MapDrawing::paintBranches(painter,MapDrawing::dockedGeometry(a,b,engine.branchStyle(),vertical,compact,
                    style.branch,engine.canvasColor(),style.branchWidth,reachBelow.value(id),quint32(id),scale));
            else if(MapDrawing::artisticBranch(engine.branchStyle()))
                MapDrawing::paintBranches(painter,MapDrawing::branchGeometry(a,b,engine.branchStyle(),
                    vertical || compact,style.branch,engine.canvasColor(),style.branchWidth,reachBelow.value(n.parent),quint32(id),scale,reachBelow.value(id)));
            else {
                painter.setPen(QPen(style.branch,style.branchWidth,style.branchStroke));
                painter.drawPolyline(MapDrawing::edgePath(a,b,compact || engine.branchStyle()=="Angular",vertical || compact));
            }
        }
    }
    for(const auto &link:engine.connections()) if(visible.contains(link.first) && visible.contains(link.second)) {
        painter.setPen(QPen(QColor("#efb86f"),2));
        painter.drawPolyline(MapDrawing::edgePath(nodes[link.first].rect.center(),nodes[link.second].rect.center(),false,false));
    }
    for(int id:engine.visibleIds()) {
        const auto &n=nodes[id]; const auto r=n.rect; const auto style=appearance(id);
        painter.setPen(style.borderWidth>0 ? QPen(style.border,style.borderWidth,style.borderStyle) : QPen(Qt::NoPen));
        painter.setBrush(style.fill);
        if(style.shape==NodeShape::Underline) {
            const auto trunk=MapDrawing::trunkGeometry(r.bottomLeft(),r.bottomRight(),engine.branchStyle(),
                style.branch,engine.canvasColor(),style.branchWidth,reachBelow.value(id),quint32(id),scale);
            if(!trunk.isEmpty()) MapDrawing::paintBranches(painter,trunk);
            else {
                painter.setPen(QPen(style.branch,style.branchWidth,style.branchStroke));
                if(style.branchWidth>0) painter.drawLine(r.bottomLeft(),r.bottomRight());
            }
        } else if(style.shape!=NodeShape::Embedded) painter.drawPolygon(MapDrawing::shapePolygon(r,style.shape,style.radius));
        // Labels smaller than a few output pixels are illegible; avoid spending
        // seconds shaping thousands of texts in overview thumbnails.
        if(!n.image.empty()) painter.drawImage(n.image.rect(r),n.image.pixels);
        if(scale<.18) continue;
        const auto content=n.image.contentRect(r,engine.contentSize(n.id));
        painter.save(); painter.translate(content.topLeft());
        if(n.kind=="date") {
            painter.translate(0,(content.height()-(Calendar::size(n.calendar)*Calendar::textScale(n.text,engine.textFamily(),style.fontSize)).height())/2);
            MapDrawing::paintCalendar(painter,n.calendar,style,n.text);
        }
        else {
            if(n.task) {
                MapDrawing::paintTask(painter, QRectF(8,content.height()/2-5,10,10), style.text, n.checked, n.taskChildren>0 ? qreal(n.completedTaskChildren)/n.taskChildren : -1, style.task);
            }
            PreviewText text; QFont font(engine.textFamily()); font.setPixelSize(15);
            text.setDefaultFont(font); text.setDocumentMargin(0);
            text.setDefaultStyleSheet(QString("body,p {color:%1; margin:0;}").arg(style.text.name()));
            text.setHtml(n.text); applyMindarchyNodeSize(text,style.fontSize); text.setTextWidth(std::max(0.,content.width()-30-(n.task?20:0)));
            painter.translate(15+(n.task?20:0),std::max(8.,(content.height()-text.size().height())/2));
            QAbstractTextDocumentLayout::PaintContext context; context.palette.setColor(QPalette::Text,style.text);
            text.documentLayout()->draw(&painter,context);
        }
        painter.restore();
    }
    return image;
}
