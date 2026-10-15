#pragma once
#include <QHash>
#include <QSet>
#include <QSGNode>
#include <QVector>
#include <algorithm>

// Render-thread ownership, including nodes temporarily detached by culling.
// Active geometry cannot be evicted; trim drops least-recently-used inactive
// entries first, retaining no inactive entries if the active set exceeds budget.
template<typename Key> class SceneNodeCache {
public:
    ~SceneNodeCache() { clear(); }
    SceneNodeCache() = default;
    SceneNodeCache(const SceneNodeCache &) = delete;
    SceneNodeCache &operator=(const SceneNodeCache &) = delete;
    QSGNode *find(const Key &key) {
        auto it = m_entries.find(key);
        if (it == m_entries.end()) return nullptr;
        it->used = ++m_clock;
        return it->node;
    }
    void insert(const Key &key, QSGNode *node, qsizetype bytes) {
        remove(key);
        node->setFlag(QSGNode::OwnedByParent, false);
        m_entries.insert(key, {node, bytes, ++m_clock});
        m_bytes += bytes;
    }
    void remove(const Key &key) {
        auto it = m_entries.find(key);
        if (it == m_entries.end()) return;
        m_bytes -= it->bytes;
        if (it->node->parent()) it->node->parent()->removeChildNode(it->node);
        delete it->node;
        m_entries.erase(it);
    }
    void trim(qsizetype byteLimit, qsizetype countLimit) {
        if (m_bytes <= byteLimit && m_entries.size() <= countLimit) return;
        QVector<Key> inactive;
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
            if (!it->node->parent()) inactive.append(it.key());
        std::sort(inactive.begin(), inactive.end(), [this](const Key &a, const Key &b) {
            return m_entries.value(a).used < m_entries.value(b).used;
        });
        for (const auto &key : inactive) {
            if (m_bytes <= byteLimit && m_entries.size() <= countLimit) break;
            remove(key);
        }
    }
    qsizetype bytes() const { return m_bytes; }
    qsizetype size() const { return m_entries.size(); }
    void clear() { while (!m_entries.isEmpty()) remove(m_entries.begin().key()); }
private:
    struct Entry { QSGNode *node; qsizetype bytes; quint64 used; };
    QHash<Key, Entry> m_entries;
    qsizetype m_bytes = 0;
    quint64 m_clock = 0;
};

// Keep unchanged children in place, preserving painter order without marking
// retained geometry dirty simply because the camera crossed a culling margin.
inline void syncSceneChildren(QSGNode *parent, const QVector<QSGNode *> &wanted) {
    QSet<QSGNode *> keep(wanted.cbegin(), wanted.cend());
    for (auto *node = parent->firstChild(); node;) {
        auto *next = node->nextSibling();
        if (!keep.contains(node)) parent->removeChildNode(node);
        node = next;
    }
    QSGNode *previous = nullptr;
    for (auto *node : wanted) {
        if (node->parent() != parent || node->previousSibling() != previous) {
            if (node->parent()) node->parent()->removeChildNode(node);
            if (previous) parent->insertChildNodeAfter(node, previous);
            else parent->prependChildNode(node);
        }
        previous = node;
    }
}
