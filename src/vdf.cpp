#include "vdf.h"

#include <QFile>

namespace {

enum class Tok { End, Text, Open, Close };

struct Lexer
{
    const QByteArray &d;
    qsizetype i = 0;
    QString text = {};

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

} // namespace

const Vdf &Vdf::operator[](QStringView key) const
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
