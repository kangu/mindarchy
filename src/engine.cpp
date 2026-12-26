#include "drawing.h"
#include "manualplacement.h"
#include "appfont.h"
#include "noderesources.h"
#include "recentdocuments.h"
#include <QDesktopServices>
#include "engine.h"
#include "searchmatch.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QTextCursor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextDocument>
#include <QTextFragment>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr int MaxNodes = 10000, MaxText = 16384, MaxDepth = 512;
// Structural validation is independent of layout, visibility, and text measurement.
// In particular, folded or disconnected branches must never escape these checks.
QString structureError(const QHash<int,MapNode> &nodes, const QVector<QPair<int,int>> &connections) {
    if(nodes.isEmpty() || nodes.size()>MaxNodes) return QStringLiteral("Invalid node count.");
    const auto root=nodes.constFind(1);
    if(root==nodes.cend() || root->parent!=-1) return QStringLiteral("Root node 1 is missing or invalid.");
    for(auto it=nodes.cbegin();it!=nodes.cend();++it) {
        if(it.key()<1 || it.key()>1000000000 || it->id!=it.key()) return QStringLiteral("Invalid node identity.");
        if(it.key()!=1 && (it->parent<1 || !nodes.contains(it->parent))) return QStringLiteral("A node is detached or has a missing parent.");
    }
    QSet<int> visited;
    QVector<QPair<int,int>> pending{{1,0}};
    while(!pending.isEmpty()) {
        const auto [id,depth]=pending.takeLast();
        const auto node=nodes.constFind(id);
        if(node==nodes.cend() || visited.contains(id) || depth>MaxDepth)
            return QStringLiteral("Tree contains a cycle, duplicate child, missing node, or excessive depth.");
        visited.insert(id);
        for(int child:node->children) {
            const auto target=nodes.constFind(child);
            if(target==nodes.cend() || target->parent!=id) return QStringLiteral("Parent and child links disagree.");
            pending.append({child,depth+1});
        }
    }
    if(visited.size()!=nodes.size()) return QStringLiteral("Tree contains disconnected nodes.");
    QSet<QPair<int,int>> edges;
    for(auto edge:connections) {
        if(edge.first>edge.second) std::swap(edge.first,edge.second);
        if(edge.first==edge.second || !nodes.contains(edge.first) || !nodes.contains(edge.second) || edges.contains(edge))
            return QStringLiteral("Invalid relationship endpoint or duplicate relationship.");
        edges.insert(edge);
    }
    return {};
}
// Qt serializes the editor's default family on body. Keep that default
// inherited from the theme; explicit font choices remain on text spans.
QString inheritedThemeFont(QString html, const QString &family) {
    if (!html.contains(QStringLiteral("qrichtext"))) return html;
    const QRegularExpression body(QStringLiteral("<body\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    const auto match=body.match(html);
    if (!match.hasMatch()) return html;
    QString tag=match.captured();
    const QRegularExpression declaration(QStringLiteral("font-family:\\s*['\"]?")
        +QRegularExpression::escape(family)+QStringLiteral("['\"]?\\s*;"));
    tag.remove(declaration);
    html.replace(match.capturedStart(),match.capturedLength(),tag);
    return html;
}

QString localPath(const QString &path) {
    return path.startsWith("file:") ? QUrl(path).toLocalFile() : path;
}
bool validLayout(const QString &s) {
    return s == "Horizontal" || s == "Vertical" || s == "Compact";
}
bool validSpacing(const QString &s) { return s == "Narrow" || s == "Standard" || s == "Wide"; }
bool validBranch(const QString &s) { return MapDrawing::branchStyles().contains(s); }
QStringList sentenceSegments(const QString &html) {
    QTextDocument document;
    document.setHtml(html);
    const QString plain = document.toPlainText().simplified();
    if (plain.isEmpty()) return {};

    QStringList result;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Sentence, plain);
    finder.toStart();
    int start = 0;
    for (int boundary = finder.toNextBoundary(); boundary >= 0; boundary = finder.toNextBoundary()) {
        if (boundary <= start) continue;
        const QString segment = plain.mid(start, boundary - start).trimmed();
        if (!segment.isEmpty()) result.append(segment);
        start = boundary;
    }
    const QString tail = plain.mid(start).trimmed();
    if (!tail.isEmpty()) result.append(tail);
    return result;
}
bool validNodeStyle(const QVariantMap &s) {
    for (auto it=s.begin(); it!=s.end(); ++it) {
        const QString k=it.key(); const QVariant v=it.value();
        if (QStringList{"fill","border","branch","textColor"}.contains(k)) {
            if (v.metaType().id()!=QMetaType::QString || !QColor(v.toString()).isValid()) return false;
        } else {
            bool ok=false; double n=v.toDouble(&ok);
            if (!ok || !std::isfinite(n) || v.metaType().id()==QMetaType::Bool || v.metaType().id()==QMetaType::QString) return false;
            if (k=="shape") { if (n<0 || n>7 || std::floor(n)!=n) return false; }
            else if (k=="borderStyle" || k=="branchStroke") { if (n<1 || n>3 || std::floor(n)!=n) return false; }
            else if (k=="width") { if (n!=0 && (n<70 || n>1200)) return false; }
            else if (k=="radius") { if(n<0 || n>1000) return false; }
            else if (k=="borderWidth" || k=="branchWidth") { if(n<0 || n>20) return false; }
            else return false;
        }
    }
    return true;
}
} // namespace
Engine::Engine(QObject *parent, InitialContent content) : QObject(parent) {
    if(content==InitialContent::Blank) {
        m_themeId = Themes::defaultId();
        MapNode root; root.id=1; root.text="Central idea";
        m_nodes.insert(1,root); m_nextId=2;
        rebuild(); m_savedBytes = documentBytes(); return;
    }
    const QStringList labels = {"Mindarchy",     "Layout engine",       "Interaction",
                                "Document",        "Measured text",       "Horizontal / vertical",
                                "Compact outline", "Keyboard navigation", "Drag to reparent",
                                "Fold a branch",   "Local JSON files",    "Undo / redo",
                                "Tasks and notes", "Try 1,000 nodes",     "Inspect layout time"};
    for (int i = 0; i < labels.size(); ++i) {
        MapNode n;
        n.id = i + 1;
        n.parent = i == 0 ? -1 : (i <= 3 ? 1 : (i <= 6 ? 2 : (i <= 9 ? 3 : 4)));
        n.text = labels[i];
        if (n.id == 12) {
            n.task = true;
            n.checked = true;
        }
        if (n.id == 13) {
            n.task = true;
            n.notes = "Use the inspector to keep supporting details with an idea.";
        }
        m_nodes.insert(n.id, n);
        if (n.parent != -1)
            m_nodes[n.parent].children.append(n.id);
    }
    m_nextId = labels.size() + 1;
    rebuild();
    m_savedBytes = documentBytes();
}
Engine::State Engine::state() const {
    return {m_nodes,  m_connections, m_layout, m_spacing, m_branchStyle, m_themeId,
            m_manual, m_selected,    m_nextId, m_selection, m_handoffSessions,
            m_handoffCollectionId, m_codingSessionVisualStates};
}
bool Engine::restore(const State &s) {
    const auto error=structureError(s.nodes,s.connections);
    if(!error.isEmpty()) return fail("Change cancelled: "+error);
    ++m_documentRevision;
    m_nodes = s.nodes;
    m_connections = s.connections;
    m_layout = s.layout;
    m_spacing = s.spacing;
    m_branchStyle = s.branchStyle;
    m_themeId = s.themeId;
    m_manual = s.manual;
    m_selected = s.selected;
    m_nextId = s.nextId;
    m_selection = s.selection;
    m_handoffSessions = s.handoffSessions;
    m_handoffCollectionId = s.handoffCollectionId;
    m_codingSessionVisualStates = s.codingSessionVisualStates;
    m_error.clear();
    return rebuild();
}
void Engine::setViewOnly(bool value) {
    if (m_viewOnly == value) return;
    m_viewOnly = value;
    if (m_viewFolds.isEmpty()) emit changed();
    else {
        m_viewFolds.clear();
        rebuild();
    }
}

