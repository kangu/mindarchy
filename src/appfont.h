#pragma once
#include <QString>
#include <QStringList>
#include <QFontDatabase>

// Use the host's UI sans serif; keep measurement, canvas, export and editor identical.
inline QString mindarchyTextFamily() {
#ifdef Q_OS_WIN
    return QStringLiteral("Segoe UI");
#elif defined(Q_OS_MACOS)
    // Explicit family also resolves in offscreen Quick Look and export processes.
    return QStringLiteral("Helvetica Neue");
#else
    const auto families=QFontDatabase::families();
    for(const auto &name : {QStringLiteral("Inter"),QStringLiteral("Noto Sans"),QStringLiteral("DejaVu Sans")})
        if(families.contains(name)) return name;
    return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
#endif
}

// Shared by measurement, canvas, editing and export. Explicit HTML sizes never
// override the hierarchy; all other character formatting is preserved.
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlock>
#include <algorithm>
inline int mindarchyNodeFontSize(int depth) {
    return depth <= 0 ? 20 : qMax(14, 19 - depth);
}
inline void applyMindarchyNodeSize(QTextDocument &doc, int size) {
    QFont base=doc.defaultFont(); base.setPixelSize(size); doc.setDefaultFont(base);
    QVector<QPair<QTextCursor,QTextCharFormat>> changes;
    for(auto block=doc.begin();block.isValid();block=block.next()) {
        QTextCursor blockCursor(block);
        auto blockChar=block.charFormat();
        blockChar.clearProperty(QTextFormat::FontPointSize);
        blockChar.clearProperty(QTextFormat::FontSizeAdjustment);
        blockChar.setProperty(QTextFormat::FontPixelSize,size);
        if(blockChar!=block.charFormat()) blockCursor.setBlockCharFormat(blockChar);
        for(auto it=block.begin();!it.atEnd();++it) {
            const auto fragment=it.fragment(); auto format=fragment.charFormat();
            format.clearProperty(QTextFormat::FontPointSize);
            format.clearProperty(QTextFormat::FontSizeAdjustment);
            format.setProperty(QTextFormat::FontPixelSize,size);
            QTextCursor cursor(&doc); cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position()+fragment.length(),QTextCursor::KeepAnchor);
            if(format!=fragment.charFormat()) changes.append({cursor,format});
        }
    }
    for(auto &change:changes) change.first.setCharFormat(change.second);
}
// Clipboard text takes the branch font already on the node: family, size, color,
// and the emphasis of the node's own text. Source bold, color, and font are dropped.
inline QTextCharFormat mindarchyBranchFormat(const QTextDocument &doc, int size, QColor color, int sample = 0) {
    QTextCharFormat format;
    QString family=doc.defaultFont().family();
    bool bold=false, italic=false, underline=false, strike=false;
    if(sample>=0 && sample<doc.characterCount()-1) {
        QTextCursor cursor(const_cast<QTextDocument *>(&doc));
        cursor.setPosition(sample);
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        const auto base=cursor.charFormat();
        if(!base.font().family().isEmpty()) family=base.font().family();
        bold=base.font().bold(); italic=base.fontItalic();
        underline=base.fontUnderline(); strike=base.fontStrikeOut();
    }
    format.setFontFamilies({family});
    format.setProperty(QTextFormat::FontPixelSize, size);
    format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    format.setFontItalic(italic);
    format.setFontUnderline(underline);
    format.setFontStrikeOut(strike);
    format.setForeground(color);
    return format;
}
inline void insertBranchPlainText(QTextDocument &doc, int start, int end, const QString &plain, int size, QColor color) {
    if(plain.isEmpty() || start<0 || end<start) return;
    const int sample=start>0 ? start-1 : 0;
    const QTextCharFormat format=mindarchyBranchFormat(doc, size, color, doc.characterCount()>1 ? sample : -1);
    QTextCursor cursor(&doc);
    cursor.beginEditBlock();
    cursor.setPosition(std::min(start, doc.characterCount()-1));
    cursor.setPosition(std::min(end, doc.characterCount()-1), QTextCursor::KeepAnchor);
    cursor.insertText(plain, format);
    cursor.endEditBlock();
}
