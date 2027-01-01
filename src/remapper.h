#pragma once

#include "padlayout.h"

#include <QHash>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

#include <map>

struct input_event;

// Stands between the controllers and a game: takes a controller for itself, and makes another one that does
// what the layout says, with a keyboard and mouse when it needs them. In a thread of its own, as a
// game shouldn't wait for what the window is busy with.
//
// The game's controller stays when the real one is gone for a moment, such as a wireless one that fell asleep.
class Remapper : public QThread
{
    Q_OBJECT
public:
    // What one of the device's signals is on a controller. SDL knows that, with the layouts made by hand.
    struct Bind
    {
        int type = 0, code = 0;            // the kernel's: a key, or an axis or hat
        float from = 0, to = 1;            // counts between these, of -1–1; a key from 0 to 1
        int button = -1, axis = -1;        // what it is
        float outFrom = 0, outTo = 1;      // for an axis
    };
    struct Source
    {
        QString path;
        QList<Bind> binds;
        QHash<int, std::pair<int, int>> ranges; // of its axes
        int vendor = 0, product = 0;
    };

    explicit Remapper(QObject *parent = nullptr);
    ~Remapper() override;

    static bool available(); // /dev/uinput may be used
    static constexpr const char *name = "Xbox 360 Controller (Pelihalli)";

    bool begin(const PadLayout &layout, const QList<Source> &sources);
    void change(const PadLayout &layout);
    void setSources(const QList<Source> &sources); // one was connected or went away
    // Lets go of the controllers, so that the overlay or Pelihalli's own window can use them. Done when it returns.
    void pause(bool on);
    void end();
    bool isOn() const { return isRunning(); }

    // For the tests: one step back from the devices
    virtual int openSource(const QString &path);
    virtual int makePad(int vendor, int product); // like an Xbox controller, but not the same one as the real one
    virtual int makeKeys();
    virtual bool take(int fd, bool on);

signals:
    // View, Menu and the capture button also mean something to Pelihalli
    void special(int button, bool down);

protected:
    void run() override;

private:
    struct Pad
    {
        Source source;
        int in = -1, out = -1;
        bool taken = false;
        QHash<int, int> values;       // by type << 16 | code
        PadState state;
        PadLayout::Out last;
        bool wait = false;            // until everything is let go
        qint64 since = 0;
        std::map<int, std::pair<QByteArray, int>> effects; // the game's vibrations, and the real controller's numbers for them
        int wheel = 0;
        qint64 wheelAt = 0;
        float restX = 0, restY = 0;
    };
    void wake();
    bool settle();                    // what was asked for from outside
    void attach(const QList<Source> &sources);
    void detach(Pad &pad);
    void read(Pad &pad);
    void feel(Pad &pad);              // vibrations
    PadState stateOf(const Pad &pad) const;
    void give(Pad &pad, const PadLayout::Out &out);
    void giveKeys();
    void move(Pad &pad, qint64 now, double seconds);

    mutable QMutex m_lock;
    QWaitCondition m_settled;
    PadLayout m_askedLayout;
    QList<Source> m_askedSources;
    bool m_askedPause = false, m_askedEnd = false, m_dirty = false;
    int m_bell = -1;

    PadLayout m_layout;
    std::vector<Pad> m_pads;
    int m_keys = -1;
    QSet<int> m_down; // keys held for the game
    bool m_paused = false;
};