// Only local commands require edit access. Loading a document and applying
// incoming changes must keep working while this device is a viewer.
bool Engine::beginLocalEdit() {
    if (m_viewOnly) return false;
    checkpoint();
    return true;
}
void Engine::checkpoint() {
    rememberEdit();
    ++m_documentRevision;
    m_undo.append(state());
    m_redo.clear();
    m_error.clear();
    // Bounded copy-on-write snapshots: at most 40 commands and 200k retained node records.
    int retained = 0;
    for (const auto &s : m_undo)
        retained += s.nodes.size();
    while (m_undo.size() > 1 && (m_undo.size() > 40 || retained > 200000)) {
        retained -= m_undo.first().nodes.size();
        m_undo.removeFirst();
    }
}
void Engine::rememberEdit() {
    // Keep the command's starting state through intermediate layout passes.
    // A rejected edit must also restore redo entries cleared by checkpoint().
    m_editRollback=EditRollback{state(),m_undo,m_redo};
}
bool Engine::fail(const QString &text) {
    m_error = text;
    emit changed();
    return false;
}
bool Engine::isDescendant(int node, int ancestor) const {
    if (!m_nodes.contains(node) || !m_nodes.contains(ancestor))
        return false;
    int p = m_nodes[node].parent;
    for (int i = 0; p != -1 && i <= m_nodes.size(); ++i) {
        if (p == ancestor)
            return true;
        p = m_nodes.value(p).parent;
    }
    return false;
}
QVariantList Engine::selection() const {
    QVariantList result;
    for (int id : m_visible)
        if (m_selection.contains(id))
            result.append(id);
    return result;
}
QVariantList Engine::outline() const {
    QVariantList result;
    result.reserve(m_visible.size());
    for (int id : m_visible) {
        const auto &n = m_nodes[id];
        result.append(QVariantMap{{"id", id},
                                  {"text", n.kind=="date" ? QString("Date · ")+Calendar::title(n.calendar) : m_textCache.value(id).plainText},
                                  {"depth", n.depth},
                                  {"folded", isFolded(n)},
                                  {"hasChildren", !n.children.isEmpty()},
                                  {"task", n.task},
                                  {"checked", n.checked},
                                  {"selected", m_selection.contains(id)}});
    }
    return result;
}
bool Engine::measureText(const QString &text, bool task, TextMeasure &result, double fixedWidth, QString family, int depth) const {
    QTextDocument doc;
    QFont font(family.isEmpty() ? textFamily() : family, 11);
    font.setPixelSize(15);
    doc.setDefaultFont(font);
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet("body,p {color:#e9eff4; margin:0;} a {color:#8be4cf;}");
    doc.setHtml(text);
    // Some font backends clamp extreme requested sizes to small fallback glyphs.
    // Reject the parsed declaration as well as the resulting layout dimensions.
    for (auto block = doc.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QFont runFont = it.fragment().charFormat().font();
            if (runFont.pixelSize() > 4096 || runFont.pointSizeF() > 3072)
                return false;
        }
    }
    applyMindarchyNodeSize(doc,mindarchyNodeFontSize(depth));
    doc.setTextWidth(-1);
    const double idealWidth = doc.idealWidth();
    if (!std::isfinite(idealWidth))
        return false;
    const double width = fixedWidth > 0 ? std::max(20., fixedWidth - 30 - (task ? 20 : 0)) : std::min(std::ceil(idealWidth), 260.0);
    doc.setTextWidth(width);
    const QSizeF measured = doc.size();
    const double height = std::max(22.0, measured.height()) + 20;
    if (!std::isfinite(measured.width()) || !std::isfinite(measured.height()) ||
        measured.height() < 0 || measured.width() < 0 || height > 4096)
        return false;
    result = {text, doc.toPlainText(), task, QSizeF(width + 30 + (task ? 20 : 0), height), fixedWidth, font.family(), depth};
    return true;
}
bool Engine::rebuild() {
    const auto error=structureError(m_nodes,m_connections);
    if(!error.isEmpty()) {
        if(m_editRollback && structureError(m_editRollback->before.nodes,m_editRollback->before.connections).isEmpty()) {
            auto rollback=std::move(*m_editRollback);
            m_editRollback.reset();
            m_undo=std::move(rollback.undo); m_redo=std::move(rollback.redo);
            m_textCache.clear();
            restore(rollback.before);
        }
        return fail("Change cancelled: "+error);
    }
    QElapsedTimer timer;
    timer.start();
    // Include folded descendants; task completion is document state, not visibility.
    QVector<int> taskOrder{1};
    for(int i=0;i<taskOrder.size();++i)
        for(int child:m_nodes.value(taskOrder[i]).children) taskOrder.append(child);
    for(auto it=taskOrder.crbegin();it!=taskOrder.crend();++it) {
        auto &node=m_nodes[*it];
        node.taskChildren=0; node.completedTaskChildren=0;
        if(node.kind!="text" || !node.meeting.isEmpty()) continue;
        for(int child:node.children) if(m_nodes[child].task) {
            ++node.taskChildren;
            if(m_nodes[child].checked) ++node.completedTaskChildren;
        }
        if(node.taskChildren>0) {
            node.task=true;
            node.checked=node.completedTaskChildren==node.taskChildren;
        }
    }
    m_visible.clear();
    m_branchIndices.clear();
    const auto rootChildren = m_nodes.value(1).children;
    for (int i = 0; i < rootChildren.size(); ++i)
        m_branchIndices.insert(rootChildren[i], i);
    QVector<int> pending{1};
    while (!pending.isEmpty()) {
        int id = pending.takeLast();
        auto &n = m_nodes[id];
        n.depth = n.parent < 0 ? 0 : m_nodes[n.parent].depth + 1;
        if (n.depth > 1)
            m_branchIndices.insert(id, m_branchIndices.value(n.parent));
        m_visible.append(id);
        if (!isFolded(n))
            for (auto it = n.children.crbegin(); it != n.children.crend(); ++it)
                pending.append(*it);
    }
    QSet<int> visible(m_visible.begin(), m_visible.end());
    for (auto it = m_selection.begin(); it != m_selection.end();) {
        if (!visible.contains(*it))
            it = m_selection.erase(it);
        else
            ++it;
    }
    while (!visible.contains(m_selected) && m_nodes.contains(m_selected))
        m_selected = m_nodes[m_selected].parent;
    if (m_selected != -1 && !visible.contains(m_selected))
        m_selected = 1;
    if (m_selected != -1)
        m_selection.insert(m_selected);
    const double gap =
        m_layout == "Compact" ? 32 : (m_spacing == "Narrow" ? 18 : (m_spacing == "Wide" ? 52 : 32));
    // Manual offsets need a stable base even while descendants are hidden.
    // Reserve the full tree's geometry; folding changes visibility only.
    const auto &layoutOrder = m_manual ? taskOrder : m_visible;
    bool vertical = m_layout == "Vertical";
    QHash<int, double> span;
    QVector<double> depthSize(MaxDepth + 1, 0), depthPos(MaxDepth + 1, 0);
    for (auto it = m_textCache.begin(); it != m_textCache.end();) {
        if (!m_nodes.contains(it.key()))
            it = m_textCache.erase(it);
        else
            ++it;
    }
    for (int id : layoutOrder) {
        auto &n = m_nodes[id];
        n.depth = n.parent < 0 ? 0 : m_nodes[n.parent].depth + 1;
        QSizeF size;
        auto cached = m_textCache.constFind(id);
        if (cached != m_textCache.cend() && cached->text == n.text && cached->task == n.task && cached->width == n.style.value("width").toDouble() && cached->family == textFamily() && cached->depth == n.depth)
            size = cached->size;
        else {
            TextMeasure measurement;
            if (!measureText(n.text, n.task, measurement, n.style.value("width").toDouble(),{},n.depth)) {
                // All title entry points validate before mutation; retain a safe rectangle
                // if an unsupported font backend nevertheless produces invalid geometry.
                measurement = {n.text, QString(), n.task, QSizeF(102 + (n.task ? 20 : 0), 42)};
            }
            size = measurement.size;
            m_textCache.insert(id, measurement);
        }
        if(n.kind=="date") size=Calendar::size(n.calendar)*Calendar::textScale(n.text,textFamily(),mindarchyNodeFontSize(n.depth));
        size=n.image.expanded(size);
        n.rect = QRectF(QPointF(), size);
        depthSize[n.depth] = std::max(depthSize[n.depth], vertical ? size.height() : size.width());
    }
    for (int i = 1; i < depthPos.size(); ++i)
        depthPos[i] = depthPos[i - 1] + depthSize[i - 1] + gap * 2;
    if (m_layout == "Compact") {
        double y = 0;
        for (int id : m_visible) {
            auto &n = m_nodes[id];
            n.rect.moveTopLeft(QPointF(n.depth * (gap + 24), y));
            y += n.rect.height() + gap * .5;
        }
    } else {
        for (auto it = layoutOrder.crbegin(); it != layoutOrder.crend(); ++it) {
            const auto &n = m_nodes[*it];
            double children = 0;
            if (m_manual || !isFolded(n))
                for (int child : n.children)
                    children += span[child] + gap;
            if (children)
                children -= gap;
            span[*it] = std::max(vertical ? n.rect.width() : n.rect.height(), children);
        }
        QHash<int, double> start;
        start[1] = 0;
        for (int id : layoutOrder) {
            auto &n = m_nodes[id];
            double cross =
                start[id] + (span[id] - (vertical ? n.rect.width() : n.rect.height())) * .5;
            // Each subtree owns a disjoint cross-axis band (span/start), so
            // shortening its primary-axis gap cannot overlap other branches.
            // Preserve the old base coordinates for persisted manual offsets.
            double along = depthPos[n.depth];
            if (!m_manual) {
                const auto parent = m_nodes.value(n.parent).rect;
                along = n.parent < 0 ? 0 : (vertical ? parent.bottom() : parent.right()) + gap * 2;
            }
            n.rect.moveTopLeft(vertical ? QPointF(cross, along)
                                        : QPointF(along, cross));
            double cursor = start[id];
            if (m_manual || !isFolded(n))
                for (int child : n.children) {
                    start[child] = cursor;
                    cursor += span[child] + gap;
                }
        }
    }
    m_layoutRects.clear();
    for(int id:m_visible) m_layoutRects.insert(id,m_nodes[id].rect);
    const auto mirrored = m_manual && m_layout == "Horizontal" ? manualGeometry() : QHash<int,QRectF>();
    QHash<int, QPointF> accumulatedOffsets;
    m_bounds = QRectF();
    for (int id : m_visible) {
        auto &n = m_nodes[id];
        if (!mirrored.isEmpty()) {
            n.rect = mirrored.value(id);
        } else if (m_manual) {
            QPointF offset = n.manualOffset + accumulatedOffsets.value(n.parent);
            accumulatedOffsets.insert(id, offset);
            n.rect.translate(offset);
        }
        m_bounds = m_bounds.isNull() ? n.rect : m_bounds.united(n.rect);
    }
    m_layoutMs = timer.nsecsElapsed() / 1000000.0;
    emit outlineChanged();
    emit changed();
    return true;
}
NodeAppearance Engine::appearance(int id) const {
    const auto it = m_nodes.constFind(id);
    if (it == m_nodes.cend())
        return Themes::appearance(m_themeId, 0, 0);
    auto a = Themes::appearance(m_themeId, it->depth, m_branchIndices.value(id));
    a.fontSize=mindarchyNodeFontSize(it->depth);
    const auto &s = it->style;
    if (s.contains("shape")) a.shape = NodeShape(s["shape"].toInt());
    if (s.contains("radius")) a.radius = s["radius"].toDouble();
    if (s.contains("fill")) a.fill = QColor(s["fill"].toString());
    if (s.contains("border")) a.border = QColor(s["border"].toString());
    if (s.contains("textColor")) a.text = QColor(s["textColor"].toString());
    if (s.contains("branch")) a.branch = QColor(s["branch"].toString());
    if (s.contains("borderWidth")) a.borderWidth = s["borderWidth"].toDouble();
    if (s.contains("branchWidth")) a.branchWidth = s["branchWidth"].toDouble();
    if (s.contains("borderStyle")) a.borderStyle = Qt::PenStyle(s["borderStyle"].toInt());
    if (s.contains("branchStroke")) a.branchStroke = Qt::PenStyle(s["branchStroke"].toInt());
    if(it->kind=="date" && !s.contains("shape") && (a.shape==NodeShape::Underline || a.shape==NodeShape::Embedded)) {
        a.shape=NodeShape::Rounded; a.border=a.branch; a.borderWidth=1; a.fill=canvasColor();
    }
    // Shape overrides and the Date fallback can inherit a zero radius from
    // an underline/rectangle theme. Rounded must still have curved corners.
    if (a.shape==NodeShape::Rounded && a.radius<=0)
        a.radius=NodeAppearance{}.radius;
    a.task=Themes::taskAppearance(m_themeId,a.fill.alpha() ? a.fill : canvasColor());
    return a;
}
void Engine::setLayout(QString value) {
    if (!validLayout(value) || m_layout == value)
        return;
    if (!beginLocalEdit()) return;
    m_layout = value;
    if (m_layout == "Compact")
        m_manual = false;
    rebuild();
}
void Engine::setSpacing(QString value) {
    if (m_manual || m_layout == "Compact" || !validSpacing(value) || m_spacing == value)
        return;
    if (!beginLocalEdit()) return;
    m_spacing = value;
    rebuild();
}
QStringList Engine::branchStyles() const { return MapDrawing::branchStyles(); }
void Engine::setBranchStyle(QString value) {
    if (!validBranch(value) || m_branchStyle == value)
        return;
    if (!beginLocalEdit()) return;
    m_branchStyle = value;
    emit changed();
}
void Engine::setManual(bool value) {
    if (m_layout == "Compact" || m_manual == value)
        return;
    if (!beginLocalEdit()) return;
    m_manual = value;
    rebuild();
}
void Engine::setThemeId(QString value) {
    if (value == m_themeId)
        return;
    if (!Themes::contains(value)) {
        fail("Unknown theme ID: " + value);
        return;
    }
    if (!beginLocalEdit()) return;
    m_themeId = std::move(value);
    rebuild();
}
void Engine::select(int id, bool extend) {
    if (id == -1) {
        m_selection.clear();
        m_selected = -1;
        emit changed();
        return;
    }
    if (!m_visible.contains(id))
        return;
    if (!extend)
        m_selection.clear();
    m_selection.insert(id);
    m_selected = id;
    emit changed();
}
void Engine::add(int parent, int after, QString kind, QString dateView, std::optional<QPointF> position, bool emptyText, bool createCheckpoint, bool requestEdit, const MapNode *inheritFrom, QString initialText, int before) {
    if (position && (!std::isfinite(position->x()) || !std::isfinite(position->y()) ||
        std::abs(position->x()) > 1e5 || std::abs(position->y()) > 1e5)) return;
    if (!m_nodes.contains(parent))
        return;
    if (m_nodes.size() >= MaxNodes) {
        fail("The prototype supports at most 10,000 nodes.");
        return;
    }
    int depth = 0, p = parent;
    while (p != -1) {
        ++depth;
        p = m_nodes[p].parent;
    }
    if (depth > MaxDepth) {
        fail("Maximum tree depth reached.");
        return;
    }
    const auto previousNodes=m_manual ? m_nodes : QHash<int,MapNode>();
    const auto previousVisible=m_visible;
    if (createCheckpoint && !beginLocalEdit()) return;
    MapNode n;
    n.id = m_nextId++;
    n.parent = parent;
    n.kind=kind;
    n.task=kind=="text" && (inheritFrom ? inheritFrom->task : m_nodes.value(parent).task);
    n.text = !initialText.isNull() ? std::move(initialText) : kind=="date" ? "Date" : emptyText || !m_nodes.value(parent).meetingSection.isEmpty() ? "" : "New idea";
    if (inheritFrom) n.style = inheritFrom->style;
    if(kind=="date") { n.calendar.view=dateView; n.calendar.anchor=QDate::currentDate(); }
    m_nodes.insert(n.id, n);
    auto &children = m_nodes[parent].children;
    int index = children.indexOf(after);
    if (index >= 0)
        children.insert(index + 1, n.id);
    else if (const int beforeIndex = children.indexOf(before); beforeIndex >= 0)
        children.insert(beforeIndex, n.id);
    else
        children.append(n.id);
    m_nodes[parent].folded = false;
    m_selected = n.id;
    m_selection = {n.id};
    if(!rebuild()) return;
    if (m_manual) {
        QHash<int,QPointF> desired;
        const auto correction=previousNodes[parent].rect.center()-m_nodes[parent].rect.center();
        for(int id:m_visible)
            desired[id]=previousVisible.contains(id)?previousNodes[id].rect.center():m_nodes[id].rect.center()+correction;
        auto surroundings=m_nodes;
        auto surroundingIds=m_visible; surroundingIds.removeAll(n.id);
        surroundings[parent].children.removeAll(n.id);
        for(int id:surroundingIds) surroundings[id].rect.moveCenter(desired[id]);
        desired[n.id]=position ? *position : ManualPlacement::nextChildCenter(surroundings,surroundingIds,
            parent,m_nodes[n.id].rect.size(),m_layout=="Vertical",after);
        // Rebase local offsets after topology changes without moving existing nodes.
        for(int id:m_visible) {
            auto &node=m_nodes[id]; const auto base=m_layoutRects[id].center();
            if(node.parent<0) node.manualOffset=desired[id]-base;
            else if(m_layout=="Horizontal") {
                auto relative=desired[id]-desired[node.parent];
                if(node.parent!=1 && desired[node.parent].x()<desired[1].x()) relative.setX(-relative.x());
                node.manualOffset=relative-(base-m_layoutRects[node.parent].center());
            } else node.manualOffset=(desired[id]-base)-(desired[node.parent]-m_layoutRects[node.parent].center());
        }
        if(!rebuild()) return;
    }
    if(kind=="text" && requestEdit) emit editRequested(n.id);
}
void Engine::addChild() { add(m_selected); }
bool Engine::loadWelcomeTemplate(const QString &templateId) {
    const auto root = m_nodes.value(1);
    if (m_nodes.size() != 1 || m_nextId != 2 || root.text != QStringLiteral("Central idea") ||
        edited() || !m_documentPath.isEmpty())
        return false;
    if (templateId == QStringLiteral("client-planner"))
        return buildClientPlanner();
    if (templateId == QStringLiteral("meeting-agenda"))
        return buildMeetingAgenda();
    return false;
}
bool Engine::buildClientPlanner() {
    auto addNamed = [this](int parent, const QString &name) {
        select(parent);
        addChild();
        const int id = selectedId();
        if (!setText(id, name))
            return -1;
        return id;
    };
    if (!setText(1, QStringLiteral("Client planner")))
        return false;
    const int client = addNamed(1, QStringLiteral("Client"));
    const int hours = addNamed(1, QStringLiteral("Work hours"));
    const int agendas = addNamed(1, QStringLiteral("Meeting agendas"));
    const int followUps = addNamed(1, QStringLiteral("Follow-ups"));
    if (client < 0 || hours < 0 || agendas < 0 || followUps < 0)
        return false;
    if (addNamed(client, QStringLiteral("Contacts")) < 0 ||
        addNamed(client, QStringLiteral("Goals")) < 0)
        return false;
    for (const auto &label : {QStringLiteral("Upcoming meetings"), QStringLiteral("Agenda items"),
                              QStringLiteral("Decisions"), QStringLiteral("Follow-ups")})
        if (addNamed(agendas, label) < 0)
            return false;
    select(1);
    return true;
}
bool Engine::buildMeetingAgenda() {
    auto addNamed = [this](int parent, const QString &name) {
        select(parent);
        addChild();
        const int id = selectedId();
        if (!setText(id, name))
            return -1;
        return id;
    };
    if (!setText(1, QStringLiteral("Meeting agenda")))
        return false;
    for (const auto &label : {QStringLiteral("Purpose"), QStringLiteral("Attendees"),
                              QStringLiteral("Agenda items"), QStringLiteral("Decisions"),
                              QStringLiteral("Action items")})
        if (addNamed(1, label) < 0)
            return false;
    select(1);
    return true;
}
void Engine::addChildFromPointer(int parent, std::optional<QPointF> position, int beforeSibling) {
    // Free placement applies only in manual layout. Auto layout uses the sibling
    // the pointer sits in front of; -1 appends.
    if (!m_manual) position.reset();
    add(parent, -1, "text", "week", position, true, true, true, nullptr, {}, beforeSibling);
}
void Engine::addSibling() {
    if (!m_nodes.contains(m_selected))
        return;
    int parent = m_nodes.value(m_selected).parent;
    add(parent < 0 ? 1 : parent, m_selected);
}
void Engine::removeSelected() {
    QSet<int> removing = m_selection;
    removing.remove(1);
    if (removing.isEmpty())
        return;
    if (!beginLocalEdit()) return;
    int fallback = m_nodes.value(m_selected).parent;
    QVector<int> pending(removing.begin(), removing.end());
    while (!pending.isEmpty()) {
        int id = pending.takeLast();
        for (int child : m_nodes[id].children)
            if (!removing.contains(child)) {
                removing.insert(child);
                pending.append(child);
            }
    }
    while (removing.contains(fallback))
        fallback = m_nodes[fallback].parent;
    for (int id : removing) {
        int p = m_nodes[id].parent;
        if (!removing.contains(p))
            m_nodes[p].children.removeAll(id);
    }
    for (int id : removing)
        m_nodes.remove(id);
    m_connections.removeIf([&](const auto &edge) {
        return removing.contains(edge.first) || removing.contains(edge.second);
    });
    m_selected = m_nodes.contains(fallback) ? fallback : 1;
    m_selection = {m_selected};
    rebuild();
}
void Engine::toggleFold() {
    if (m_nodes.value(m_selected).children.isEmpty())
        return;
    if (m_viewOnly) {
        // A reader can inspect a folded branch without editing the shared
        // document. The sync identity survives incoming node renumbering.
        m_viewFolds.insert(m_nodes[m_selected].syncId, !selectedFolded());
        rebuild();
        return;
    }
    if (!beginLocalEdit()) return;
    m_nodes[m_selected].folded = !m_nodes[m_selected].folded;
    rebuild();
}
void Engine::toggleTask() {
    if (!m_nodes.contains(m_selected) || m_nodes.value(m_selected).kind!="text")
        return;
    setNodeKind(m_selected,m_nodes.value(m_selected).task ? "text" : "task");
}
void Engine::toggleChecked() {
    if (!m_nodes.contains(m_selected) || m_nodes.value(m_selected).kind!="text" ||
        m_nodes.value(m_selected).taskChildren>0)
        return;
    if (!beginLocalEdit()) return;
    auto &n = m_nodes[m_selected];
    n.task = true;
    n.checked = !n.checked;
    rebuild();
}
QSizeF Engine::previewTextSize(int id, const QString &text) const {
    return m_nodes.value(id).image.expanded(previewContentSize(id,text));
}
QSizeF Engine::previewContentSize(int id, const QString &text) const {
    if (!m_nodes.contains(id) || text.size() > MaxText) return {};
    TextMeasure measurement;
    if (!measureText(text, m_nodes.value(id).task, measurement, m_nodes.value(id).style.value("width").toDouble(),{},m_nodes.value(id).depth)) return {};
    return measurement.size;
}
bool Engine::setText(int id, QString text) {
    text=inheritedThemeFont(text,textFamily());
    if (!m_nodes.contains(id) || m_nodes.value(id).kind!="text")
        return false;
    if (m_nodes[id].text == text)
        return true;
    if (text.size() > MaxText) {
        fail("Node text exceeds 16,384 characters.");
        return false;
    }
    TextMeasure measurement;
    if (!measureText(text, m_nodes[id].task, measurement, m_nodes[id].style.value("width").toDouble(),{},m_nodes[id].depth))
        return fail("Node text is too tall (maximum measured height is 4,096 pixels).");
    if (!beginLocalEdit()) return false;
    m_textCache.insert(id, measurement);
    m_nodes[id].text = text;
    return rebuild();
}
int Engine::selectedSentenceCount() const {
    if (!m_nodes.contains(m_selected) || m_selection.size() != 1 || m_nodes.value(m_selected).kind != "text")
        return 0;
    return sentenceSegments(m_nodes.value(m_selected).text).size();
}
bool Engine::splitSelectedIntoSentences() {
    if (!m_nodes.contains(m_selected) || m_selection.size() != 1 || m_nodes.value(m_selected).kind != "text")
        return false;
    const int id = m_selected;
    const MapNode source = m_nodes.value(id);
    const QStringList sentences = sentenceSegments(source.text);
    if (sentences.size() < 2)
        return false;
    const int extraNodes = sentences.size() - 1;
    if (m_nodes.size() + extraNodes > MaxNodes)
        return fail("Splitting this text would exceed the 10,000 node limit.");
    for (const QString &sentence : sentences) {
        TextMeasure measurement;
        if (sentence.size() > MaxText ||
            !measureText(sentence, source.task, measurement, source.style.value("width").toDouble(), {}, source.depth))
            return fail("One or more sentences cannot fit in a node.");
    }

    QHash<int, QPointF> previousCenters;
    if (m_manual)
        for (int visibleId : m_visible)
            previousCenters.insert(visibleId, m_nodes.value(visibleId).rect.center());
    QSignalBlocker notifications(this);
    if (!setText(id, sentences.first())) {
        notifications.unblock();
        emit changed();
        return false;
    }
    if (m_manual) {
        for (int visibleId : m_visible) {
            if (!previousCenters.contains(visibleId)) continue;
            auto &node = m_nodes[visibleId];
            const QPointF base = m_layoutRects.value(visibleId).center();
            const QPointF desired = previousCenters.value(visibleId);
            if (node.parent < 0) {
                node.manualOffset = desired - base;
            } else if (m_layout == "Horizontal") {
                auto relative = desired - previousCenters.value(node.parent, m_nodes.value(node.parent).rect.center());
                if (node.parent != 1 && previousCenters.value(node.parent, m_nodes.value(node.parent).rect.center()).x() <
                    previousCenters.value(1, m_nodes.value(1).rect.center()).x())
                    relative.setX(-relative.x());
                node.manualOffset = relative - (base - m_layoutRects.value(node.parent).center());
            } else {
                const QPointF parentDesired = previousCenters.value(node.parent, m_nodes.value(node.parent).rect.center());
                node.manualOffset = (desired - parentDesired) - (base - m_layoutRects.value(node.parent).center());
            }
        }
        if(!rebuild()) return false;
    }
    int after = id;
    for (int i = 1; i < sentences.size(); ++i) {
        add(source.parent < 0 ? 1 : source.parent, after, "text", "week", {}, true, false, false,
            &source, sentences.at(i));
        const int newId = m_selected;
        if (!m_nodes.contains(newId) || newId == id)
            return false;
        after = newId;
    }
    select(id);
    notifications.unblock();
    emit outlineChanged();
    emit changed();
    return true;
}
void Engine::setNotes(QString text) { setNodeNotes(m_selected, text); }

