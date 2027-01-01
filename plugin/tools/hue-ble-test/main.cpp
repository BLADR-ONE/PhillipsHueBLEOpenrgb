/*---------------------------------------------------------*\
| main.cpp                                                  |
|                                                           |
|   Standalone console harness for HueBLEDevice, so the     |
|   BlueZ path can be exercised without OpenRGB.            |
|                                                           |
|   PRIVACY: a BlueZ object path embeds the bulb's          |
|   Bluetooth address. Bulbs are selected and reported by   |
|   list index and name only; HueBulbInfo::path is never    |
|   printed, nor is anything derived from it.               |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "HueBLEDevice.h"

#include <QCoreApplication>
#include <atomic>
#include <csignal>
#include <QElapsedTimer>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QThread>

namespace
{
    std::atomic<bool> stop{false};
    static_assert(std::atomic<bool>::is_always_lock_free, "SIGINT requires a lock-free atomic");
    void onSigint(int) { stop.store(true); }
    QTextStream& out()
    {
        static QTextStream s(stdout);
        return s;
    }

    QTextStream& err()
    {
        static QTextStream s(stderr);
        return s;
    }

    int usage()
    {
        err() << "Usage: hue-ble-test <command>\n"
              << "  list                                 list paired Hue bulbs\n"
              << "  set <index> <x> <y> <brightness>     set CIE x,y (0..1) and brightness (1..254)\n"
              << "  power <index> <on|off>               switch a bulb on or off\n"
              << "  bench <index> <count>                time <count> writes on one connection\n"
              << "  temp <index> <mireds> <brightness>   set white mode, mireds 153(cool)..500(warm)\n"
              << "  altxy <index> <x1> <y1> <x2> <y2> <bri> <n> <ms>      alternate two xy colours on one connection\n"
              << "  altct <index> <mireds> <x> <y> <bri> <n> <ms>         alternate colour temperature against an xy colour\n"
              << "\n"
              << "With no arguments, 'list' is run. Bulbs are identified by index only.\n";
        err().flush();
        return 2;
    }

    int commandList()
    {
        QList<HueBulbInfo> bulbs;
        if (!HueBLEDevice::discoverPairedBulbs(&bulbs, stop))
        {
            err() << "Could not ask BlueZ for bulbs.\n";
            err().flush();
            return 1;
        }
        if (bulbs.isEmpty())
        {
            out() << "No paired Hue bulbs found.\n";
            out().flush();
            return 1;
        }

        for (int i = 0; i < bulbs.size(); i++)
        {
            out() << "[" << i << "] " << bulbs.at(i).name << "\n";
        }
        out().flush();
        return 0;
    }

    // Resolves an index argument against the discovered bulbs. Returns false
    // and prints a safe (index-only) error if the argument is unusable.
    bool resolveBulb(const QString& indexArg, HueBulbInfo* bulb)
    {
        bool ok = false;
        int index = indexArg.toInt(&ok);
        if (!ok)
        {
            err() << "Invalid index: " << indexArg << "\n";
            err().flush();
            return false;
        }

        QList<HueBulbInfo> bulbs;
        if (!HueBLEDevice::discoverPairedBulbs(&bulbs, stop))
        {
            err() << "Could not ask BlueZ for bulbs.\n";
            err().flush();
            return false;
        }
        if (index < 0 || index >= bulbs.size())
        {
            err() << "Index " << index << " out of range (" << bulbs.size() << " bulb(s) found)\n";
            err().flush();
            return false;
        }

        *bulb = bulbs.at(index);
        return true;
    }

    int finish(bool succeeded)
    {
        if (succeeded)
        {
            out() << "OK\n";
            out().flush();
            return 0;
        }
        err() << "FAILED\n";
        err().flush();
        return 1;
    }

    int commandSet(const QStringList& args)
    {
        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        bool ok = false;
        double x = args.at(3).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid x: " << args.at(3) << "\n";
            err().flush();
            return 1;
        }
        double y = args.at(4).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid y: " << args.at(4) << "\n";
            err().flush();
            return 1;
        }
        int brightness = args.at(5).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid brightness: " << args.at(5) << "\n";
            err().flush();
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }

        bool applied = device.setColour(x, y, brightness, 0, stop, true);
        device.disconnectFromBulb();

        return finish(applied);
    }

    int commandPower(const QStringList& args)
    {
        QString state = args.at(3);
        if (state != "on" && state != "off")
        {
            err() << "Invalid power state: " << state << "\n";
            err().flush();
            return 1;
        }

        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }

        bool applied = device.setPower(state == "on", stop, true);
        device.disconnectFromBulb();

        return finish(applied);
    }

    int commandBench(const QStringList& args)
    {
        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        bool ok = false;
        int count = args.at(3).toInt(&ok);
        if (!ok || count < 1 || count > 50)
        {
            err() << "Invalid count: " << args.at(3) << " (expected 1..50)\n";
            err().flush();
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        QElapsedTimer connectTimer;
        connectTimer.start();
        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }
        out() << "connect: " << connectTimer.elapsed() << " ms\n";
        out().flush();

        int failures = 0;
        for (int i = 0; i < count && !stop.load(); i++)
        {
            // Sweep x across the gamut so each write is a distinct colour and
            // the bulb is visibly doing work rather than repeating one value.
            double x = 0.20 + (0.40 * i) / (count > 1 ? count - 1 : 1);

            QElapsedTimer writeTimer;
            writeTimer.start();
            bool applied = device.setColour(x, 0.33, 128, 0, stop, true);
            qint64 elapsed = writeTimer.elapsed();

            out() << "write " << i << ": " << elapsed << " ms" << (applied ? "" : "  FAILED") << "\n";
            out().flush();

            if (!applied)
            {
                failures++;
            }
        }

        device.disconnectFromBulb();
        return finish(failures == 0 && !stop.load());
    }

    int commandTemp(const QStringList& args)
    {
        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        bool ok = false;
        int mireds = args.at(3).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid mireds: " << args.at(3) << "\n";
            err().flush();
            return 1;
        }
        int brightness = args.at(4).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid brightness: " << args.at(4) << "\n";
            err().flush();
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }

        bool applied = device.setTemperature(mireds, brightness, 0, stop);
        device.disconnectFromBulb();

        return finish(applied);
    }

    int commandAltXY(const QStringList& args)
    {
        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        bool ok = false;
        double x1 = args.at(3).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid x1: " << args.at(3) << "\n";
            err().flush();
            return 1;
        }
        double y1 = args.at(4).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid y1: " << args.at(4) << "\n";
            err().flush();
            return 1;
        }
        double x2 = args.at(5).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid x2: " << args.at(5) << "\n";
            err().flush();
            return 1;
        }
        double y2 = args.at(6).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid y2: " << args.at(6) << "\n";
            err().flush();
            return 1;
        }
        int brightness = args.at(7).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid brightness: " << args.at(7) << "\n";
            err().flush();
            return 1;
        }
        int count = args.at(8).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid count: " << args.at(8) << "\n";
            err().flush();
            return 1;
        }
        if (count < 1 || count > 200)
        {
            err() << "Invalid count: " << args.at(8) << " (expected 1..200)\n";
            err().flush();
            return 1;
        }
        int delay = args.at(9).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid delay: " << args.at(9) << "\n";
            err().flush();
            return 1;
        }
        if (delay < 50 || delay > 5000)
        {
            err() << "Invalid delay: " << args.at(9) << " (expected 50..5000)\n";
            err().flush();
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }

        int failures = 0;
        for (int i = 0; i < count && !stop.load(); i++)
        {
            QElapsedTimer writeTimer;
            writeTimer.start();
            bool applied = (i % 2 == 0) ? device.setColour(x1, y1, brightness, 0, stop, true)
                                        : device.setColour(x2, y2, brightness, 0, stop, true);
            qint64 elapsed = writeTimer.elapsed();

            out() << "alt " << i << ": " << (i % 2 == 0 ? "A" : "B") << " " << elapsed << " ms" << (applied ? "" : "  FAILED") << "\n";
            out().flush();

            if (!applied)
            {
                failures++;
            }

            for (int waited = 0; waited < delay && !stop.load(); waited += 100)
                QThread::msleep(static_cast<unsigned long>(qMin(100, delay - waited)));
        }

        device.disconnectFromBulb();
        return finish(failures == 0 && !stop.load());
    }

    int commandAltCT(const QStringList& args)
    {
        HueBulbInfo info;
        if (!resolveBulb(args.at(2), &info))
        {
            return 1;
        }

        bool ok = false;
        int mireds = args.at(3).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid mireds: " << args.at(3) << "\n";
            err().flush();
            return 1;
        }
        double x = args.at(4).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid x: " << args.at(4) << "\n";
            err().flush();
            return 1;
        }
        double y = args.at(5).toDouble(&ok);
        if (!ok)
        {
            err() << "Invalid y: " << args.at(5) << "\n";
            err().flush();
            return 1;
        }
        int brightness = args.at(6).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid brightness: " << args.at(6) << "\n";
            err().flush();
            return 1;
        }
        int count = args.at(7).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid count: " << args.at(7) << "\n";
            err().flush();
            return 1;
        }
        if (count < 1 || count > 200)
        {
            err() << "Invalid count: " << args.at(7) << " (expected 1..200)\n";
            err().flush();
            return 1;
        }
        int delay = args.at(8).toInt(&ok);
        if (!ok)
        {
            err() << "Invalid delay: " << args.at(8) << "\n";
            err().flush();
            return 1;
        }
        if (delay < 50 || delay > 5000)
        {
            err() << "Invalid delay: " << args.at(8) << " (expected 50..5000)\n";
            err().flush();
            return 1;
        }

        HueBLEDevice device(info);
        QObject::connect(&device, &HueBLEDevice::errorOccurred,
                         [](const QString& message)
                         {
                             err() << message << "\n";
                             err().flush();
                         });

        if (!device.connectToBulb(stop))
        {
            return finish(false);
        }

        int failures = 0;
        for (int i = 0; i < count && !stop.load(); i++)
        {
            QElapsedTimer writeTimer;
            writeTimer.start();
            bool applied = (i % 2 == 0) ? device.setTemperature(mireds, brightness, 0, stop)
                                        : device.setColour(x, y, brightness, 0, stop, true);
            qint64 elapsed = writeTimer.elapsed();

            out() << "alt " << i << ": " << (i % 2 == 0 ? "CT" : "XY") << " " << elapsed << " ms" << (applied ? "" : "  FAILED") << "\n";
            out().flush();

            if (!applied)
            {
                failures++;
            }

            for (int waited = 0; waited < delay && !stop.load(); waited += 100)
                QThread::msleep(static_cast<unsigned long>(qMin(100, delay - waited)));
        }

        device.disconnectFromBulb();
        return finish(failures == 0 && !stop.load());
    }
}

int main(int argc, char* argv[])
{
    std::signal(SIGINT, onSigint);
    QCoreApplication app(argc, argv);
    QStringList args = QCoreApplication::arguments();

    if (args.size() < 2)
    {
        return commandList();
    }

    QString command = args.at(1);

    if (command == "list" && args.size() == 2)
    {
        return commandList();
    }
    if (command == "set" && args.size() == 6)
    {
        return commandSet(args);
    }
    if (command == "power" && args.size() == 4)
    {
        return commandPower(args);
    }
    if (command == "bench" && args.size() == 4)
    {
        return commandBench(args);
    }
    if (command == "temp"  && args.size() == 5)  { return commandTemp(args); }
    if (command == "altxy" && args.size() == 10) { return commandAltXY(args); }
    if (command == "altct" && args.size() == 9)  { return commandAltCT(args); }

    return usage();
}
