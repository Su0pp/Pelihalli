#include "vdf.h"

#include <QFile>
#include <QtEndian>

using namespace Qt::StringLiterals;

namespace {

enum class Tok { End, Text, Open, Close };

struct Lexer
{
    const QByteArray &d;
    qsizetype i = 0;
    QString text = {};
    qsizetype from = 0; // where the last one begins

    Tok next()
    {
        for (;;) {
            while (i < d.size() && (uchar(d[i]) <= ' '))
                ++i;
            if (i + 1 < d.size() && d[i] == '/' && d[i + 1] == '/') {
                while (i < d.size() && d[i] != '\n')
                    ++i;
                continue;
            }
            if (i < d.size() && d[i] == '[') { // platform condition such as [$WIN32]
                while (i < d.size() && d[i] != ']' && d[i] != '\n')
                    ++i;
                ++i;
                continue;
            }
            break;
        }
        if (i >= d.size())
            return Tok::End;
        const char c = d[i];
        from = i;
        if (c == '{') { ++i; return Tok::Open; }
        if (c == '}') { ++i; return Tok::Close; }
        QByteArray out;
        if (c == '"') {
            ++i;
            while (i < d.size() && d[i] != '"') {
                if (d[i] == '\\' && i + 1 < d.size()) {
                    const char e = d[++i];
                    out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
                } else {
                    out += d[i];
                }
                ++i;
            }
            ++i;
        } else {
            while (i < d.size() && uchar(d[i]) > ' ' && d[i] != '{' && d[i] != '}' && d[i] != '"')
                out += d[i++];
        }
        text = QString::fromUtf8(out);
        return Tok::Text;
    }
};

void readSection(Lexer &lex, Vdf &into, int depth)
{
    for (;;) {
        const Tok t = lex.next();
        if (t == Tok::End || t == Tok::Close)
            return;
        if (t == Tok::Open)
            continue; // stray brace
        Vdf node;
        node.name = lex.text;
        const Tok v = lex.next();
        if (v == Tok::Open) {
            if (depth > 100)
                return;
            readSection(lex, node, depth + 1);
        } else if (v == Tok::Text) {
            node.value = lex.text;
        } else {
            return;
        }
        into.children.append(node);
    }
}

// Section after section of: type, name up to a zero, value. 8 ends a section.
void readBinary(const uchar *&p, const uchar *end, Vdf &into, int depth)
{
    const auto text = [&]() -> QString {
        const uchar *from = p;
        while (p < end && *p)
            ++p;
        const QString s = QString::fromUtf8(reinterpret_cast<const char *>(from), p - from);
        if (p < end)
            ++p;
        return s;
    };
    while (p < end) {
        const uchar type = *p++;
        if (type == 8 || type == 11)
            return;
        Vdf node;
        node.name = text();
        const int size = type == 7 || type == 10 ? 8 : type == 2 || type == 3 || type == 4 || type == 6 ? 4 : 0;
        if (type == 0 && depth < 32) {
            readBinary(p, end, node, depth + 1);
        } else if (type == 1) {
            node.value = text();
        } else if (size && end - p >= size) {
            node.value = type == 7 ? QString::number(qFromLittleEndian<quint64>(p)) : type == 10 ? QString::number(qFromLittleEndian<qint64>(p))
                       : type == 3 ? QString::number(qFromLittleEndian<float>(p)) : QString::number(qFromLittleEndian<qint32>(p));
            p += size;
        } else {
            p = end; // broken: there's no telling where anything is from here
            return;
        }
        into.children.append(node);
    }
}

} // namespace

const Vdf &Vdf::operator[](QStringView key) const &
{
    static const Vdf none;
    for (const Vdf &c : children)
        if (key.compare(c.name, Qt::CaseInsensitive) == 0)
            return c;
    return none;
}

Vdf Vdf::parse(const QByteArray &data)
{
    Vdf root;
    Lexer lex{data};
    readSection(lex, root, 0);
    return root;
}

Vdf Vdf::load(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? parse(f.readAll()) : Vdf();
}

Vdf Vdf::parseBinary(const QByteArray &data)
{
    Vdf root;
    const auto *p = reinterpret_cast<const uchar *>(data.constData());
    readBinary(p, p + data.size(), root, 0);
    return root;
}

Vdf Vdf::loadBinary(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? parseBinary(f.readAll()) : Vdf();
}

bool Vdf::put(QByteArray &data, const QStringList &path, qsizetype known, const QString &value)
{
    const auto quoted = [](QString s) { return '"' + s.replace(u'\\', "\\\\"_L1).replace(u'"', "\\\""_L1).replace(u'\n', "\\n"_L1).toUtf8() + '"'; };
    Lexer lex{data};
    qsizetype depth = 0;
    for (;;) {
        const Tok t = lex.next();
        if (t == Tok::Open)
            return false; // not a file to touch
        if (t == Tok::End && depth > 0)
            return false; // cut off
        if (t == Tok::End || t == Tok::Close) {
            if (depth < known)
                return false;
            // It isn't in this section yet: it goes in front of the closing brace, on lines of its own
            qsizetype at = lex.from;
            while (at > 0 && (data[at - 1] == '\t' || data[at - 1] == ' '))
                --at;
            QByteArray add;
            if (at > 0 && data[at - 1] != '\n')
                add = "\n";
            for (qsizetype d = depth; d < path.size(); ++d) {
                add += QByteArray(d, '\t') + quoted(path.at(d));
                add += d + 1 < path.size() ? "\n" + QByteArray(d, '\t') + "{\n" : "\t\t" + quoted(value) + '\n';
            }
            for (qsizetype d = path.size() - 2; d >= depth; --d)
                add += QByteArray(d, '\t') + "}\n";
            data.insert(at, add);
            return true;
        }
        const bool here = lex.text.compare(path.at(depth), Qt::CaseInsensitive) == 0;
        const Tok v = lex.next();
        if (v == Tok::Open) {
            if (here && depth + 1 < path.size()) {
                ++depth;
                continue;
            }
            for (int open = 1; open > 0;) { // past it
                const Tok s = lex.next();
                if (s == Tok::End)
                    return false;
                open += s == Tok::Open ? 1 : s == Tok::Close ? -1 : 0;
            }
        } else if (v == Tok::Text) {
            if (here && depth + 1 == path.size()) {
                data.replace(lex.from, lex.i - lex.from, quoted(value));
                return true;
            }
        } else {
            return false;
        }
    }
}

bool Vdf::whole(const QByteArray &data)
{
    Lexer lex{data};
    int open = 0;
    for (Tok t = lex.next(); t != Tok::End; t = lex.next()) {
        open += t == Tok::Open ? 1 : t == Tok::Close ? -1 : 0;
        if (open < 0)
            return false;
    }
    return open == 0;
}