void Engine::setNodeNotes(int id, QString text) {
    if (!m_nodes.contains(id))
        return;
    if (m_nodes[id].notes == text)
        return;
    if (text.size() > MaxText) {
        fail("Notes exceed 16,384 characters.");
        return;
    }
    if (!beginLocalEdit()) return;
    m_nodes[id].notes = text;
    emit changed();
}
void Engine::navigate(QString direction, bool extend) {
    if (!m_nodes.contains(m_selected)) {
        select(1, extend);
        return;
    }
    direction = direction.toLower();
    const auto current = m_nodes.value(m_selected);
    int target = -1;
    QString forward = m_layout == "Vertical" ? "down" : "right",
            backward = m_layout == "Vertical" ? "up" : "left";
    if (direction == backward)
        target = current.parent;
    else if (direction == forward && !current.children.isEmpty()) {
        if (isFolded(current))
            return;
        target = current.children.first();
    } else if (m_layout == "Compact" && (direction == "up" || direction == "down")) {
        int i = m_visible.indexOf(m_selected) + (direction == "up" ? -1 : 1);
        if (i >= 0 && i < m_visible.size())
            target = m_visible[i];
    } else if (direction == "up" || direction == "down" || direction == "left" ||
               direction == "right") {
        QPointF origin = current.rect.center();
        double best = std::numeric_limits<double>::max();
        for (int id : m_visible) {
            if (id == m_selected)
                continue;
            QPointF d = m_nodes[id].rect.center() - origin;
            double along = direction == "right"  ? d.x()
                           : direction == "left" ? -d.x()
                           : direction == "down" ? d.y()
                                                 : -d.y();
            double across =
                (direction == "left" || direction == "right") ? std::abs(d.y()) : std::abs(d.x());
            if (along > 1 && across < along * 2 + 20) {
                double score = along + across * 3;
                if (score < best) {
                    best = score;
                    target = id;
                }
            }
        }
    }
    if (target >= 0)
        select(target, extend);
}
void Engine::undo() {
    if (!canUndo())
        return;
    const auto error=structureError(m_undo.last().nodes,m_undo.last().connections);
    if(!error.isEmpty()) { fail("Undo cancelled: "+error); return; }
    rememberEdit();
    m_redo.append(state());
    State s = m_undo.takeLast();
    restore(s);
}
void Engine::redo() {
    if (!canRedo())
        return;
    const auto error=structureError(m_redo.last().nodes,m_redo.last().connections);
    if(!error.isEmpty()) { fail("Redo cancelled: "+error); return; }
    rememberEdit();
    m_undo.append(state());
    State s = m_redo.takeLast();
    restore(s);
}
void Engine::loadFixture(int count) {
    if (count < 1 || count > MaxNodes) {
        fail("Fixture size must be between 1 and 10,000.");
        return;
    }
    if (!beginLocalEdit()) return;
    m_nodes.clear();
    m_connections.clear();
    m_textCache.clear();
    for (int id = 1; id <= count; ++id) {
        MapNode n;
        n.id = id;
        n.parent = id == 1 ? -1 : (id - 2) / 4 + 1;
        n.text = id == 1 ? "Mindarchy" : QString("Idea %1").arg(id);
        m_nodes.insert(id, n);
        if (n.parent != -1)
            m_nodes[n.parent].children.append(id);
    }
    m_nextId = count + 1;
    m_selected = 1;
    m_selection = {1};
    rebuild();
}
void Engine::moveNode(int id, int parent, int beforeId) {
    if (!m_nodes.contains(id) || !m_nodes.contains(parent) || id == 1 || id == parent ||
        isDescendant(parent, id)) {
        fail("A node cannot be moved into itself or a descendant.");
        return;
    }
    if (beforeId == id)
        return;
    if (beforeId != -1 && !m_nodes[parent].children.contains(beforeId)) {
        fail("Reorder target must belong to the destination parent.");
        return;
    }
    int depth = 0, p = parent;
    while (p != -1) {
        ++depth;
        p = m_nodes[p].parent;
    }
    QVector<QPair<int, int>> pending{{id, depth}};
    while (!pending.isEmpty()) {
        auto entry = pending.takeLast();
        if (entry.second > MaxDepth) {
            fail("Move would exceed maximum tree depth.");
            return;
        }
        for (int c : m_nodes[entry.first].children)
            pending.append({c, entry.second + 1});
    }
    if (!beginLocalEdit()) return;
    m_nodes[m_nodes[id].parent].children.removeAll(id);
    auto &children = m_nodes[parent].children;
    int index = children.indexOf(beforeId);
    if (index < 0)
        children.append(id);
    else
        children.insert(index, id);
    m_nodes[id].parent = parent;
    m_nodes[parent].folded = false;
    rebuild();
}
QVector<int> Engine::branchRoots(const QSet<int> &selection) const {
    QVector<int> result, pending{1};
    while(!pending.isEmpty()) {
        const int id=pending.takeLast();
        if(selection.contains(id)) { result.append(id); continue; }
        const auto children=m_nodes.value(id).children;
        for(auto it=children.crbegin();it!=children.crend();++it) pending.append(*it);
    }
    return result;
}
bool Engine::moveBranches(const QSet<int> &selection,int parent,int beforeId,QPointF delta) {
    const auto roots=branchRoots(selection);
    if(roots.isEmpty()) return false;
    if(!std::isfinite(delta.x()) || !std::isfinite(delta.y()) || std::abs(delta.x())>1e6 || std::abs(delta.y())>1e6) return false;
    if(parent<0 && !m_manual) return false;
    if(parent>=0) {
        if(!m_nodes.contains(parent)) return false;
        for(int id:roots) if(id==1 || id==parent || isDescendant(parent,id))
            return fail("Branches cannot be moved into themselves or their descendants.");
        if(beforeId>=0 && !m_nodes[parent].children.contains(beforeId)) return false;
        // A selected insertion anchor moves with the batch. Find the next
        // surviving sibling before removing any source branches.
        const auto siblings=m_nodes[parent].children;
        while(roots.contains(beforeId)) {
            const int next=siblings.indexOf(beforeId)+1;
            beforeId=next<siblings.size()?siblings[next]:-1;
        }
    }
    Engine candidate(nullptr,InitialContent::Blank); candidate.restore(state());
    if(parent<0) {
        for(int id:roots) {
            auto local=delta; const int p=m_nodes[id].parent;
            if(m_layout=="Horizontal" && p>1 && m_nodes[p].rect.center().x()<m_nodes[1].rect.center().x()) local.setX(-local.x());
            const auto offset=m_nodes[id].manualOffset+local;
            if(std::abs(offset.x())>1e6 || std::abs(offset.y())>1e6) return fail("Move exceeds manual placement limits.");
            candidate.m_nodes[id].manualOffset=offset;
        }
        if(!candidate.rebuild()) return fail(candidate.error());
    } else {
        int depth=0;
        for(int p=parent;p>=0;p=m_nodes[p].parent) ++depth;
        for(int root:roots) {
            QVector<QPair<int,int>> pending{{root,depth}};
            while(!pending.isEmpty()) {
                const auto entry=pending.takeLast();
                if(entry.second>MaxDepth) return fail("Move would exceed maximum tree depth.");
                for(int child:m_nodes[entry.first].children) pending.append({child,entry.second+1});
            }
        }
        for(int id:roots) candidate.m_nodes[candidate.m_nodes[id].parent].children.removeAll(id);
        auto &children=candidate.m_nodes[parent].children;
        int index=beforeId<0?children.size():children.indexOf(beforeId);
        for(int id:roots) { children.insert(index++,id); candidate.m_nodes[id].parent=parent; }
        candidate.m_nodes[parent].folded=false;
        if(!candidate.rebuild()) return fail(candidate.error());
        if(m_manual) {
            // Topology changes alter layout bases. Recompute local offsets so
            // unrelated branches stay put and each moved subtree stays intact.
            QHash<int,QPointF> desired;
            const QSet<int> visible(m_visible.begin(),m_visible.end());
            const auto destination=m_nodes[parent].rect;
            const auto correction=destination.center()-candidate.m_nodes[parent].rect.center();
            for(int id:candidate.m_visible) desired[id]=visible.contains(id)?m_nodes[id].rect.center():candidate.m_nodes[id].rect.center()+correction;
            const bool vertical=m_layout=="Vertical";
            const bool left=!vertical && parent!=1 && destination.center().x()<m_nodes[1].rect.center().x();
            qreal cursor=vertical?destination.center().x():destination.center().y();
            for(int child:m_nodes[parent].children) if(!roots.contains(child))
                for(int id:candidate.m_visible) if(id==child || candidate.isDescendant(id,child)) {
                    const auto size=candidate.m_nodes[id].rect.size();
                    cursor=std::max(cursor,(vertical?desired[id].x()+size.width()/2:desired[id].y()+size.height()/2)+32.);
                }
            for(int root:roots) {
                QRectF bounds;
                for(int id:m_visible) if(id==root || isDescendant(id,root)) bounds=bounds.united(m_nodes[id].rect);
                const auto rect=m_nodes[root].rect;
                QPointF shift;
                if(vertical) shift={cursor-bounds.left(),destination.bottom()+64.-rect.top()};
                else shift={left?destination.left()-64.-rect.right():destination.right()+64.-rect.left(),cursor-bounds.top()};
                for(int id:m_visible) if(id==root || isDescendant(id,root)) desired[id]=m_nodes[id].rect.center()+shift;
                cursor+=(vertical?bounds.width():bounds.height())+32.;
            }
            for(int id:candidate.m_visible) {
                auto &node=candidate.m_nodes[id];
                const auto base=candidate.m_layoutRects[id].center();
                QPointF offset;
                if(node.parent<0) offset=desired[id]-base;
                else if(m_layout=="Horizontal") {
                    auto relative=desired[id]-desired[node.parent];
                    if(node.parent!=1 && desired[node.parent].x()<desired[1].x()) relative.setX(-relative.x());
                    offset=relative-(base-candidate.m_layoutRects[node.parent].center());
                } else offset=(desired[id]-base)-(desired[node.parent]-candidate.m_layoutRects[node.parent].center());
                if(std::abs(offset.x())>1e6 || std::abs(offset.y())>1e6) return fail("Move exceeds manual placement limits.");
                node.manualOffset=offset;
            }
            if(!candidate.rebuild()) return fail(candidate.error());
        }
    }
    if(candidate.documentBytes(m_documentPath)==documentBytes()) return false;
    if (!beginLocalEdit()) return false;
    return restore(candidate.state());
}
void Engine::moveManual(int id, double dx, double dy) {
    // Offsets belong to the parent's local growth direction. Pointer movement
    // stays in world coordinates, including inside an already mirrored branch.
    if(m_layout=="Horizontal" && m_nodes.contains(id)) {
        const int parent=m_nodes.value(id).parent;
        if(parent>1 && m_nodes.value(parent).rect.center().x()<m_nodes.value(1).rect.center().x()) dx=-dx;
    }
    if (!m_manual || !m_nodes.contains(id) || !std::isfinite(dx) || !std::isfinite(dy) ||
        std::abs(dx) > 1e6 || std::abs(dy) > 1e6)
        return;
    QPointF next = m_nodes[id].manualOffset + QPointF(dx, dy);
    if (std::abs(next.x()) > 1e6 || std::abs(next.y()) > 1e6)
        return;
    if (!beginLocalEdit()) return;
    m_nodes[id].manualOffset = next;
    rebuild();
}

int Engine::handoffSessionRoot(const QString &sessionId) const {
    const int rootId = m_handoffSessions.value(sessionId).toObject().value(QStringLiteral("rootId")).toInt(0);
    return m_nodes.contains(rootId) ? rootId : 0;
}

