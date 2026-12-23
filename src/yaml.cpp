#include "yaml.h"

#include <QFile>
#include <QStringList>
#include <QVariantList>

using namespace Qt::StringLiterals;

namespace {

struct Reader
{
    QStringList lines;
    qsizetype at = 0;

    static int indentOf(const QString &l)
    {
        int n = 0;
        while (n < l.size() && l[n] == u' ')
            ++n;
        return n;
    }
    static bool blank(const QString &l) { return l.trimmed().isEmpty() || l.trimmed().startsWith(u'#'); }
    void skip()
    {
        while (at < lines.size() && (blank(lines[at]) || lines[at] == "---"_L1))
            ++at;
    }

    // Where the text that starts with a quote ends; -1 when it goes on on the next line
    static qsizetype closing(const QString &s)
    {
        const QChar q = s[0];
        for (qsizetype i = 1; i < s.size(); ++i) {
            if (q == u'"' && s[i] == u'\\')
                ++i;
            else if (s[i] == q && q == u'\'' && i + 1 < s.size() && s[i + 1] == q)
                ++i;
            else if (s[i] == q)
                return i;
        }
        return -1;
    }

    static QString unquote(const QString &s)
    {
        if (s[0] == u'\'')
            return s.mid(1).replace("''"_L1, "'"_L1);
        QString out;
        for (qsizetype i = 1; i < s.size(); ++i) {
            if (s[i] != u'\\' || i + 1 == s.size()) {
                out += s[i];
                continue;
            }
            const QChar c = s[++i];
            const int digits = c == u'x' ? 2 : c == u'u' ? 4 : c == u'U' ? 8 : 0;
            if (digits) {
                const char32_t code = s.mid(i + 1, digits).toUInt(nullptr, 16);
                out += QString::fromUcs4(&code, 1);
                i += digits;
            } else {
                out += c == u'n' ? QChar(u'\n') : c == u't' ? QChar(u'\t') : c;
            }
        }
        return out;
    }

    // A value that began on the current line, with the lines it was wrapped onto
    QVariant scalar(QString s, int indent)
    {
        ++at;
        if (s.startsWith(u'\'') || s.startsWith(u'"')) {
            const bool two = s[0] == u'"';
            while (closing(s) < 0 && at < lines.size()) {
                const QString next = lines[at++].trimmed();
                if (two && s.endsWith(u'\\') && !s.endsWith("\\\\"_L1))
                    s = s.chopped(1) + (next.startsWith("\\ "_L1) ? next.mid(1) : next);
                else
                    s += next.isEmpty() ? QString(u'\n') : s.endsWith(u'\n') ? next : QString(u' ' + next);
            }
            const qsizetype end = closing(s);
            return unquote(end < 0 ? s : s.first(end));
        }
        if (s.startsWith(u'|') || s.startsWith(u'>')) {
            QStringList block;
            while (at < lines.size() && (lines[at].trimmed().isEmpty() || indentOf(lines[at]) > indent))
                block << lines[at++].trimmed();
            return block.join(s[0] == u'|' ? u'\n' : u' ').trimmed();
        }
        while (at < lines.size() && !lines[at].trimmed().isEmpty() && indentOf(lines[at]) > indent)
            s += u' ' + lines[at++].trimmed();
        if (s == "{}"_L1)
            return QVariantMap();
        if (s == "[]"_L1)
            return QVariantList();
        return s == "null"_L1 || s == "~"_L1 ? QString() : s;
    }

    // "key: value" → where the value begins, or -1
    static qsizetype colon(const QString &s)
    {
        qsizetype i = 0;
        if (s.startsWith(u'\'') || s.startsWith(u'"')) {
            i = closing(s) + 1;
            if (i <= 0)
                return -1;
        }
        for (; i < s.size(); ++i)
            if (s[i] == u':' && (i + 1 == s.size() || s[i + 1] == u' '))
                return i;
        return -1;
    }

    QVariant value(const QString &rest, int indent)
    {
        if (!rest.isEmpty())
            return scalar(rest, indent);
        ++at;
        skip();
        if (at < lines.size()) {
            const int next = indentOf(lines[at]);
            const bool list = lines[at].trimmed().startsWith("- "_L1) || lines[at].trimmed() == "-"_L1;
            if (list && next >= indent)
                return this->list(next);
            if (next > indent)
                return map(next);
        }
        return QString();
    }

    QVariantList list(int indent)
    {
        QVariantList out;
        for (skip(); at < lines.size() && indentOf(lines[at]) == indent && lines[at].mid(indent).startsWith(u'-'); skip()) {
            const QString rest = lines[at].mid(indent + 1).trimmed();
            const qsizetype start = lines[at].indexOf(rest, indent + 1);
            if (!rest.isEmpty() && colon(rest) >= 0) { // a map that starts on this line
                lines[at] = QString(start, u' ') + rest;
                out << map(int(start));
            } else {
                out << value(rest, indent);
            }
        }
        return out;
    }

    QVariantMap map(int indent)
    {
        QVariantMap out;
        for (skip(); at < lines.size() && indentOf(lines[at]) == indent; skip()) {
            const QString s = lines[at].mid(indent).trimmed();
            const qsizetype c = colon(s);
            if (c < 0 || s.startsWith("- "_L1))
                break;
            QString key = s.first(c);
            if (key.startsWith(u'\'') || key.startsWith(u'"'))
                key = unquote(key.chopped(1));
            out.insert(key, value(s.mid(c + 1).trimmed(), indent));
        }
        return out;
    }
};

} // namespace

QVariantMap Yaml::parse(const QString &text)
{
    Reader r{ text.split(u'\n') };
    r.skip();
    return r.map(0);
}

QVariantMap Yaml::read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? parse(QString::fromUtf8(f.readAll())) : QVariantMap();
}
