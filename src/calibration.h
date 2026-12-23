#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// Works out a controller's layout from what its buttons send, one asked-for button at a
// time, and writes it as an SDL mapping. Holds no SDL objects, so it can be tested alone.
//
// A button counts when it's let go, because some triggers send two signals: a plain button
// and how far they're pressed. Holding anything for `holdMs` skips the step instead.
class Calibration
{
public:
    struct Step { const char *key; bool stick; };
    static const QList<Step> &steps();
    static constexpr int holdMs = 1000;
    // An axis still "held" this long after a skip rests somewhere else than it seemed to.
    static constexpr int stuckMs = 4000;

    // `rest` is where each axis sits when nothing is touched.
    void begin(const QList<int> &rest);

    void button(int index, bool down, qint64 now);
    void axis(int index, int value, qint64 now);
    void hat(int index, int value, qint64 now);
    void tick(qint64 now); // while something is held
    void back();           // redo the previous step

    int step() const { return m_step; }
    bool done() const { return m_step >= steps().size(); }
    double holding(qint64 now) const; // 0–1 towards skipping
    QString assigned(const QString &key) const { return m_map.value(key); }
    // Why the last press wasn't taken: "", "stick" (a stick was asked for), "used:<key>" or
    // "needed" (can't be skipped)
    QString note() const { return m_note; }

    // The controllers set up so far, one mapping each, in ~/.config/pelihalli/controllers.txt
    // (the same format as SDL's gamecontrollerdb.txt).
    static QStringList saved();
    // Replaces the mapping with this GUID; an empty mapping removes it.
    static bool save(const QString &guid, const QString &mapping);

    // "<guid>,<name>,a:b0,…,platform:Linux,"
    QString mapping(const QString &guid, const QString &name) const;

private:
    void press(const QString &source, qint64 now);
    void letGo(const QString &source);
    void finish();
    QString axisSource(int index, bool positive, bool stick) const;

    QList<int> m_rest;
    QHash<int, int> m_values;     // where each axis is now
    QHash<int, int> m_axes;       // direction each axis is pushed: -1, 1
    QHash<int, int> m_hats;
    QList<QString> m_active, m_seen; // held now, and since the press began
    qint64 m_since = 0;
    bool m_skipped = false;
    int m_step = 0;
    QHash<QString, QString> m_map;
    QString m_note;
};