int Engine::handoffNodeId(const QString &sessionId, const QString &nodeKey) const {
    const QJsonObject session = m_handoffSessions.value(sessionId).toObject();
    const int id = session.value(QStringLiteral("nodeIds")).toObject().value(nodeKey).toInt(0);
    const int rootId = session.value(QStringLiteral("rootId")).toInt(0);
    for (int current = id, depth = 0; current > 0 && depth <= MaxDepth; current = m_nodes.value(current).parent, ++depth) {
        if (current == rootId) return id;
        if (!m_nodes.contains(current)) break;
    }
    return 0;
}

bool Engine::applyHandoffEvent(const mindarchy::HandoffEvent &event, QString *error) {
    auto reject = [this, error](const QString &message) {
        if (error) *error = message;
        fail(message);
        return false;
    };
    if (error) error->clear();
    if (event.sessionId.trimmed().isEmpty() || event.sessionId.size() > 128
        || event.eventId.trimmed().isEmpty() || event.eventId.size() > 128 || event.sequence < 1)
        return reject(QStringLiteral("Invalid handoff event identity or sequence."));

    QJsonObject session = m_handoffSessions.value(event.sessionId).toObject();
    if (event.type == mindarchy::HandoffEventType::Started) {
        if (session.isEmpty() && event.sequence != 1)
            return reject(QStringLiteral("A coding session must start at sequence 1."));
        if (!session.isEmpty()) {
            const QJsonArray eventIds = session.value(QStringLiteral("eventIds")).toArray();
            if (eventIds.contains(event.eventId)) return true;
            return reject(QStringLiteral("Coding session already exists."));
        }
        if (event.taskTitle.trimmed().isEmpty() || event.taskTitle.size() > MaxText
            || event.requestSummary.size() > MaxText)
            return reject(QStringLiteral("Started event requires a bounded task title."));
    } else {
        if (session.isEmpty())
            return reject(QStringLiteral("Unknown coding session."));
        const int rootId = session.value(QStringLiteral("rootId")).toInt(0);
        if (!m_nodes.contains(rootId) || m_nodes.value(rootId).parent != m_handoffCollectionId)
            return reject(QStringLiteral("Coding session branch was removed from this map."));
        const QJsonArray eventIds = session.value(QStringLiteral("eventIds")).toArray();
        if (eventIds.contains(event.eventId)) return true;
        if (session.value(QStringLiteral("terminal")).toBool())
            return reject(QStringLiteral("Coding session is already complete."));
        if (event.sequence <= session.value(QStringLiteral("lastSequence")).toInt())
            return reject(QStringLiteral("Stale coding session sequence."));
    }

    QJsonObject nodeIds = session.value(QStringLiteral("nodeIds")).toObject();
    const int sessionRootId = session.value(QStringLiteral("rootId")).toInt(0);
    for (auto it = nodeIds.begin(); it != nodeIds.end();) {
        if (it.key() == QStringLiteral("session.root")) { ++it; continue; }
        const int id = it.value().toInt(0);
        bool belongs = false;
        for (int current = id, depth = 0; current > 0 && depth <= MaxDepth; current = m_nodes.value(current).parent, ++depth) {
            if (current == sessionRootId) { belongs = true; break; }
            if (!m_nodes.contains(current)) break;
        }
        if (!belongs) it = nodeIds.erase(it);
        else ++it;
    }
    QSet<QString> eventKeys;
    if (event.nodes.size() > 128)
        return reject(QStringLiteral("Too many nodes in handoff event."));
    for (const auto &node : event.nodes) {
        if (node.key.trimmed().isEmpty() || node.key.size() > 128 || node.parentKey.trimmed().isEmpty()
            || node.parentKey.size() > 128 || node.text.trimmed().isEmpty() || node.text.size() > MaxText
            || node.status.size() > MaxText || eventKeys.contains(node.key))
            return reject(QStringLiteral("Invalid or duplicate handoff node."));
        eventKeys.insert(node.key);
    }
    for (const auto &node : event.nodes) {
        if (!nodeIds.contains(node.parentKey) && !eventKeys.contains(node.parentKey)
            && !QStringList{QStringLiteral("section.summary"), QStringLiteral("section.progress"),
                            QStringLiteral("section.review"), QStringLiteral("section.changes"),
                            QStringLiteral("section.validation"), QStringLiteral("section.risks"),
                            QStringLiteral("section.followups")}.contains(node.parentKey))
            return reject(QStringLiteral("Unknown parent key in handoff node."));
        if (node.parentKey.startsWith(QStringLiteral("section.")) && !nodeIds.contains(node.parentKey))
            return reject(QStringLiteral("The requested coding session section is no longer in this branch."));
    }
    QVector<mindarchy::HandoffNode> orderedNodes;
    QVector<mindarchy::HandoffNode> pendingNodes = event.nodes;
    while (!pendingNodes.isEmpty()) {
        bool moved = false;
        for (auto it = pendingNodes.begin(); it != pendingNodes.end();) {
            const QString &parentKey = it->parentKey;
            const bool section = QStringList{QStringLiteral("section.summary"), QStringLiteral("section.progress"),
                QStringLiteral("section.review"), QStringLiteral("section.changes"),
                QStringLiteral("section.validation"), QStringLiteral("section.risks"),
                QStringLiteral("section.followups")}.contains(parentKey);
            if ((section && nodeIds.contains(parentKey)) || nodeIds.contains(parentKey)
                || std::any_of(orderedNodes.cbegin(), orderedNodes.cend(), [&parentKey](const auto &candidate) { return candidate.key == parentKey; })) {
                orderedNodes.append(*it);
                it = pendingNodes.erase(it);
                moved = true;
            } else {
                ++it;
            }
        }
        if (!moved)
            return reject(QStringLiteral("Handoff node parents contain an unresolved reference or cycle."));
    }

    QHash<int, QRectF> previousRects;
    if (m_manual)
        for (auto it = m_nodes.cbegin(); it != m_nodes.cend(); ++it)
            previousRects.insert(it.key(), it->rect);
    if (!beginLocalEdit()) {
        if (error) *error = QStringLiteral("This map is view only.");
        return false;
    }
    auto addNode = [this](int parent, const QString &text, const QString &notes = QString()) {
        MapNode node;
        node.id = m_nextId++;
        node.parent = parent;
        node.text = text;
        node.notes = notes;
        m_nodes.insert(node.id, node);
        m_nodes[parent].children.append(node.id);
        return node.id;
    };

    if (event.type == mindarchy::HandoffEventType::Started) {
        if (!m_handoffCollectionId || !m_nodes.contains(m_handoffCollectionId)) {
            for (int child : m_nodes.value(1).children) {
                if (m_nodes.value(child).text == QStringLiteral("Coding Sessions")) {
                    m_handoffCollectionId = child;
                    break;
                }
            }
        if (!m_handoffCollectionId)
                m_handoffCollectionId = addNode(1, QStringLiteral("Coding Sessions"));
        }
        const int rootId = addNode(m_handoffCollectionId, event.taskTitle, QStringLiteral("In progress"));
        m_codingSessionVisualStates.insert(rootId, CodingSessionVisualState::Running);
        nodeIds.insert(QStringLiteral("session.root"), rootId);
        const QList<QPair<QString, QString>> sections = {
            {QStringLiteral("section.summary"), QStringLiteral("Summary")},
            {QStringLiteral("section.progress"), QStringLiteral("Progress")},
            {QStringLiteral("section.review"), QStringLiteral("Review")},
            {QStringLiteral("section.changes"), QStringLiteral("Changes")},
            {QStringLiteral("section.validation"), QStringLiteral("Validation")},
            {QStringLiteral("section.risks"), QStringLiteral("Risks")},
            {QStringLiteral("section.followups"), QStringLiteral("Follow-ups")}
        };
        for (const auto &section : sections)
            nodeIds.insert(section.first, addNode(rootId, section.second));
        if (!event.requestSummary.trimmed().isEmpty())
            nodeIds.insert(QStringLiteral("summary.request"),
                           addNode(nodeIds.value(QStringLiteral("section.summary")).toInt(), event.requestSummary));
        QJsonArray eventIds{event.eventId};
        session = {{QStringLiteral("rootId"), rootId}, {QStringLiteral("nodeIds"), nodeIds},
                   {QStringLiteral("lastSequence"), event.sequence}, {QStringLiteral("eventIds"), eventIds},
                   {QStringLiteral("terminal"), false}};
        m_handoffSessions.insert(event.sessionId, session);
    } else if (event.type == mindarchy::HandoffEventType::Progress) {
        for (const auto &node : orderedNodes) {
            const int parentId = nodeIds.value(node.parentKey).toInt();
            if (nodeIds.contains(node.key)) {
                const int id = nodeIds.value(node.key).toInt();
                m_nodes[id].text = node.text;
                m_nodes[id].notes = node.status.isEmpty() ? QString() : QStringLiteral("Status: ") + node.status;
            } else {
                const int id = addNode(parentId, node.text,
                    node.status.isEmpty() ? QString() : QStringLiteral("Status: ") + node.status);
                nodeIds.insert(node.key, id);
            }
        }
        session.insert(QStringLiteral("nodeIds"), nodeIds);
        session.insert(QStringLiteral("lastSequence"), event.sequence);
        QJsonArray eventIds = session.value(QStringLiteral("eventIds")).toArray();
        eventIds.append(event.eventId);
        while (eventIds.size() > 256) eventIds.removeFirst();
        session.insert(QStringLiteral("eventIds"), eventIds);
        m_handoffSessions.insert(event.sessionId, session);
    } else {
        const int rootId = session.value(QStringLiteral("rootId")).toInt();
        if (m_codingSessionVisualStates.contains(rootId)) {
            if (event.type == mindarchy::HandoffEventType::Completed)
                m_codingSessionVisualStates.insert(rootId, CodingSessionVisualState::Completed);
            else
                m_codingSessionVisualStates.remove(rootId);
        }
        m_nodes[rootId].notes = event.type == mindarchy::HandoffEventType::Completed
            ? QStringLiteral("Completed") : QStringLiteral("Cancelled");
        if (event.type == mindarchy::HandoffEventType::Completed) {
            const QList<QPair<QString, QString>> reviewFields = {
                {QStringLiteral("summary"), QStringLiteral("section.review")},
                {QStringLiteral("changes"), QStringLiteral("section.changes")},
                {QStringLiteral("validation"), QStringLiteral("section.validation")},
                {QStringLiteral("risks"), QStringLiteral("section.risks")},
                {QStringLiteral("followUps"), QStringLiteral("section.followups")}
            };
            for (const auto &field : reviewFields) {
                const QJsonValue value = event.review.value(field.first);
                if (value.isUndefined() || value.isNull()) continue;
                const int parent = nodeIds.value(field.second).toInt();
                auto writeReviewValue = [&](const QString &key, const QString &text) {
                    if (text.trimmed().isEmpty() || text.size() > MaxText) return;
                    if (nodeIds.contains(key)) m_nodes[nodeIds.value(key).toInt()].text = text;
                    else nodeIds.insert(key, addNode(parent, text));
                };
                if (value.isArray()) {
                    const QJsonArray items = value.toArray();
                    if (items.size() > 128) continue;
                    for (int i = 0; i < items.size(); ++i) {
                        QString text = items[i].isString() ? items[i].toString()
                            : QString::fromUtf8(QJsonDocument(items[i].toObject()).toJson(QJsonDocument::Compact));
                        writeReviewValue(QStringLiteral("review.") + field.first + QLatin1Char('.') + QString::number(i), text);
                    }
                } else {
                    writeReviewValue(QStringLiteral("review.") + field.first, value.toString());
                }
            }
        }
        session.insert(QStringLiteral("nodeIds"), nodeIds);
        session.insert(QStringLiteral("lastSequence"), event.sequence);
        session.insert(QStringLiteral("terminal"), true);
        QJsonArray eventIds = session.value(QStringLiteral("eventIds")).toArray();
        eventIds.append(event.eventId);
        while (eventIds.size() > 256) eventIds.removeFirst();
        session.insert(QStringLiteral("eventIds"), eventIds);
        m_handoffSessions.insert(event.sessionId, session);
    }

    if(!rebuild()) { if(error) *error=m_error; return false; }
    if (m_manual && !previousRects.isEmpty()) {
        QVector<int> ordered = m_visible;
        std::sort(ordered.begin(), ordered.end(), [this](int a, int b) { return m_nodes.value(a).depth < m_nodes.value(b).depth; });
        const QPointF rootTarget = previousRects.value(1).center();
        for (int id : ordered) {
            if (!previousRects.contains(id)) continue;
            const int parentId = m_nodes.value(id).parent;
            if (parentId < 0) {
                m_nodes[id].manualOffset = previousRects.value(id).topLeft() - m_layoutRects.value(id).topLeft();
                continue;
            }
            const QPointF parentTarget = previousRects.contains(parentId)
                ? previousRects.value(parentId).center() : m_nodes.value(parentId).rect.center();
            QPointF desired = previousRects.value(id).center() - parentTarget;
            QPointF base = m_layoutRects.value(id).center() - m_layoutRects.value(parentId).center();
            const bool mirror = parentId != 1 && parentTarget.x() < rootTarget.x();
            if (mirror) desired.setX(-desired.x());
            m_nodes[id].manualOffset = desired - base;
        }
        if(!rebuild()) { if(error) *error=m_error; return false; }
    }
    if (error) error->clear();
    return true;
}

