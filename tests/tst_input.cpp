#include "../src/input.h"

#include <QKeyEvent>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>

#include <SDL3/SDL.h>

// Records the keys it gets, as the app's window would.
class Window : public QWindow
{
public:
    QList<int> pressed;
    int repeats = 0;
protected:
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->isAutoRepeat()) ++repeats;
        else pressed << e->key();
    }
};

// Drives Input with a controller made up by SDL, so the real event path is used.
class TestInput : public QObject
{
    Q_OBJECT
    SDL_JoystickID m_id = 0;
    SDL_Joystick *m_stick = nullptr;
    void button(int b, bool down) { SDL_SetJoystickVirtualButton(m_stick, b, down); SDL_UpdateJoysticks(); }
    void tap(int b) { button(b, true); QTest::qWait(40); button(b, false); QTest::qWait(40); }

private slots:
    void controller()
    {
        Window w;
        w.resize(100, 100);
        w.show();
        w.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        Input input;
        QCOMPARE(input.device(), QStringLiteral("mouse"));
        QVERIFY(input.padName().isEmpty());

        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "Test Pad";
        m_id = SDL_AttachVirtualJoystick(&desc);
        QVERIFY2(m_id, SDL_GetError());
        m_stick = SDL_OpenJoystick(m_id);
        QTRY_COMPARE(input.padName(), QStringLiteral("Test Pad")); // plugged in while running

        tap(SDL_GAMEPAD_BUTTON_SOUTH);
        QCOMPARE(w.pressed, QList<int>{ Qt::Key_Return });
        QCOMPARE(input.device(), QStringLiteral("gamepad"));
        w.pressed.clear();
        for (int b : { SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_START,
                       SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_DPAD_LEFT })
            tap(b);
        QCOMPARE(w.pressed, QList<int>({ Qt::Key_Escape, Qt::Key_F13, Qt::Key_F14, Qt::Key_Menu, Qt::Key_F15, Qt::Key_F16, Qt::Key_F17, Qt::Key_Left }));

        // The stick repeats while held, and stops when let go
        w.pressed.clear();
        w.repeats = 0;
        SDL_SetJoystickVirtualAxis(m_stick, SDL_GAMEPAD_AXIS_LEFTY, 32000);
        QTRY_COMPARE(w.pressed, QList<int>{ Qt::Key_Down });
        QTRY_VERIFY(w.repeats >= 3);
        SDL_SetJoystickVirtualAxis(m_stick, SDL_GAMEPAD_AXIS_LEFTY, 0);
        QTest::qWait(60);
        const int before = w.repeats;
        QTest::qWait(300);
        QCOMPARE(w.repeats, before);

        // A key press or a moved pointer takes over
        QTest::keyClick(&w, Qt::Key_A);
        QCOMPARE(input.device(), QStringLiteral("keyboard"));

        SDL_CloseJoystick(m_stick);
        SDL_DetachVirtualJoystick(m_id);
        QTRY_VERIFY(input.padName().isEmpty());
    }

    // A pad whose buttons are in the wrong places is set up by pressing them.
    void setsUpController()
    {
        QTemporaryDir config;
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        Window w;
        w.resize(100, 100);
        w.show();
        w.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        SDL_JoystickID id = 0;
        {
            Input input;
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.name = "Odd Pad";
            id = SDL_AttachVirtualJoystick(&desc);
            m_stick = SDL_OpenJoystick(id);
            QTRY_COMPARE(input.padName(), QStringLiteral("Odd Pad"));

            input.startSetup();
            QCOMPARE(input.setup(), QStringLiteral("pick"));
            tap(5);
            QTRY_COMPARE(input.setup(), QStringLiteral("ask"));
            QCOMPARE(input.setupKey(), QStringLiteral("a"));
            tap(SDL_GAMEPAD_BUTTON_WEST); // the square button becomes A
            tap(SDL_GAMEPAD_BUTTON_EAST);
            tap(SDL_GAMEPAD_BUTTON_SOUTH);
            QCOMPARE(input.setupKey(), QStringLiteral("y"));
            input.setupBack();
            QCOMPARE(input.setupKey(), QStringLiteral("x"));
            tap(SDL_GAMEPAD_BUTTON_SOUTH);
            for (int b : { 3, 11, 12, 13, 14, 9, 10 })
                tap(b);
            QCOMPARE(input.setupKey(), QStringLiteral("lefttrigger"));
            while (input.setup() == QStringLiteral("ask")) { // hold to skip the rest
                const int step = input.setupStep();
                button(5, true);
                QTRY_VERIFY(input.setupStep() != step || input.setup() != QStringLiteral("ask"));
                button(5, false);
                QTest::qWait(30);
            }
            QCOMPARE(input.setup(), QStringLiteral("try"));
            QVERIFY(w.pressed.isEmpty()); // none of that worked the menus

            tap(SDL_GAMEPAD_BUTTON_WEST);
            QCOMPARE(w.pressed, QList<int>{ Qt::Key_Return });
            input.keepSetup();
            QCOMPARE(input.customPads().size(), 1);
        }
        w.pressed.clear();
        {
            Input input; // remembered; SDL was shut down in between, so the pad is new
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.name = "Odd Pad";
            id = SDL_AttachVirtualJoystick(&desc);
            m_stick = SDL_OpenJoystick(id);
            QTRY_COMPARE(input.padName(), QStringLiteral("Odd Pad"));
            tap(SDL_GAMEPAD_BUTTON_WEST);
            QCOMPARE(w.pressed, QList<int>{ Qt::Key_Return });

            input.startSetup();
            tap(5);
            QTRY_COMPARE(input.setup(), QStringLiteral("ask"));
            tap(SDL_GAMEPAD_BUTTON_EAST);
            input.cancelSetup(); // keeps what was there
            w.pressed.clear();
            tap(SDL_GAMEPAD_BUTTON_WEST);
            QCOMPARE(w.pressed, QList<int>{ Qt::Key_Return });

            input.forgetPad(input.customPads().first().toMap()[QStringLiteral("guid")].toString());
            QVERIFY(input.customPads().isEmpty());
            QTest::qWait(50);
            w.pressed.clear();
            tap(SDL_GAMEPAD_BUTTON_WEST);
            QCOMPARE(w.pressed, QList<int>{ Qt::Key_F13 }); // back to normal
            SDL_CloseJoystick(m_stick);
            SDL_DetachVirtualJoystick(id);
        }
    }

    // While a game has the focus, its button presses must not work the library.
    void ignoredWithoutFocus()
    {
        Window w;
        Input input;
        input.press(Qt::Key_Return);
        QVERIFY(w.pressed.isEmpty());
        QCOMPARE(input.device(), QStringLiteral("mouse"));
    }
};

QTEST_MAIN(TestInput)
#include "tst_input.moc"
