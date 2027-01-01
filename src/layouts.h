#pragma once

#include "padlayout.h"

#include <QHash>
#include <QObject>
#include <QProcessEnvironment>
#include <QQmlEngine>
#include <QSet>

struct Game;

// Who makes the controllers; Input does, as it knows which ones there are
class PadMaker
{
public:
    virtual ~PadMaker() = default;
    // Returns the numbers of the controllers that the game should ignore, "0x054c/0x09cc"; nothing when it couldn't be done
    virtual QStringList beginLayout(const PadLayout &layout) = 0;
    virtual void changeLayout(const PadLayout &layout) = 0;
    virtual void endLayout() = 0;
};

// The controller layout of each game, and the one that's in use.
//
// For games that Pelihalli starts itself: they have to be told to ignore the real controller when they
// start. Steam has Steam Input for its games, and emulators have settings of their own, which go by
// the controller they know.
class Layouts : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool allowed READ allowed NOTIFY changed) // the system lets Pelihalli make controllers
    Q_PROPERTY(QString command READ command CONSTANT)    // what allows it
public:
    explicit Layouts(QObject *parent = nullptr);

    int revision() const { return m_revision; }
    bool allowed() const;
    static QString command();
    static PadMaker *maker;

    Q_INVOKABLE QVariantMap of(const QString &id, int revision = 0) const;
    Q_INVOKABLE void set(const QString &id, const QVariantMap &layout);
    Q_INVOKABLE static QVariantMap preset(const QString &name);
    Q_INVOKABLE static QVariantList keys(); // [{ value, label }]
    Q_INVOKABLE void look() { emit changed(); }

    static bool covers(const Game &game);
    void begin(const Game &game, QProcessEnvironment &env);
    void follow(const QList<Game> &running);

    static QString file();

signals:
    void changed();
    void failed(const QString &text);

private:
    void save() const;
    QHash<QString, PadLayout> m_all;
    QString m_active;
    int m_revision = 0;
};