QByteArray Engine::documentBytes(QString destination) const {
    if(destination.isEmpty()) destination=m_documentPath;
    QJsonArray nodes;
    QList<int> ids = m_nodes.keys();
    std::sort(ids.begin(), ids.end());
    for (int id : ids) {
        const auto &n = m_nodes[id];
        QJsonArray children;
        for (int child : n.children)
            children.append(child);
        QJsonObject calendar;
        if(n.calendar.anchor.isValid()) {
            QJsonObject entries; for(auto it=n.calendar.entries.begin();it!=n.calendar.entries.end();++it) entries[it.key()]=it.value();
            calendar={{"view",n.calendar.view},{"anchor",n.calendar.anchor.toString(Qt::ISODate)},{"entries",entries}};
        }
        QJsonObject record{{"kind",n.kind},{"calendar",calendar},{"id", id},{"syncId",n.syncId},
                                 {"meeting",QJsonObject::fromVariantMap(n.meeting)},
                                 {"meetingSection",n.meetingSection},
                                 {"parent", n.parent},
                                 {"children", children},
                                 {"text", n.text},
                                 {"notes", n.notes},
                                 {"style", QJsonObject::fromVariantMap(n.style)},
                                 {"folded", n.folded},
                                 {"task", n.task},
                                 {"checked", n.checked},
                                 {"x", n.manualOffset.x()},
                                 {"y", n.manualOffset.y()}};
        if(!n.resources.isEmpty()) record["resources"]=NodeResources::encode(n.resources,destination);
        if(!n.image.empty()) record["image"]=n.image.json();
        nodes.append(record);
    }
    QJsonArray connections;
    for (const auto &edge : m_connections)
        connections.append(QJsonArray{edge.first, edge.second});
    QJsonObject obj{
        {"connections", connections}, {"format", "mindarchy"}, {"version", 1},
        {"layout", m_layout},         {"spacing", m_spacing},    {"branchStyle", m_branchStyle},
        {"themeId", m_themeId},       {"manual", m_manual},      {"nodes", nodes}};
    QJsonObject serializableSessions;
    for (auto it = m_handoffSessions.begin(); it != m_handoffSessions.end(); ++it) {
        QJsonObject session = it.value().toObject();
        const int rootId = session.value(QStringLiteral("rootId")).toInt(0);
        if (!m_nodes.contains(rootId) || m_nodes.value(rootId).parent != m_handoffCollectionId
            || !m_nodes.contains(m_handoffCollectionId) || m_nodes.value(m_handoffCollectionId).parent != 1)
            continue;
        QJsonObject nodeIds;
        const QJsonObject originalIds = session.value(QStringLiteral("nodeIds")).toObject();
        for (auto nodeIt = originalIds.begin(); nodeIt != originalIds.end(); ++nodeIt) {
            if (nodeIt.key() == QStringLiteral("session.root")) { nodeIds.insert(nodeIt.key(), rootId); continue; }
            const int id = nodeIt.value().toInt(0);
            for (int current = id, depth = 0; current > 0 && depth <= MaxDepth; current = m_nodes.value(current).parent, ++depth) {
                if (current == rootId) { nodeIds.insert(nodeIt.key(), id); break; }
                if (!m_nodes.contains(current)) break;
            }
        }
        session.insert(QStringLiteral("nodeIds"), nodeIds);
        serializableSessions.insert(it.key(), session);
    }
    if (!serializableSessions.isEmpty()) {
        obj.insert(QStringLiteral("codingSessions"), serializableSessions);
        obj.insert(QStringLiteral("codingCollectionId"), m_handoffCollectionId);
    }
    return QJsonDocument(obj).toJson();
}
bool Engine::hasUnsavedChanges() const {
    return edited();
}
QString Engine::documentName() const {
    if (!m_documentPath.isEmpty()) return QFileInfo(m_documentPath).completeBaseName();
    return m_sharedDocumentName.isEmpty() ? QStringLiteral("New mindmap") : m_sharedDocumentName;
}
void Engine::setSharedDocumentName(const QString &name) {
    if (m_sharedDocumentName == name) return;
    m_sharedDocumentName = name;
    if (m_documentPath.isEmpty()) emit documentNameChanged();
}
void Engine::acknowledgeSharedSave() {
    // A durable receipt can confirm bytes we already display, including
    // when applyRemoteDocumentBytes had no reason to rebuild the map.
    if (!m_documentPath.isEmpty() || !edited()) return;
    m_savedBytes = documentBytes();
    m_checkedRevision = m_documentRevision;
    m_edited = false;
    emit changed();
}
bool Engine::edited() const {
    // Selection/hover notifications do not serialize the map again.
    if (m_checkedRevision != m_documentRevision) {
        m_edited = documentBytes() != m_savedBytes;
        m_checkedRevision = m_documentRevision;
    }
    return m_edited;
}
bool Engine::save(QString path) {
    const auto error=structureError(m_nodes,m_connections);
    if(!error.isEmpty()) return fail("Map was not saved; the previous file is unchanged. "+error);
    QSaveFile file(localPath(path));
    if (!file.open(QIODevice::WriteOnly))
        return fail(file.errorString());
    QByteArray bytes = documentBytes(localPath(path));
    if (file.write(bytes) != bytes.size() || !file.commit())
        return fail(file.errorString());
    m_savedBytes = bytes;
    m_checkedRevision = ~quint64(0);
    m_documentPath = localPath(path);
    emit documentNameChanged();
    m_error.clear();
    emit changed();
    RecentDocuments(m_recentDirectory).record(m_documentPath);
    emit documentSaved();
    return true;
}
bool Engine::saveRecovery(const QString &path, const QVariantMap &ui) {
    const auto error=structureError(m_nodes,m_connections);
    if(!error.isEmpty()) return fail("Recovery was not saved; the previous snapshot is unchanged. "+error);
    const QJsonObject snapshot{{"format","mindarchy-recovery"},{"version",1},
        {"originalPath",m_documentPath},{"document",QJsonDocument::fromJson(documentBytes()).object()},
        {"baseline",QString::fromLatin1(m_savedBytes.toBase64())},{"ui",QJsonObject::fromVariantMap(ui)}};
    const auto bytes=QJsonDocument(snapshot).toJson(QJsonDocument::Compact);
    // Avoid needless writes while idle. QSaveFile preserves the previous good
    // snapshot if opening, writing, or atomic replacement fails.
    QFile previous(path);
    if(previous.open(QIODevice::ReadOnly) && previous.size()==bytes.size() && previous.readAll()==bytes) return true;
    previous.close();
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)) return fail("Could not save recovery: "+file.errorString());
    file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    if(file.write(bytes)!=bytes.size() || !file.commit()) return fail("Could not save recovery: "+file.errorString());
    return true;
}
bool Engine::openRecovery(const QString &path, QVariantMap *ui) {
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly) || file.size()>64*1024*1024) return fail("Cannot read recovery snapshot.");
    const auto envelope=QJsonDocument::fromJson(file.readAll()).object();
    if(envelope["format"]!="mindarchy-recovery" || envelope["version"].toInt()!=1 ||
       !envelope["document"].isObject() || !envelope["originalPath"].isString() || !envelope["baseline"].isString())
        return fail("Invalid recovery snapshot.");
    const auto baseline=QByteArray::fromBase64(envelope["baseline"].toString().toLatin1());
    if(!QJsonDocument::fromJson(baseline).isObject()) return fail("Invalid recovery baseline.");
    if(!loadDocumentBytes(QJsonDocument(envelope["document"].toObject()).toJson(),envelope["originalPath"].toString())) return false;
    m_savedBytes=baseline; m_checkedRevision=~quint64(0);
    RecentDocuments(m_recentDirectory).record(m_documentPath);
    if(ui) *ui=envelope["ui"].toObject().toVariantMap();
    emit changed();
    emit documentOpened();
    return true;
}
bool Engine::open(QString path) {
    QFile file(localPath(path));
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());
    if (file.size() > 20 * 1024 * 1024)
        return fail("Document exceeds the 20 MB prototype limit.");
    if(!loadDocumentBytes(file.readAll(), localPath(path))) return false;
    RecentDocuments(m_recentDirectory).record(m_documentPath);
    emit documentOpened();
    return true;
}
bool Engine::loadDocumentBytes(const QByteArray &bytes, const QString &path) {
    QJsonParseError parse;
    QJsonDocument doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return fail("Invalid JSON document.");
    QJsonObject obj = doc.object();
    if (obj["format"] != "mindarchy" || obj["version"].toInt(-1) != 1 || !obj["nodes"].isArray())
        return fail("Unsupported document format or version.");
    QString layout = obj["layout"].toString(), spacing = obj["spacing"].toString(),
            branch = obj["branchStyle"].toString();
    const QString themeId = obj.contains("themeId") ? obj["themeId"].toString() : QString("lab");
    if (!validLayout(layout) || !validSpacing(spacing) || !validBranch(branch) ||
        !obj["manual"].isBool() || !Themes::contains(themeId))
        return fail("Invalid document settings.");
    if (layout == "Compact" && obj["manual"].toBool())
        return fail("Compact layout does not support manual positioning.");
    QJsonArray array = obj["nodes"].toArray();
    if (array.isEmpty() || array.size() > MaxNodes)
        return fail("Document must contain 1 to 10,000 nodes.");
    QHash<int, MapNode> candidate;
    QSet<QString> syncIds;
    QHash<int, TextMeasure> candidateMeasurements;
    int nextId = 1;
    qint64 imageBytes=0, imagePixels=0;
    auto integer = [](const QJsonValue &v, int min, int max) {
        double d = v.toDouble(std::numeric_limits<double>::quiet_NaN());
        return v.isDouble() && std::isfinite(d) && d >= min && d <= max && std::floor(d) == d;
    };
    for (const auto &value : array) {
        if (!value.isObject())
            return fail("Invalid node record.");
        QJsonObject o = value.toObject();
        if (!integer(o["id"], 1, 1000000000) || !integer(o["parent"], -1, 1000000000) ||
            !o["children"].isArray() || !o["text"].isString() || !o["notes"].isString() ||
            !o["folded"].isBool() || !o["task"].isBool() || !o["checked"].isBool() ||
            !o["x"].isDouble() || !o["y"].isDouble())
            return fail("Invalid node field types.");
        MapNode n;
        n.id = o["id"].toInt();
        n.parent = o["parent"].toInt();
        n.syncId=o.value("syncId").toString(QString("legacy:%1").arg(n.id));
        if ((o.contains("syncId") && !o["syncId"].isString()) || n.syncId.isEmpty() || n.syncId.size()>256 || syncIds.contains(n.syncId)) return fail("Invalid or duplicate sync identity.");
        syncIds.insert(n.syncId);
        n.kind=o.contains("kind") ? o["kind"].toString() : QString("text");
        if(n.kind!="text" && n.kind!="date") return fail("Unsupported node kind.");
        if(n.kind=="date" || !o["calendar"].toObject().isEmpty()) {
            if(!o["calendar"].isObject()) return fail("Missing calendar data.");
            const auto c=o["calendar"].toObject();
            n.calendar.view=c["view"].toString(); n.calendar.anchor=QDate::fromString(c["anchor"].toString(),Qt::ISODate);
            if((n.calendar.view!="week" && n.calendar.view!="month") || !n.calendar.anchor.isValid() ||
                n.calendar.anchor.year()<1 || n.calendar.anchor.year()>9999 || !c["entries"].isObject()) return fail("Invalid calendar settings.");
            const auto entries=c["entries"].toObject();
            if(entries.size()>3660) return fail("Calendar entry limit exceeded.");
            for(auto it=entries.begin();it!=entries.end();++it) {
                const auto day=QDate::fromString(it.key(),Qt::ISODate);
                if(!day.isValid() || day.year()<1 || day.year()>9999 || day.toString(Qt::ISODate)!=it.key() || !it.value().isString() ||
                   it.value().toString().trimmed().isEmpty() || it.value().toString().size()>4096) return fail("Invalid calendar entry.");
                n.calendar.entries.insert(it.key(),it.value().toString());
            }
        }
        if(o.contains("meeting") && !o["meeting"].isObject()) return fail("Invalid meeting metadata.");
        n.meeting=o["meeting"].toObject().toVariantMap();
        if(!n.meeting.isEmpty()) {
            const auto date=n.meeting.value("date").toString();
            const auto time=n.meeting.value("time").toString();
            if(n.kind!="text" || !QDate::fromString(date,Qt::ISODate).isValid() ||
               (!time.isEmpty() && !QTime::fromString(time,"HH:mm").isValid()) ||
               n.meeting.value("attendees").toString().size()>4096)
                return fail("Invalid meeting details.");
        }
        n.meetingSection=o["meetingSection"].toString();
        if(!QStringList{"","agenda","notes","decisions","actions"}.contains(n.meetingSection))
            return fail("Invalid meeting section.");
        if(o.contains("image")) {
            if(!NodeImage::fromJson(o["image"],n.image)) return fail("Invalid embedded image.");
            imageBytes+=n.image.data.size(); imagePixels+=n.image.pixels.sizeInBytes();
            if(imageBytes>NodeImage::DocumentImageLimit || imagePixels>NodeImage::DecodedLimit) return fail("Document image memory limit exceeded.");
        }
        n.text = o["text"].toString();
        n.notes = o["notes"].toString();
        if(o.contains("resources") && !NodeResources::decode(o["resources"],localPath(path),n.resources)) return fail("Invalid node resources.");
        if (o.contains("style") && !o["style"].isObject()) return fail("Invalid node style.");
        n.style = o["style"].toObject().toVariantMap();
        if (!validNodeStyle(n.style)) return fail("Invalid node style.");
        n.folded = o["folded"].toBool();
        n.task = o["task"].toBool();
        n.checked = o["checked"].toBool();
        n.manualOffset = {o["x"].toDouble(), o["y"].toDouble()};
        if (candidate.contains(n.id) || n.text.size() > MaxText || n.notes.size() > MaxText ||
            (n.checked && !n.task) || (n.kind=="date" && (n.task || n.checked)) || std::abs(n.manualOffset.x()) > 1e6 ||
            std::abs(n.manualOffset.y()) > 1e6)
            return fail("Duplicate ID or invalid node content.");
        QSet<int> unique;
        for (const auto &c : o["children"].toArray()) {
            if (!integer(c, 1, 1000000000) || unique.contains(c.toInt()))
                return fail("Invalid or duplicate child ID.");
            unique.insert(c.toInt());
            n.children.append(c.toInt());
        }
        TextMeasure measurement;
        if (!measureText(n.text, n.task, measurement, n.style.value("width").toDouble(),Themes::fontFamily(themeId)))
            return fail("Node text is too tall (maximum measured height is 4,096 pixels).");
        candidateMeasurements.insert(n.id, measurement);
        candidate.insert(n.id, n);
        nextId = std::max(nextId, n.id + 1);
    }
    if (!candidate.contains(1) || candidate[1].parent != -1)
        return fail("Root node 1 is missing or invalid.");
    QSet<int> visited;
    QVector<QPair<int, int>> pending{{1, 0}};
    while (!pending.isEmpty()) {
        auto entry = pending.takeLast();
        int id = entry.first;
        if (visited.contains(id) || !candidate.contains(id) || entry.second > MaxDepth)
            return fail("Document contains a cycle, missing node, or excessive depth.");
        visited.insert(id);
        for (int c : candidate[id].children) {
            if (!candidate.contains(c) || candidate[c].parent != id)
                return fail("Parent and child links disagree.");
            pending.append({c, entry.second + 1});
        }
    }
    if (visited.size() != candidate.size())
        return fail("Document contains disconnected nodes.");
    QJsonObject handoffSessions = obj.value(QStringLiteral("codingSessions")).toObject();
    int handoffCollectionId = obj.value(QStringLiteral("codingCollectionId")).toInt(0);
    if (obj.contains(QStringLiteral("codingSessions")) && !obj.value(QStringLiteral("codingSessions")).isObject())
        return fail("Invalid coding session metadata.");
    if (handoffSessions.size() > 1000)
        return fail("Too many coding sessions.");
    if (!handoffSessions.isEmpty() && (!candidate.contains(handoffCollectionId)
        || candidate.value(handoffCollectionId).parent != 1))
        return fail("Invalid coding session collection.");
    for (auto sessionIt = handoffSessions.begin(); sessionIt != handoffSessions.end(); ++sessionIt) {
        if (!sessionIt.value().isObject())
            return fail("Invalid coding session record.");
        const QJsonObject session = sessionIt.value().toObject();
        const int rootId = session.value(QStringLiteral("rootId")).toInt(0);
        const QJsonObject nodeIds = session.value(QStringLiteral("nodeIds")).toObject();
        const QJsonArray eventIds = session.value(QStringLiteral("eventIds")).toArray();
        const int lastSequence = session.value(QStringLiteral("lastSequence")).toInt(0);
        if (!candidate.contains(rootId) || candidate.value(rootId).parent != handoffCollectionId
            || !session.value(QStringLiteral("nodeIds")).isObject()
            || !session.value(QStringLiteral("eventIds")).isArray() || eventIds.size() > 256
            || lastSequence < 1 || !session.value(QStringLiteral("terminal")).isBool())
            return fail("Invalid coding session references.");
        for (auto nodeIt = nodeIds.begin(); nodeIt != nodeIds.end(); ++nodeIt) {
            if (nodeIt.key().isEmpty() || !nodeIt.value().isDouble())
                return fail("Invalid coding session node key.");
            int id = nodeIt.value().toInt(0);
            if (!candidate.contains(id))
                return fail("Coding session node is missing.");
            bool belongs = false;
            for (int parent = id, depth = 0; parent > 0 && depth <= MaxDepth; parent = candidate.value(parent).parent, ++depth) {
                if (parent == rootId) { belongs = true; break; }
            }
            if (!belongs)
                return fail("Coding session node is outside its session branch.");
        }
        for (const QJsonValue &eventId : eventIds) {
            if (!eventId.isString() || eventId.toString().isEmpty() || eventId.toString().size() > 128)
                return fail("Invalid coding session event identity.");
        }
    }
    QVector<QPair<int, int>> connections;
    QSet<QString> edgeKeys;
    if (obj.contains("connections") && !obj["connections"].isArray())
        return fail("Invalid relationships.");
    QJsonArray edges = obj["connections"].toArray();
    if (edges.size() > MaxNodes)
        return fail("Too many relationships.");
    for (const auto &value : edges) {
        QJsonArray edge = value.toArray();
        if (!value.isArray() || edge.size() != 2 || !integer(edge[0], 1, 1000000000) ||
            !integer(edge[1], 1, 1000000000))
            return fail("Invalid relationship endpoints.");
        int a = edge[0].toInt(), b = edge[1].toInt();
        if (a > b)
            std::swap(a, b);
        QString key = QString::number(a) + ":" + QString::number(b);
        if (a == b || !candidate.contains(a) || !candidate.contains(b) || edgeKeys.contains(key))
            return fail("Missing or duplicate relationship endpoint.");
        edgeKeys.insert(key);
        connections.append({a, b});
    }
    checkpoint();
    m_textCache = std::move(candidateMeasurements);
    m_connections = connections;
    m_codingSessionVisualStates.clear();
    emit documentOpening();
    m_nodes = std::move(candidate);
    m_handoffSessions = std::move(handoffSessions);
    m_handoffCollectionId = handoffCollectionId;
    m_nextId = nextId;
    m_layout = layout;
    m_spacing = spacing;
    m_branchStyle = branch;
    m_themeId = themeId;
    m_manual = obj["manual"].toBool();
    m_selected = 1;
    m_selection = {1};
    if(!rebuild()) return false;
    m_documentPath = localPath(path);
    emit documentNameChanged();
    m_savedBytes = documentBytes();
    m_checkedRevision = ~quint64(0);
    emit changed();
    return true;
}

