#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>

#include <functional>

class GameModel;

// What the user writes down about a game. Each note is a Markdown file with the game's name, so any
// other program can open it as well.
class Notes : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)
public:
    explicit Notes(const GameModel *games, QObject *parent = nullptr);
    ~Notes() override { flush(); }
    int revision() const { return m_revision; }
    static QString folder();

    Q_INVOKABLE QString of(const QString &id, int revision = 0) const;
    Q_INVOKABLE void set(const QString &id, const QString &text); // written a moment later
    Q_INVOKABLE void flush();
    Q_INVOKABLE void openFile(const QString &id); // in the program for Markdown

    std::function<QStringList(const QString &id)> copies; // of the same game, from other stores

    QString file(const QString &id) const; // the path, whether it's there or not

signals:
    void changed();
    void failed(const QString &text);

private:
    const GameModel *m_games;
    QHash<QString, QString> m_names;   // id → file, as a game can get another name later
    QHash<QString, QString> m_waiting; // path → text
    QTimer m_soon;
    int m_revision = 0;
};
