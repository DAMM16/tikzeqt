#include "texhighlighter.h"
#include <QtCore>
#include <QColor>


TexHighlighter::TexHighlighter(QTextDocument *parent) :
    QSyntaxHighlighter(parent)
{
    HighlightingRule rule;

    keywordFormat.setForeground(QColor(120, 45, 160));
    keywordFormat.setFontWeight(QFont::Bold);
    QStringList keywords;
    keywords << "documentclass" << "usepackage" << "usetikzlibrary" << "tikzset"
             << "tikzstyle" << "begin" << "end" << "input" << "include"
             << "def" << "newcommand" << "renewcommand";
    foreach (const QString &keyword, keywords) {
        rule.pattern = QRegExp("\\\\" + keyword + "\\b");
        rule.format = keywordFormat;
        highlightingRules.append(rule);
    }

    tikzCommandFormat.setForeground(QColor(0, 80, 170));
    tikzCommandFormat.setFontWeight(QFont::Bold);
    QStringList tikzCommands;
    tikzCommands << "draw" << "path" << "node" << "coordinate" << "fill"
                 << "filldraw" << "clip" << "shade" << "shadedraw"
                 << "pattern" << "matrix" << "foreach" << "scope"
                 << "grid" << "arc";
    foreach (const QString &command, tikzCommands) {
        rule.pattern = QRegExp("\\\\" + command + "\\b");
        rule.format = tikzCommandFormat;
        highlightingRules.append(rule);
    }

    genericCommandFormat.setForeground(QColor(40, 105, 120));
    rule.pattern = QRegExp("\\\\[A-Za-z@]+\\*?");
    rule.format = genericCommandFormat;
    highlightingRules.append(rule);

    environmentFormat.setForeground(QColor(140, 70, 0));
    environmentFormat.setFontWeight(QFont::Bold);
    rule.pattern = QRegExp("\\\\(begin|end)\\s*\\{[^}]+\\}");
    rule.format = environmentFormat;
    highlightingRules.append(rule);

    coordinateFormat.setForeground(QColor(170, 70, 0));
    coordinateFormat.setFontWeight(QFont::Bold);
    rule.pattern = QRegExp("\\([+-]?\\d+(?:\\.\\d+)?,\\s*[+-]?\\d+(?:\\.\\d+)?\\)");
    rule.format = coordinateFormat;
    highlightingRules.append(rule);

    numberFormat.setForeground(QColor(140, 0, 120));
    rule.pattern = QRegExp("\\b[-+]?\\d+(\\.\\d+)?\\s*(cm|pt|mm|em|ex|in|deg)?\\b");
    rule.format = numberFormat;
    highlightingRules.append(rule);

    optionFormat.setForeground(QColor(95, 95, 95));
    rule.pattern = QRegExp("\\[[^\\]]*\\]");
    rule.format = optionFormat;
    highlightingRules.append(rule);

    braceFormat.setForeground(QColor(70, 70, 70));
    braceFormat.setFontWeight(QFont::Bold);
    rule.pattern = QRegExp("[{}\\[\\]();]");
    rule.format = braceFormat;
    highlightingRules.append(rule);

    quotationFormat.setForeground(Qt::darkGreen);
    rule.pattern = QRegExp("\".*\"");
    rule.format = quotationFormat;
    highlightingRules.append(rule);

    singleLineCommentFormat.setForeground(QColor(150, 150, 150));
    singleLineCommentFormat.setFontItalic(true);
}

void TexHighlighter::highlightBlock(const QString &text)
 {
     foreach (const HighlightingRule &rule, highlightingRules) {
         QRegExp expression(rule.pattern);
         int index = expression.indexIn(text);
         while (index >= 0) {
             int length = expression.matchedLength();
             setFormat(index, length, rule.format);
             index = expression.indexIn(text, index + length);
         }
     }

     for (int i = 0; i < text.length(); ++i) {
         if (text[i] == '%' && (i == 0 || text[i - 1] != '\\')) {
             setFormat(i, text.length() - i, singleLineCommentFormat);
             break;
         }
     }
 }