void Engine::connectSelection() {
    if (m_selection.size() != 2) {
        fail("Select exactly two nodes to add a relationship.");
        return;
    }
    QList<int> ids = m_selection.values();
    std::sort(ids.begin(), ids.end());
    QPair<int, int> edge{ids[0], ids[1]};
    if (m_connections.contains(edge))
        return;
    if (m_connections.size() >= MaxNodes) {
        fail("Maximum relationship count reached.");
        return;
    }
    if (!beginLocalEdit()) return;
    m_connections.append(edge);
    emit changed();
}

void Engine::selectMany(QVariantList ids, bool extend) {
    if (!extend) {
        m_selection.clear();
        m_selected = -1;
    }
    QSet<int> visible(m_visible.begin(), m_visible.end());
    for (const auto &value : ids) {
        bool ok = false;
        int id = value.toInt(&ok);
        if (ok && visible.contains(id)) {
            m_selection.insert(id);
            m_selected = id;
        }
    }
    emit changed();
}

QString Engine::textFamily() const { return Themes::fontFamily(m_themeId); }
QStringList Engine::fontFamilies() const { return QFontDatabase::families(); }
QVariantMap Engine::selectedStyle() const {
    auto values = [this](int id) {
        const auto n=m_nodes.value(id); const auto a=appearance(id);
        QTextDocument doc; QFont font(textFamily()); font.setPixelSize(15);
        doc.setDefaultFont(font); doc.setHtml(n.text);
        applyMindarchyNodeSize(doc,mindarchyNodeFontSize(n.depth));
        QTextCursor cursor(&doc); cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        const auto f=cursor.charFormat().font().resolve(font);
        const auto alignment=cursor.blockFormat().alignment();
        return QVariantMap{{"shape",int(a.shape)}, {"fill",a.fill.name(QColor::HexArgb)},
            {"border",a.border.name(QColor::HexArgb)}, {"textColor",a.text.name(QColor::HexArgb)},
            {"branch",a.branch.name(QColor::HexArgb)}, {"borderWidth",a.borderWidth},
            {"branchWidth",a.branchWidth}, {"themeBranchWidth",!n.style.contains("branchWidth")}, {"borderStyle",int(a.borderStyle)},
            {"branchStroke",int(a.branchStroke)}, {"width",n.style.value("width",0)},
            {"fontFamily",f.family()}, {"fontSize",f.pixelSize()>0 ? double(f.pixelSize()) : f.pointSizeF()*96./72.},
            {"bold",f.bold()}, {"italic",f.italic()}, {"underline",f.underline()}, {"strike",f.strikeOut()},
            {"alignment",(alignment & Qt::AlignHCenter) ? 1 : (alignment & Qt::AlignRight) ? 2 : (alignment & Qt::AlignJustify) ? 3 : 0}};
    };
    QVariantMap result=values(m_selected); QStringList mixed;
    for (int id:m_selection) {
        const auto other=values(id);
        for(auto it=result.begin();it!=result.end();++it)
            if (it.value()!=other.value(it.key()) && !mixed.contains(it.key())) mixed.append(it.key());
    }
    result.insert("actualWidth",m_nodes.value(m_selected).rect.width());
    result.insert("mixed",mixed); result.insert("count",m_selection.size());
    return result;
}
bool Engine::applyNodeStyle(QVariantMap patch) {
    if(patch.contains("fontSize")) return fail("Font size is automatic and follows node depth.");
    if (m_selection.isEmpty() || patch.isEmpty()) return true;
    const QStringList typography{"fontFamily","fontSize","bold","italic","underline","strike","alignment"};
    QVariantMap visual=patch;
    for(const auto &key:typography) visual.remove(key);
    if(!validNodeStyle(visual)) return fail("Invalid node style value.");
    for(auto it=patch.begin();it!=patch.end();++it) {
        const auto k=it.key(); const auto v=it.value();
        if(k=="fontFamily" && (v.metaType().id()!=QMetaType::QString || v.toString().isEmpty() || v.toString().size()>200)) return fail("Invalid font family.");
        if(k=="alignment" && (v.toInt()<0 || v.toInt()>3 || v.toDouble()!=v.toInt())) return fail("Invalid text alignment.");
        if(QStringList{"bold","italic","underline","strike"}.contains(k) && v.metaType().id()!=QMetaType::Bool) return fail("Invalid font option.");
    }
    auto next=m_nodes;
    for(int id:m_selection) {
        auto &n=next[id];
        for(auto it=visual.begin();it!=visual.end();++it) n.style.insert(it.key(),it.value());
        QTextDocument doc; QFont base(textFamily()); base.setPixelSize(15); doc.setDefaultFont(base);
        doc.setDocumentMargin(0); doc.setHtml(n.text);
        QTextCursor cursor(&doc); cursor.select(QTextCursor::Document); QTextCharFormat format;
        if(patch.contains("fontFamily")) format.setFontFamilies({patch["fontFamily"].toString()});
        if(patch.contains("bold")) format.setFontWeight(patch["bold"].toBool()?QFont::Bold:QFont::Normal);
        if(patch.contains("italic")) format.setFontItalic(patch["italic"].toBool());
        if(patch.contains("underline")) format.setFontUnderline(patch["underline"].toBool());
        if(patch.contains("strike")) format.setFontStrikeOut(patch["strike"].toBool());
        // Explicit text colors replace pre-existing rich-text run colors too.
        if(patch.contains("textColor")) format.setForeground(QColor(patch["textColor"].toString()));
        cursor.mergeCharFormat(format);
        if(patch.contains("alignment")) {
            QTextBlockFormat block; const Qt::Alignment alignments[]={Qt::AlignLeft,Qt::AlignHCenter,Qt::AlignRight,Qt::AlignJustify};
            block.setAlignment(alignments[patch["alignment"].toInt()]); cursor.mergeBlockFormat(block);
        }
        bool hasTypography=patch.contains("textColor"); for(const auto &key:typography) hasTypography |= patch.contains(key);
        if(hasTypography) n.text=inheritedThemeFont(doc.toHtml(),textFamily());
        TextMeasure measurement;
        if(n.text.size()>MaxText || !measureText(n.text,n.task,measurement,n.style.value("width").toDouble(),{},n.depth))
            return fail("This style makes the title too large.");
    }
    bool different=false; for(int id:m_selection) different |= next[id].style!=m_nodes[id].style || next[id].text!=m_nodes[id].text;
    if(!different) return true;
    if (!beginLocalEdit()) return false;
    m_nodes=next; rebuild(); return true;
}
void Engine::resetNodeStyle() {
    if(m_selection.isEmpty()) return;
    auto next=m_nodes;
    for(int id:m_selection) {
        auto &n=next[id]; n.style.clear();
        QTextDocument doc; doc.setHtml(n.text);
        n.text=doc.toPlainText().toHtmlEscaped().replace("\n","<br>");
        TextMeasure measurement;
        if(n.text.size()>MaxText || !measureText(n.text,n.task,measurement)) {
            fail("Reset would exceed the title size limit."); return;
        }
    }
    if (!beginLocalEdit()) return;
    m_nodes=next; rebuild();
}

void Engine::resetBranchWidth() {
    bool changed=false; for(int id:m_selection) changed |= m_nodes[id].style.contains("branchWidth");
    if(!changed) return;
    if (!beginLocalEdit()) return;
    for(int id:m_selection) m_nodes[id].style.remove("branchWidth"); rebuild();
}

QHash<int,QRectF> Engine::manualGeometry(int movingId,QPointF delta) const {
    return manualGeometry(movingId<0?QSet<int>{}:QSet<int>{movingId},delta);
}
QHash<int,QRectF> Engine::manualGeometry(const QSet<int> &movingRoots,QPointF delta) const {
    QHash<int,QRectF> result;
    result.reserve(m_visible.size());
    QHash<int,QPointF> offsets;
    for(int id:movingRoots) {
        auto local=delta; const int parent=m_nodes.value(id).parent;
        if(parent>1 && m_nodes.value(parent).rect.center().x()<m_nodes.value(1).rect.center().x()) local.setX(-local.x());
        const auto next=m_nodes.value(id).manualOffset+local;
        if(!std::isfinite(delta.x()) || !std::isfinite(delta.y()) || std::abs(delta.x())>1e6 || std::abs(delta.y())>1e6 || std::abs(next.x())>1e6 || std::abs(next.y())>1e6) return manualGeometry();
        offsets[id]=local;
    }
    for(int id:m_visible) {
        const auto &n=m_nodes[id];
        QRectF rect=m_layoutRects.value(id);
        const auto offset=n.manualOffset+offsets.value(id);
        if(n.parent<0) rect.translate(offset);
        else {
            const auto parent=result.value(n.parent);
            const qreal direction=n.parent!=1 && parent.center().x()<result.value(1).center().x() ? -1. : 1.;
            QPointF relative=rect.center()-m_layoutRects.value(n.parent).center()+offset;
            relative.setX(relative.x()*direction);
            rect.moveCenter(parent.center()+relative);
        }
        result.insert(id,rect);
    }
    return result;
}

bool Engine::applyThemeRecipe(QString id) {
    const auto recipe=Themes::layoutRecipe(id);
    if(recipe.isEmpty()) return fail("This theme has no layout recipe.");
    const QString layout=recipe["layout"].toString(), spacing=recipe["spacing"].toString(),
                  branch=recipe["branchStyle"].toString();
    if(!Themes::contains(id) || !validLayout(layout) || !validSpacing(spacing) || !validBranch(branch))
        return fail("Invalid theme layout recipe.");
    if(m_themeId==id && m_layout==layout && m_spacing==spacing && m_branchStyle==branch && !m_manual)
        return true;
    if (!beginLocalEdit()) return false;
    m_themeId=id; m_layout=layout; m_spacing=spacing; m_branchStyle=branch; m_manual=false;
    rebuild();
    return true;
}

QVariantMap Engine::selectedCalendar() const {
    const auto n=m_nodes.value(m_selected); QVariantList days;
    if(n.kind=="date") for(const auto &date:Calendar::days(n.calendar)) if(date.isValid())
        days.append(QVariantMap{{"date",date.toString(Qt::ISODate)},
            {"label",date.toString("ddd d MMM yyyy")+(n.calendar.entries.contains(date.toString(Qt::ISODate)) ? " · assigned" : "")}});
    return {{"view",n.calendar.view},{"anchor",n.calendar.anchor.toString(Qt::ISODate)},
            {"title",n.kind=="date" ? Calendar::title(n.calendar) : QString()}, {"days",days}};
}
bool Engine::setNodeKind(int id, QString kind) {
    if(!m_nodes.contains(id) || (kind!="text" && kind!="task" && kind!="date")) return fail("Choose Text, Task or Date.");
    const QString storageKind=kind=="task" ? "text" : kind;
    const bool task=kind=="task";
    if(m_nodes.value(id).kind==storageKind && m_nodes.value(id).task==task) {
        bool needsCascade=false;
        if(task) {
            QVector<int> pending=m_nodes[id].children;
            while(!pending.isEmpty()) {
                const auto &child=m_nodes[pending.takeLast()];
                if(!child.task) { needsCascade=true; break; }
                pending+=child.children;
            }
        }
        if(!needsCascade) return true;
    }
    if (!beginLocalEdit()) return false;
    const bool cascade=task || (kind=="text" && m_nodes[id].task);
    if(cascade) {
        QVector<int> pending=m_nodes[id].children;
        while(!pending.isEmpty()) {
            const int child=pending.takeLast(); auto &descendant=m_nodes[child];
            pending+=descendant.children;
            if(task) descendant.kind="text";
            descendant.task=task;
            if(!task) descendant.checked=false;
        }
    }
    auto &node=m_nodes[id]; node.kind=storageKind; node.task=task;
    if(kind!="text") node.meeting.clear();
    if(!task) node.checked=false;
    if(kind=="date" && !node.calendar.anchor.isValid()) node.calendar.anchor=QDate::currentDate();
    rebuild(); return true;
}
void Engine::addDateNode(QString view) {
    if(view!="week" && view!="month") { fail("Choose week or month."); return; }
    add(m_nodes.contains(m_selected) ? m_selected : 1,-1,"date",view);
}
bool Engine::configureDateNode(int id, QString view, QString anchor) {
    const auto date=QDate::fromString(anchor,Qt::ISODate);
    if(!m_nodes.contains(id) || m_nodes[id].kind!="date" || (view!="week" && view!="month") ||
       !date.isValid() || date.toString(Qt::ISODate)!=anchor || date.year()<1 || date.year()>9999)
        return fail("Choose a valid calendar date (YYYY-MM-DD) and week or month.");
    auto &c=m_nodes[id].calendar;
    if(c.view==view && c.anchor==date) return true;
    if (!beginLocalEdit()) return false;
    m_nodes[id].calendar.view=view; m_nodes[id].calendar.anchor=date; rebuild(); return true;
}
bool Engine::shiftDateNode(int id, int direction) {
    if(!m_nodes.contains(id) || m_nodes[id].kind!="date" || (direction!=-1 && direction!=1)) return false;
    const auto c=m_nodes[id].calendar;
    const auto date=c.view=="month" ? Calendar::start(c).addMonths(direction) : c.anchor.addDays(direction*7);
    return configureDateNode(id,c.view,date.toString(Qt::ISODate));
}
QString Engine::dateEntry(int id,QString date) const { return m_nodes.value(id).calendar.entries.value(date); }
bool Engine::setDateEntry(int id,QString date,QString text) {
    const auto day=QDate::fromString(date,Qt::ISODate);
    if(!m_nodes.contains(id) || m_nodes[id].kind!="date" || !day.isValid() || day.toString(Qt::ISODate)!=date ||
       day.year()<1 || day.year()>9999 || text.size()>4096) return fail("Invalid date or entry (maximum 4,096 characters).");
    if(text.trimmed().isEmpty()) text.clear();
    const auto previous=m_nodes[id].calendar.entries.value(date);
    if(previous==text) return true;
    if(!text.isEmpty() && !m_nodes[id].calendar.entries.contains(date) && m_nodes[id].calendar.entries.size()>=3660)
        return fail("A Date node supports up to 3,660 entries.");
    if (!beginLocalEdit()) return false;
    if(text.isEmpty()) m_nodes[id].calendar.entries.remove(date);
    else m_nodes[id].calendar.entries.insert(date,text);
    rebuild(); return true;
}

QString Engine::selectedEntryPrompt() const {
    const auto role=m_nodes.value(m_nodes.value(m_selected).parent).meetingSection;
    if(role=="agenda") return "Topic to discuss…";
    if(role=="notes") return "Capture a note…";
    if(role=="decisions") return "What was decided?";
    if(role=="actions") return "What needs to be done?";
    return {};
}
bool Engine::addMeetingTemplate() {
    const int parent=m_selected;
    if(!m_nodes.contains(parent) || m_selection.size()!=1) return fail("Select one parent node first.");
    if(m_nodes.size()+9>MaxNodes) return fail("Not enough room for the meeting template.");
    int depth=0;
    for(int p=parent;m_nodes[p].parent>=0;p=m_nodes[p].parent) ++depth;
    if(depth+3>MaxDepth) return fail("The meeting template would exceed maximum tree depth.");
    if (!beginLocalEdit()) return false;
    MapNode meeting; meeting.id=m_nextId++; meeting.parent=parent; meeting.text="Meeting Notes";
    meeting.meeting={{"date",QDate::currentDate().toString(Qt::ISODate)},{"time",""},{"attendees",""}};
    int note=0;
    for(const QString role : {QString("agenda"),QString("notes"),QString("decisions"),QString("actions")}) {
        MapNode section; section.id=m_nextId++; section.parent=meeting.id; section.meetingSection=role;
        section.text=role.left(1).toUpper()+role.mid(1); section.task=role=="actions";
        if(role=="decisions") section.style.insert("textColor","#3da995");
        MapNode entry; entry.id=m_nextId++; entry.parent=section.id; entry.task=section.task;
        section.children.append(entry.id);
        if(role=="notes") note=entry.id;
        meeting.children.append(section.id);
        m_nodes.insert(section.id,section); m_nodes.insert(entry.id,entry);
    }
    m_nodes.insert(meeting.id,meeting); m_nodes[parent].children.append(meeting.id); m_nodes[parent].folded=false;
    m_selected=note; m_selection={note}; if(!rebuild()) return false; emit editRequested(note); return true;
}
bool Engine::updateMeeting(QString date,QString time,QString attendees) { return updateNodeMeeting(m_selected,date,time,attendees); }

bool Engine::updateNodeMeeting(int id,QString date,QString time,QString attendees) {
    if(!m_nodes.contains(id) || m_nodes[id].meeting.isEmpty()) return false;
    if(!QDate::fromString(date,Qt::ISODate).isValid() || date!=QDate::fromString(date,Qt::ISODate).toString(Qt::ISODate) ||
       (!time.isEmpty() && (!QTime::fromString(time,"HH:mm").isValid() || time!=QTime::fromString(time,"HH:mm").toString("HH:mm"))) || attendees.size()>4096)
        return fail("Use YYYY-MM-DD, optional HH:mm, and up to 4,096 characters for attendees.");
    const QVariantMap details{{"date",date},{"time",time},{"attendees",attendees}};
    if(m_nodes[id].meeting==details) return true;
    if (!beginLocalEdit()) return false;
    m_nodes[id].meeting=details; rebuild(); return true;
}


QVariantList Engine::nodeTemplates() const {
    return {QVariantMap{{"id","weekly-tasks"},{"name","Weekly task list"},
        {"description","Monday–Friday, with an empty task for each day."},
        {"icon","calendar-week"}},
        QVariantMap{{"id","meeting-notes"},{"name","Meeting Notes"},
        {"description","Agenda, Notes, Decisions, and Actions."},
        {"icon","notebook-pen"}}};
}
QVariantMap Engine::templateCalendar(QString anchor, int monthOffset) const {
    QDate date=anchor.isEmpty() ? QDate::currentDate() : QDate::fromString(anchor,Qt::ISODate);
    if(!date.isValid() || monthOffset < -1 || monthOffset > 1) return {};
    const QDate month=QDate(date.year(),date.month(),1).addMonths(monthOffset);
    if(month.year()<2 || month.year()>9998) return {};
    const QDate first=month.addDays(1-month.dayOfWeek());
    QVariantList weeks;
    for(int row=0;row<6;++row) {
        const auto monday=first.addDays(row*7);
        if(monday>month.addMonths(1).addDays(-1)) break;
        int year; const int week=monday.weekNumber(&year);
        QVariantList days;
        for(int day=0;day<7;++day) {
            const auto d=monday.addDays(day);
            days.append(QVariantMap{{"day",d.day()},{"inMonth",d.month()==month.month()}});
        }
        weeks.append(QVariantMap{{"number",week},{"year",year},{"monday",monday.toString(Qt::ISODate)},
            {"label",QString("Week %1 · %2 – %3").arg(week).arg(monday.toString("d MMM yyyy"),monday.addDays(4).toString("d MMM yyyy"))},
            {"days",days}});
    }
    const auto today=QDate::currentDate();
    return {{"anchor",month.toString(Qt::ISODate)},{"title",month.toString("MMMM yyyy")},{"weeks",weeks},
        {"currentMonday",today.addDays(1-today.dayOfWeek()).toString(Qt::ISODate)}};
}
bool Engine::addNodeTemplate(QString templateId, QString weekDate) {
    if(templateId=="meeting-notes") return addMeetingTemplate();
    if(templateId!="weekly-tasks") return fail("Choose a supported node template.");
    if(!m_nodes.contains(m_selected) || m_selection.size()!=1) return fail("Select one parent node first.");
    const auto date=QDate::fromString(weekDate,Qt::ISODate);
    if(!date.isValid() || date.year()<2 || date.year()>9998) return fail("Choose a valid calendar week.");
    if(m_nodes.size()+11>MaxNodes) return fail("Not enough room for the weekly task list.");
    int depth=0;
    for(int p=m_selected;m_nodes[p].parent>=0;p=m_nodes[p].parent) ++depth;
    if(depth+3>MaxDepth) return fail("The weekly task list would exceed maximum tree depth.");
    const auto monday=date.addDays(1-date.dayOfWeek());
    if (!beginLocalEdit()) return false;
    const int parent=m_selected;
    MapNode week; week.id=m_nextId++; week.parent=parent; week.task=true;
    week.text=QString("Week %1 · %2 – %3").arg(monday.weekNumber())
        .arg(monday.toString("d MMM yyyy"),monday.addDays(4).toString("d MMM yyyy"));
    int firstTask=0;
    for(int i=0;i<5;++i) {
        MapNode day; day.id=m_nextId++; day.parent=week.id; day.task=true;
        day.text=monday.addDays(i).toString("dddd · d MMM");
        MapNode task; task.id=m_nextId++; task.parent=day.id; task.task=true;
        day.children.append(task.id); week.children.append(day.id);
        m_nodes.insert(day.id,day); m_nodes.insert(task.id,task);
        if(i==0) firstTask=task.id;
    }
    m_nodes.insert(week.id,week); m_nodes[parent].children.append(week.id); m_nodes[parent].folded=false;
    m_selected=firstTask; m_selection={firstTask}; if(!rebuild()) return false; emit editRequested(firstTask); return true;
}


QVariantList Engine::searchNodes(QString query) const {
    if(query.trimmed().isEmpty()) return {};
    QVector<QPair<int,int>> matches;
    QVector<int> pending{1};
    while(!pending.isEmpty()) {
        const int id=pending.takeLast(); const auto &node=m_nodes[id];
        for(auto it=node.children.crbegin();it!=node.children.crend();++it) pending.append(*it);
        QString text=m_textCache.value(id).plainText+" "+node.notes;
        if(node.kind=="date") text+=" "+Calendar::title(node.calendar)+" "+node.calendar.entries.values().join(' ');
        const auto match=Search::match(text,query);
        if(match.found) matches.append({match.score,id});
    }
    std::stable_sort(matches.begin(),matches.end(),[](auto a,auto b){return a.first<b.first;});
    QVariantList result; for(auto match:matches) result.append(match.second); return result;
}
bool Engine::revealSearchNode(int id) {
    if(!m_nodes.contains(id)) return false;
    QVector<int> folded;
    for(int p=m_nodes[id].parent;p>=0;p=m_nodes[p].parent) if(isFolded(m_nodes[p])) folded.append(p);
    if(!folded.isEmpty()) {
        if (m_viewOnly) {
            for (int p : folded) m_viewFolds.insert(m_nodes[p].syncId, false);
        } else {
            if (!beginLocalEdit()) return false;
            for (int p : folded) m_nodes[p].folded = false;
        }
        rebuild();
    }
    select(id); return true;
}

// Clipboard branches are a validated document with a synthetic root. This keeps
// the import boundary subject to the same content, topology and size checks.
QByteArray Engine::branchData() const {
    QVector<int> roots, order, pending{1};
    QSet<int> included;
    while (!pending.isEmpty()) {
        const int id=pending.takeLast();
        const auto &n=m_nodes[id];
        if (m_selection.contains(id) && !included.contains(n.parent)) roots.append(id);
        if (m_selection.contains(id) || included.contains(n.parent)) included.insert(id);
        if (included.contains(id)) order.append(id);
        for (auto it=n.children.crbegin();it!=n.children.crend();++it) pending.append(*it);
    }
    if (order.isEmpty()) return {};
    QHash<int,int> remap;
    for (int id:order) remap[id]=remap.size()+2;
    auto document=QJsonDocument::fromJson(documentBytes()).object();
    QHash<int,QJsonObject> records;
    for (auto v:document["nodes"].toArray()) records[v.toObject()["id"].toInt()]=v.toObject();
    QJsonArray children;
    for (int id:roots) children.append(remap[id]);
    QJsonArray output{QJsonObject{{"id",1},{"parent",-1},{"children",children},
        {"text","Clipboard"},{"notes",""},{"folded",false},{"task",false},{"checked",false},{"x",0},{"y",0}}};
    for (int id:order) {
        auto record=records[id];
        record["resources"]=NodeResources::encode(m_nodes[id].resources,{});
        record["id"]=remap[id]; record["parent"]=remap.value(m_nodes[id].parent,1);
        QJsonArray kids; for (int child:m_nodes[id].children) kids.append(remap[child]); record["children"]=kids;
        // Freeze inherited colors/shapes so cross-document paste keeps its look.
        const auto a=appearance(id); auto style=record["style"].toObject();
        style["fill"]=a.fill.name(QColor::HexArgb); style["border"]=a.border.name(QColor::HexArgb);
        style["textColor"]=a.text.name(QColor::HexArgb); style["branch"]=a.branch.name(QColor::HexArgb);
        style["shape"]=int(a.shape); style["radius"]=a.radius; style["borderWidth"]=a.borderWidth; style["branchWidth"]=a.branchWidth;
        style["borderStyle"]=int(a.borderStyle); style["branchStroke"]=int(a.branchStroke);
        record["style"]=style; output.append(record);
    }
    QJsonArray connections;
    for (const auto &edge:m_connections)
        if (included.contains(edge.first) && included.contains(edge.second))
            connections.append(QJsonArray{remap[edge.first],remap[edge.second]});
    document["nodes"]=output; document["connections"]=connections;
    return QJsonDocument(QJsonObject{{"format","mindarchy-branches"},{"version",1},{"document",document}}).toJson();
}

bool Engine::pasteBranchData(const QByteArray &bytes) {
    if (!m_nodes.contains(m_selected)) return fail("Select a parent node before pasting branches.");
    if (bytes.size()>20*1024*1024) return fail("Clipboard exceeds the 20 MB limit.");
    const auto envelope=QJsonDocument::fromJson(bytes).object();
    if (envelope["format"]!="mindarchy-branches" || envelope["version"].toInt()!=1 || !envelope["document"].isObject())
        return fail("Invalid branch clipboard format.");
    Engine imported(nullptr,InitialContent::Blank);
    if (!imported.loadDocumentBytes(QJsonDocument(envelope["document"].toObject()).toJson(),{})) return fail(imported.error());
    const auto roots=imported.m_nodes[1].children;
    if (roots.isEmpty()) return fail("Clipboard has no branches.");
    if (m_nodes.size()+imported.nodeCount()-1>MaxNodes || m_nextId>1000000000-imported.nodeCount())
        return fail("Pasting would exceed the node limit.");
    auto merged=QJsonDocument::fromJson(documentBytes()).object();
    auto records=merged["nodes"].toArray();
    QHash<int,int> remap; int next=m_nextId;
    auto ids=imported.m_nodes.keys(); std::sort(ids.begin(),ids.end());
    for (int id:ids) if(id!=1) remap[id]=next++;
    for (int i=0;i<records.size();++i) {
        auto n=records[i].toObject();
        if(n["id"].toInt()==m_selected) {
            auto kids=n["children"].toArray(); for(int id:roots) kids.append(remap[id]);
            n["children"]=kids; n["folded"]=false; records[i]=n;
        }
    }
    for (auto value:envelope["document"].toObject()["nodes"].toArray()) {
        auto n=value.toObject(); const int old=n["id"].toInt(); if(old==1) continue;
        n["id"]=remap[old]; n["parent"]=remap.value(n["parent"].toInt(),m_selected);
        n["syncId"]=QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonArray kids; for(auto child:n["children"].toArray()) kids.append(remap[child.toInt()]); n["children"]=kids;
        // Offsets are relative to a different automatic layout in the source.
        // Start new branches at a clean destination placement, without overlap.
        n["x"]=0; n["y"]=0; records.append(n);
    }
    auto edges=merged["connections"].toArray();
    for(const auto &edge:imported.m_connections) {
        if(edge.first==1 || edge.second==1) return fail("Invalid clipboard root relationship.");
        edges.append(QJsonArray{remap[edge.first],remap[edge.second]});
    }
    merged["nodes"]=records; merged["connections"]=edges;
    const auto candidate=QJsonDocument(merged).toJson();
    if(candidate.size()>20*1024*1024) return fail("Pasting would exceed the document size limit.");
    Engine validated(nullptr,InitialContent::Blank);
    if(!validated.loadDocumentBytes(candidate,m_documentPath)) return fail(validated.error());
    if (!beginLocalEdit()) return false;
    m_nodes=validated.m_nodes; m_connections=validated.m_connections; m_nextId=validated.m_nextId;
    m_textCache.clear(); m_selection.clear(); for(int id:roots) m_selection.insert(remap[id]);
    m_selected=remap[roots.first()]; if(!rebuild()) return false;
    emit clipboardMessage(QString("Pasted %1 nodes").arg(imported.nodeCount()-1));
    return true;
}

bool Engine::pasteOutline(const QString &text) {
    if(text.toUtf8().size()>20*1024*1024) return fail("Clipboard exceeds the 20 MB limit.");
    Engine outline(nullptr,InitialContent::Blank);
    auto document=QJsonDocument::fromJson(outline.documentBytes()).object();
    QJsonArray records=document["nodes"].toArray();
    QVector<int> stack{1}, indents{-1}; QHash<int,QJsonArray> children;
    int id=2;
    for(QString line:text.split('\n')) {
        if(line.trimmed().isEmpty()) continue;
        int indent=0, pos=0;
        while(pos<line.size() && line[pos].isSpace()) { indent+=line[pos]=='\t'?4:1; ++pos; }
        auto title=line.mid(pos).trimmed();
        title.remove(QRegularExpression("^(?:[-*+] |[0-9]+[.)] |#{1,6} )"));
        if(title.isEmpty()) continue;
        if(title.size()>MaxText || id>MaxNodes) return fail("Outline exceeds the node or text limit.");
        while(indents.size()>1 && indent<=indents.last()) { indents.removeLast(); stack.removeLast(); }
        const int parent=stack.last(); children[parent].append(id);
        records.append(QJsonObject{{"id",id},{"parent",parent},{"children",QJsonArray{}},
            {"text",title.toHtmlEscaped()},{"notes",""},{"folded",false},{"task",false},{"checked",false},{"x",0},{"y",0}});
        stack.append(id++); indents.append(indent);
    }
    for(int i=0;i<records.size();++i) { auto n=records[i].toObject();n["children"]=children[n["id"].toInt()];records[i]=n; }
    document["nodes"]=records;
    return pasteBranchData(QJsonDocument(QJsonObject{{"format","mindarchy-branches"},{"version",1},{"document",document}}).toJson());
}

bool Engine::copyBranches() {
    const auto bytes=branchData(); if(bytes.isEmpty()) return fail("Select a branch to copy.");
    if(bytes.size()>20*1024*1024) return fail("Copied branches exceed the 20 MB clipboard limit.");
    auto *mime=new QMimeData;
    mime->setData("application/x-mindarchy-branches+json",bytes);
    const auto doc=QJsonDocument::fromJson(bytes).object()["document"].toObject();
    QHash<int,QJsonObject> nodes; for(auto v:doc["nodes"].toArray()) nodes[v.toObject()["id"].toInt()]=v.toObject();
    QStringList lines; QVector<QPair<int,int>> pending{{1,-1}};
    while(!pending.isEmpty()) {
        auto entry=pending.takeLast(); const auto n=nodes[entry.first];
        if(entry.first!=1) { QTextDocument text;text.setHtml(n["text"].toString());lines.append(QString(entry.second*2,' ')+text.toPlainText().replace('\n',' ')); }
        auto kids=n["children"].toArray(); for(auto it=kids.end();it!=kids.begin();) { --it;pending.append({(*it).toInt(),entry.second+1}); }
    }
    mime->setText(lines.join('\n')); QGuiApplication::clipboard()->setMimeData(mime);
    emit clipboardMessage("Branches copied"); return true;
}
bool Engine::pasteBranches() {
    const auto *mime=QGuiApplication::clipboard()->mimeData(); if(!mime) return false;
    if(mime->hasFormat("application/x-mindarchy-branches+json")) return pasteBranchData(mime->data("application/x-mindarchy-branches+json"));
    if(mime->hasText()) return pasteOutline(mime->text());
    return fail("Clipboard has no branches or outline text.");
}


bool Engine::setResource(int node, int index, QString kind, QString name, QString target) {
    if(!m_nodes.contains(node)) return fail("The node no longer exists.");
    auto &items=m_nodes[node].resources;
    if(index < -1 || index>=items.size() || (index==-1 && items.size()>=100)) return fail("Resource limit or invalid selection.");
    target=target.trimmed(); name=name.trimmed();
    if(kind=="file") {
        if(target.startsWith("file:")) target=QUrl(target).toLocalFile();
        if(target.isEmpty()) return fail("Choose a file.");
        if(QDir::isRelativePath(target)) {
            if(m_documentPath.isEmpty()) return fail("Save the mind map before using a relative file path.");
            target=QFileInfo(m_documentPath).absoluteDir().absoluteFilePath(target);
        }
        target=QDir::cleanPath(target);
    } else if(kind=="url" && !target.contains("://")) target="https://"+target;
    QVariantMap resource{{"kind",kind},{"name",name},{"target",target}};
    if(!NodeResources::valid(resource)) return fail("Enter an HTTP(S) web address or a valid file path.");
    if(index>=0 && items[index].toMap()==resource) return true;
    if (!beginLocalEdit()) return false;
    if(index<0) m_nodes[node].resources.append(resource); else m_nodes[node].resources[index]=resource;
    m_error.clear(); rebuild(); return true;
}
bool Engine::removeResource(int node,int index) {
    if(!m_nodes.contains(node) || index<0 || index>=m_nodes[node].resources.size()) return false;
    if (!beginLocalEdit()) return false;
    m_nodes[node].resources.removeAt(index); m_error.clear(); rebuild(); return true;
}
bool Engine::openResource(int node,int index) {
    if(!m_nodes.contains(node) || index<0 || index>=m_nodes[node].resources.size()) return false;
    const auto r=m_nodes[node].resources[index].toMap();
    if(!NodeResources::valid(r)) return fail("Invalid resource.");
    const bool file=r["kind"]=="file"; const auto target=r["target"].toString();
    if(file && !QFileInfo::exists(target)) return fail("This file could not be found. Edit the resource to choose its new location.");
    if(!QDesktopServices::openUrl(file?QUrl::fromLocalFile(target):QUrl(target))) return fail("The resource could not be opened by the system.");
    return true;
}

QVariantList Engine::applicationWindows() const {
    auto windows=m_listWindows ? m_listWindows() : QVariantList();
    for(auto &item:windows) { auto entry=item.toMap(); if(!entry.contains("windowId")) entry["current"]=entry["pid"].toLongLong()==QCoreApplication::applicationPid(); item=entry; }
    return windows;
}
void Engine::activateApplicationWindow(qint64 pid) {
    if(!m_activateWindow) return;
    for(const auto &item:applicationWindows()) if(item.toMap()["pid"].toLongLong()==pid) { m_activateWindow(pid); return; }
}
void Engine::cycleApplicationWindow(int direction) {
    const auto windows=applicationWindows(); if(windows.isEmpty()) return;
    int current=-1; for(int i=0;i<windows.size();++i) if(windows[i].toMap()["current"].toBool()) current=i;
    const int next=(current+(direction<0 ? -1 : 1)+windows.size())%windows.size();
    activateApplicationWindow(windows[next].toMap()["pid"].toLongLong());
}

QVariantList Engine::recentDocuments() const {
    auto entries = RecentDocuments(m_recentDirectory).list();
    for (auto &entry : entries) {
        auto item = entry.toMap();
        const QFileInfo file(item["path"].toString());
        const auto modified = file.lastModified();
        const auto encoded = file.absoluteFilePath().toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        item.insert("thumbnail", QString("image://recent/%1/%2-%3").arg(QString::fromLatin1(encoded)).arg(modified.toMSecsSinceEpoch()).arg(file.size()));
        item.insert("folder", QDir::toNativeSeparators(file.absolutePath()));
        item.insert("modifiedAt", modified);
        item.insert("modified", modified.toString("d MMM yyyy"));
        entry = item;
    }
    return entries;
}
QVariantList Engine::recentMaps() const {
    // Only the welcome cards sort by modification time. Menus keep history order.
    auto maps = recentDocuments();
    std::stable_sort(maps.begin(), maps.end(), [](const QVariant &a, const QVariant &b) {
        const auto left = a.toMap(), right = b.toMap();
        const bool available = left["available"].toBool();
        if (available != right["available"].toBool()) return available;
        return available && left["modifiedAt"].toDateTime() > right["modifiedAt"].toDateTime();
    });
    return maps.mid(0, 6);
}
void Engine::clearRecentDocuments() { RecentDocuments(m_recentDirectory).clear(); }
bool Engine::requestOpenDocument(QString path) {
    path=QFileInfo(localPath(path)).absoluteFilePath();
    Engine candidate(nullptr,InitialContent::Blank);
    if(!candidate.open(path)) return fail(candidate.error());
    emit openDocumentRequested(path); return true;
}

QSizeF Engine::contentSize(int id) const {
    const auto n=m_nodes.value(id);
    if(n.kind=="date") return Calendar::size(n.calendar)*Calendar::textScale(n.text,textFamily(),mindarchyNodeFontSize(n.depth));
    TextMeasure measure;
    return measureText(n.text,n.task,measure,n.style.value("width").toDouble(),{},n.depth) ? measure.size : QSizeF(100,42);
}
bool Engine::importImage(int id,QString path) {
    NodeImage image;
    if(!NodeImage::importFile(path,image)) return fail("Cannot read this image. Use a supported image under 64 MB and 64 megapixels.");
    return setImage(id,image);
}
bool Engine::setImage(int id,const NodeImage &image,bool preservePlacement) {
    if(!m_nodes.contains(id) || image.empty()) return false;
    NodeImage validated;
    if(!NodeImage::fromJson(image.json(),validated)) return fail("Invalid image.");
    qint64 bytes=validated.data.size(), pixels=validated.pixels.sizeInBytes();
    for(auto it=m_nodes.cbegin();it!=m_nodes.cend();++it) if(it.key()!=id) {
        bytes+=it->image.data.size(); pixels+=it->image.pixels.sizeInBytes();
    }
    if(bytes>NodeImage::DocumentImageLimit || pixels>NodeImage::DecodedLimit) return fail("Images exceed the document limit (12 MB compressed or 128 MB decoded). Remove an image before adding another.");
    if(documentBytes().size()+validated.data.size()*4/3-m_nodes[id].image.data.size()*4/3>20*1024*1024-1024)
        return fail("Adding this image would exceed the 20 MB document limit.");
    if(preservePlacement && hasImage(id)) validated.placement=m_nodes[id].image.placement;
    if (!beginLocalEdit()) return false;
    m_nodes[id].image=validated; rebuild(); return true;
}
bool Engine::resizeImage(int id,double width) {
    if(!m_nodes.contains(id) || m_nodes[id].image.empty() || !std::isfinite(width)) return false;
    const auto next=m_nodes[id].image.boundedWidth(width);
    if(qFuzzyCompare(next,m_nodes[id].image.width)) return false;
    if (!beginLocalEdit()) return false;
    m_nodes[id].image.width=next; rebuild(); return true;
}
bool Engine::removeImage(int id) {
    if(!m_nodes.contains(id) || m_nodes[id].image.empty()) return false;
    if (!beginLocalEdit()) return false;
    m_nodes[id].image={}; rebuild(); return true;
}
void Engine::copyImage(int id) {
    if(!hasImage(id)) return;
    auto *mime=new QMimeData;
    mime->setImageData(m_nodes[id].image.pixels);
    mime->setData("application/x-mindarchy-image+json",QJsonDocument(m_nodes[id].image.json()).toJson(QJsonDocument::Compact));
    QGuiApplication::clipboard()->setMimeData(mime);
}

bool Engine::setImagePlacement(int id,QString placement) {
    if(!hasImage(id) || !NodeImage::validPlacement(placement) || m_nodes[id].image.placement==placement) return false;
    if (!beginLocalEdit()) return false;
    m_nodes[id].image.placement=placement; rebuild(); return true;
}

bool Engine::clipboardHasImage() const {
    const auto *mime=QGuiApplication::clipboard()->mimeData();
    return mime && (mime->hasFormat("application/x-mindarchy-image+json") || mime->hasImage());
}
bool Engine::cutImage(int id) {
    if(m_viewOnly || !hasImage(id)) return false;
    copyImage(id); return removeImage(id);
}
bool Engine::pasteImage(int id) {
    if(!m_nodes.contains(id)) return false;
    const auto *mime=QGuiApplication::clipboard()->mimeData();
    if(!mime) return false;
    NodeImage image;
    if(mime->hasFormat("application/x-mindarchy-image+json")) {
        if(!NodeImage::fromJson(QJsonDocument::fromJson(mime->data("application/x-mindarchy-image+json")).object(),image)) return false;
    } else if(!mime->hasImage() || !NodeImage::importPixels(qvariant_cast<QImage>(mime->imageData()),image)) return false;
    // setImage validates all budgets and creates one undo checkpoint. Paste uses
    // the source placement, whereas replacement from a file retains the target's.
    return setImage(id,image,false);
}

bool Engine::applyRemoteDocumentBytes(const QByteArray &bytes,
                                     const std::function<QByteArray(const QByteArray &)> &rebaseHistory) {
    Engine candidate(nullptr, InitialContent::Blank);
    if (!candidate.loadDocumentBytes(bytes, m_documentPath)) return fail(candidate.error());
    // Wire projections renumber nodes. Keep local IDs stable for the canvas editor,
    // focus, animations and any pending interaction that still references an ID.
    QHash<QString, int> localIds;
    const QString rootIdentity = candidate.m_nodes.value(1).syncId;
    localIds.insert(rootIdentity, 1);
    int nextLocalId = m_nextId;
    for (const auto &node : m_nodes) {
        if (node.id != 1 && node.syncId != rootIdentity)
            localIds.insert(node.syncId, node.id);
        nextLocalId = std::max(nextLocalId, node.id + 1);
    }
    const auto preserveLocalIds = [&](State &incoming) {
        QHash<int, int> remap;
        for (const auto &node : incoming.nodes) {
            if (!localIds.contains(node.syncId)) localIds.insert(node.syncId, nextLocalId++);
            remap.insert(node.id, localIds.value(node.syncId));
        }
        QHash<int, MapNode> nodes;
        for (auto node : incoming.nodes) {
            node.id = remap.value(node.id);
            if (node.parent >= 0) node.parent = remap.value(node.parent);
            for (int &child : node.children) child = remap.value(child);
            nodes.insert(node.id, node);
        }
        for (auto &edge : incoming.connections) {
            edge.first = remap.value(edge.first);
            edge.second = remap.value(edge.second);
        }
        incoming.selected = remap.value(incoming.selected, 1);
        QSet<int> selection;
        for (int id : incoming.selection) selection.insert(remap.value(id, 1));
        incoming.selection = selection;
        incoming.nodes = nodes;
        incoming.nextId = nextLocalId;
    };
    State projected = candidate.state();
    preserveLocalIds(projected);
    if(!candidate.restore(projected)) return fail(candidate.error());
    if (candidate.documentBytes() == documentBytes()) return true;
    const auto preserveSelection = [](State &next, const State &previous) {
        QHash<QString, int> ids;
        for (const auto &node : next.nodes) ids.insert(node.syncId, node.id);
        next.selection.clear();
        for (int id : previous.selection) {
            const int mapped = ids.value(previous.nodes.value(id).syncId, -1);
            if (mapped > 0) next.selection.insert(mapped);
        }
        next.selected = ids.value(previous.nodes.value(previous.selected).syncId, 1);
        if (next.selection.isEmpty()) next.selection.insert(next.selected);
    };
    const auto rebaseStack = [&](QVector<State> &stack) {
        QVector<State> rebased;
        for (const auto &old : stack) {
            Engine snapshot(nullptr, InitialContent::Blank);
            snapshot.restore(old);
            const QByteArray updated = rebaseHistory(snapshot.documentBytes(m_documentPath));
            if (updated.isEmpty() || !snapshot.loadDocumentBytes(updated, m_documentPath)) continue;
            State next = snapshot.state();
            preserveLocalIds(next);
            preserveSelection(next, old);
            rebased.append(next);
        }
        stack = rebased;
    };
    rememberEdit();
    rebaseStack(m_undo);
    rebaseStack(m_redo);
    State next = candidate.state();
    next.nextId = nextLocalId;
    preserveSelection(next, state());
    m_textCache.clear();
    if(!restore(next)) return false;
    m_checkedRevision = ~quint64(0);
    emit changed();
    return true;
}
