/*---------------------------------------------------------*\
| HueBLEDevice.cpp                                          |
|                                                           |
|   BlueZ D-Bus client for Philips Hue BLE bulbs            |
|   (deliberately contains no OpenRGB types)                |
|                                                           |
|   PRIVACY: m_devicePath embeds the bulb's Bluetooth       |
|   address and must never reach a log, signal or other     |
|   output. Bulbs are identified by redactedId() only.      |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "HueBLEDevice.h"

#include <cmath>

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
#include <QTimer>
#include <QThread>
#include <chrono>
#include <QDBusMessage>
#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QVariantMap>

namespace
{
    const char* HUE_IDENTIFIER = "0000fe0f-0000-1000-8000-00805f9b34fb";
    const char* EFFECTS_UUID = "932c32bd-0007-47a2-835a-a8d455b859dd";
    // TRANSITION_TIME command ID + length, then the time in units of 0.1 s (LE).
    // Without it the bulb fades between states by itself.
    QByteArray transitionTime(int fade_ds)
    {
        const int fade = qBound(0, fade_ds, 65535);
        QByteArray frame = QByteArray::fromHex("0502");
        frame.append(static_cast<char>(fade & 0xff));
        frame.append(static_cast<char>((fade >> 8) & 0xff));
        return frame;
    }
    const char* PROPS_IFACE = "org.freedesktop.DBus.Properties";
    const char* MANAGER_IFACE = "org.freedesktop.DBus.ObjectManager";

    bool busAvailable()
    {
        return QDBusConnection::systemBus().isConnected();
    }

    // Returns the D-Bus error name, or an empty string if not an error message.
    QString errorMessageName(const QDBusMessage& reply)
    {
        if (reply.type() == QDBusMessage::ErrorMessage)
        {
            return reply.errorName();
        }
        return QString();
    }

}

QDBusMessage HueBLEDevice::call(const QDBusMessage& msg, int limit_ms, const std::atomic<bool>& stop)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(limit_ms);
    if (stop.load() || limit_ms <= 0)
        return msg.createErrorReply("org.freedesktop.DBus.Error.NoReply", "");
    QDBusPendingCallWatcher watcher(QDBusConnection::systemBus().asyncCall(msg, limit_ms));
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(100);
    QObject::connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        if (stop.load() || std::chrono::steady_clock::now() >= deadline) loop.quit();
    });
    timer.start();
    if (!watcher.isFinished() && !stop.load()) loop.exec();
    if (stop.load() || std::chrono::steady_clock::now() >= deadline || !watcher.isFinished())
        return msg.createErrorReply("org.freedesktop.DBus.Error.NoReply", "");
    return watcher.reply();
}

bool HueBLEDevice::wait(int ms, const std::atomic<bool>& stop)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!stop.load() && std::chrono::steady_clock::now() < deadline)
    {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remaining > 0) QThread::msleep(static_cast<unsigned long>(qMin<qint64>(100, remaining)));
    }
    return !stop.load();
}

QVariant HueBLEDevice::getProperty(const QString& path, const QString& interfaceName, const QString& propertyName, const std::atomic<bool>& stop, int limit_ms)
{
    QDBusMessage msg = QDBusMessage::createMethodCall("org.bluez", path, PROPS_IFACE, "Get");
    msg << interfaceName << propertyName;
    QDBusMessage reply = call(msg, limit_ms, stop);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) return QVariant();
    return qvariant_cast<QDBusVariant>(reply.arguments().at(0)).variant();
}

bool HueBLEDevice::fetchManagedObjects(QMap<QDBusObjectPath, QMap<QString, QVariantMap>>* objects, const std::atomic<bool>& stop, int limit_ms)
{
    qDBusRegisterMetaType<QMap<QDBusObjectPath, QMap<QString, QVariantMap>>>();
    QDBusMessage msg = QDBusMessage::createMethodCall("org.bluez", "/", MANAGER_IFACE, "GetManagedObjects");
    QDBusMessage reply = call(msg, limit_ms, stop);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) return false;
    QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
    arg >> *objects;
    return !stop.load();
}

HueBLEDevice::HueBLEDevice(const HueBulbInfo& bulb, QObject* parent)
    : QObject(parent), m_devicePath(bulb.path.value()), m_name(bulb.name), m_redactedId(redactedId(bulb.path))
{
}

HueBLEDevice::~HueBLEDevice()
{
    if (m_shouldDisconnect) disconnectFromBulb();
}

bool HueBLEDevice::discoverPairedBulbs(QList<HueBulbInfo>* bulbs, const std::atomic<bool>& stop, int limit_ms)
{
    if (!bulbs) return false;
    bulbs->clear();
    if (!busAvailable() || stop.load()) return false;
    QMap<QDBusObjectPath, QMap<QString, QVariantMap>> objects;
    if (!fetchManagedObjects(&objects, stop, limit_ms)) return false;

    for (QMap<QDBusObjectPath, QMap<QString, QVariantMap>>::const_iterator it = objects.constBegin();
         it != objects.constEnd(); ++it)
    {
        const QMap<QString, QVariantMap>& interfaces = it.value();
        if (!interfaces.contains("org.bluez.Device1"))
        {
            continue;
        }
        QVariantMap deviceProps = interfaces.value("org.bluez.Device1");

        if (!deviceProps.value("Paired").toBool())
        {
            continue;
        }

        bool isHue = false;
        QStringList uuids = deviceProps.value("UUIDs").toStringList();
        for (QStringList::const_iterator u = uuids.constBegin(); u != uuids.constEnd(); ++u)
        {
            if (u->compare(HUE_IDENTIFIER, Qt::CaseInsensitive) == 0)
            {
                isHue = true;
                break;
            }
        }
        if (!isHue)
        {
            continue;
        }

        HueBulbInfo bulb;
        bulb.path = DevicePath(it.key().path());
        bulb.name = deviceProps.value("Name").toString();
        bulbs->append(bulb);
    }

    if (stop.load()) { bulbs->clear(); return false; }
    return true;
}

QString HueBLEDevice::name() const
{
    return m_name;
}

QString HueBLEDevice::redactedId() const
{
    return m_redactedId;
}

QString HueBLEDevice::redactedId(const DevicePath& path)
{
    return "bulb-" + QString(QCryptographicHash::hash(path.value().toUtf8(), QCryptographicHash::Sha256).toHex().left(4));
}

bool HueBLEDevice::isConnected(const std::atomic<bool>& stop)
{
    if (!busAvailable() || stop.load()) { m_characteristicPath.clear(); return false; }
    const QVariant value = getProperty(m_devicePath, "org.bluez.Device1", "Connected", stop);
    const bool connected = !stop.load() && value.isValid() && value.toBool();
    if (!connected) m_characteristicPath.clear();
    return connected;
}

bool HueBLEDevice::connectToBulb(const std::atomic<bool>& stop)
{
    if (!busAvailable() || stop.load()) return false;
    QVariant connected = getProperty(m_devicePath, "org.bluez.Device1", "Connected", stop);
    if (!connected.isValid() || stop.load()) { m_characteristicPath.clear(); return false; }
    if (!connected.toBool())
    {
        m_characteristicPath.clear();
        QDBusMessage msg = QDBusMessage::createMethodCall("org.bluez", m_devicePath, "org.bluez.Device1", "Connect");
        // Set before the answer: after a stop, Connect can still succeed in BlueZ
        m_shouldDisconnect = true;
        QDBusMessage reply = call(msg, 15000, stop);
        const QString errorName = errorMessageName(reply);
        if (!errorName.isEmpty() || stop.load())
        {
            if (!errorName.isEmpty()) emit errorOccurred(QString("%1: Connect failed: %2").arg(redactedId(), errorName));
            return false;
        }
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!stop.load())
    {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) break;
        const QVariant resolved = getProperty(m_devicePath, "org.bluez.Device1", "ServicesResolved", stop, static_cast<int>(qMin<qint64>(2000, remaining)));
        if (stop.load()) return false;
        if (resolved.isValid() && resolved.toBool()) { m_shouldDisconnect = true; return true; }
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0 || !wait(static_cast<int>(qMin<qint64>(100, left)), stop)) break;
    }
    return false;
}

void HueBLEDevice::disconnectFromBulb()
{
    m_characteristicPath.clear();
    QDBusMessage msg = QDBusMessage::createMethodCall("org.bluez", m_devicePath, "org.bluez.Device1", "Disconnect");
    QDBusConnection::systemBus().send(msg);
    m_shouldDisconnect = false;
}

bool HueBLEDevice::setColour(double x, double y, int brightness, int fade_ds, const std::atomic<bool>& stop, bool confirm)
{
    // NaN compares false against every operand, so the clamps below cannot
    // reject it; it has to be rejected before them.
    if (std::isnan(x))
    {
        x = 0.0;
    }
    if (std::isnan(y))
    {
        y = 0.0;
    }
    if (x < 0.0)
    {
        x = 0.0;
    }
    if (x > 1.0)
    {
        x = 1.0;
    }
    if (y < 0.0)
    {
        y = 0.0;
    }
    if (y > 1.0)
    {
        y = 1.0;
    }
    int b = qBound(1, brightness, 254);

    quint16 x16 = static_cast<quint16>(int(x * 0xFFFF));
    quint16 y16 = static_cast<quint16>(int(y * 0xFFFF));

    QByteArray frame;
    frame.reserve(16);
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(b));                            // brightness [1,254]
    // Colour and temperature commands must never share a frame.
    frame.append(QByteArray::fromHex("0404"));                     // COLOURXY command ID + length
    frame.append(static_cast<char>(x16 & 0xFF));                   // x low byte (LE)
    frame.append(static_cast<char>((x16 >> 8) & 0xFF));            // x high byte
    frame.append(static_cast<char>(y16 & 0xFF));                   // y low byte (LE)
    frame.append(static_cast<char>((y16 >> 8) & 0xFF));            // y high byte
    frame.append(transitionTime(fade_ds));

    return writeCharacteristic(EFFECTS_UUID, frame, stop, confirm);
}

// Colour temperature is a DIFFERENT mode from xy colour, not a colour value:
// the bulb reports 0xFFFF in the temperature field while in colour mode, and
// 0xFFFF,0xFFFF in the xy field while in white mode. Writing this frame moves
// the bulb into white mode. Command id 0x03 (length 2) replaces the 0x04
// (length 4) xy triple.
bool HueBLEDevice::setTemperature(int mireds, int brightness, int fade_ds, const std::atomic<bool>& stop)
{
    int t = qBound(153, mireds, 500);
    int b = qBound(1, brightness, 254);

    quint16 t16 = static_cast<quint16>(t);

    QByteArray frame;
    frame.reserve(14);
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(b));                            // brightness [1,254]
    frame.append(QByteArray::fromHex("0302"));                     // TEMPERATURE command ID + length
    frame.append(static_cast<char>(t16 & 0xFF));                   // mireds low byte (LE)
    frame.append(static_cast<char>((t16 >> 8) & 0xFF));            // mireds high byte

    frame.append(transitionTime(fade_ds));
    return writeCharacteristic(EFFECTS_UUID, frame, stop);
}

// The effects characteristic dispatches on payload length: this 18-byte frame
// (the 12-byte colour part plus an effect pair) is what selects
// "colour + effect" rather than the 12-byte plain-colour frame.
bool HueBLEDevice::setEffect(int effectId, int speed, double x, double y, int brightness, const std::atomic<bool>& stop)
{
    int e = qBound(1, effectId, 254);
    int sp = qBound(1, speed, 254);
    int b = qBound(1, brightness, 254);

    quint16 x16 = static_cast<quint16>(int(x * 0xFFFF));
    quint16 y16 = static_cast<quint16>(int(y * 0xFFFF));

    QByteArray frame;
    frame.reserve(18);
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(b));                            // brightness [1,254]
    frame.append(QByteArray::fromHex("0404"));                     // COLOURXY command ID + length
    frame.append(static_cast<char>(x16 & 0xFF));                   // x low byte (LE)
    frame.append(static_cast<char>((x16 >> 8) & 0xFF));            // x high byte
    frame.append(static_cast<char>(y16 & 0xFF));                   // y low byte (LE)
    frame.append(static_cast<char>((y16 >> 8) & 0xFF));            // y high byte
    frame.append(QByteArray::fromHex("0601"));                     // EFFECT command ID + length
    frame.append(static_cast<char>(e));                            // effect [1,254]
    frame.append(QByteArray::fromHex("0801"));                     // EFFECT_SPEED command ID + length
    frame.append(static_cast<char>(sp));                           // effect speed [1,254]

    return writeCharacteristic(EFFECTS_UUID, frame, stop);
}

bool HueBLEDevice::setWhiteEffect(int effectId, int speed, int mireds, int brightness, const std::atomic<bool>& stop)
{
    const int t = qBound(153, mireds, 500);

    QByteArray frame;
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(qBound(1, brightness, 254)));
    frame.append(QByteArray::fromHex("0302"));                     // TEMPERATURE command ID + length
    frame.append(static_cast<char>(t & 0xFF));                     // mireds low byte (LE)
    frame.append(static_cast<char>((t >> 8) & 0xFF));              // mireds high byte
    frame.append(QByteArray::fromHex("0601"));                     // EFFECT command ID + length
    frame.append(static_cast<char>(qBound(1, effectId, 254)));
    frame.append(QByteArray::fromHex("0801"));                     // EFFECT_SPEED command ID + length
    frame.append(static_cast<char>(qBound(1, speed, 254)));

    return writeCharacteristic(EFFECTS_UUID, frame, stop);
}

bool HueBLEDevice::setPower(bool on, const std::atomic<bool>& stop, bool confirm)
{
    QByteArray frame = QByteArray::fromHex("0101");               // ONOFF command ID + length
    frame.append(static_cast<char>(on ? 0x01 : 0x00));
    frame.append(transitionTime(0));

    return writeCharacteristic(EFFECTS_UUID, frame, stop, confirm);
}

bool HueBLEDevice::writeCharacteristic(const QString& uuid, const QByteArray& frame, const std::atomic<bool>& stop, bool confirm)
{
    if (!connectToBulb(stop)) { m_characteristicPath.clear(); return false; }

    if (m_characteristicPath.isEmpty())
    {
        QMap<QDBusObjectPath, QMap<QString, QVariantMap>> objects;
        if (!fetchManagedObjects(&objects, stop))
        {
            emit errorOccurred(QString("%1: GetManagedObjects failed").arg(redactedId()));
            return false;
        }

        QString charPath;
        QString wanted = uuid.toLower();
        for (QMap<QDBusObjectPath, QMap<QString, QVariantMap>>::const_iterator it = objects.constBegin();
             it != objects.constEnd(); ++it)
        {
            if (!it.key().path().startsWith(m_devicePath + "/"))
            {
                continue;
            }
            const QMap<QString, QVariantMap>& interfaces = it.value();
            if (!interfaces.contains("org.bluez.GattCharacteristic1"))
            {
                continue;
            }
            QVariantMap charProps = interfaces.value("org.bluez.GattCharacteristic1");
            if (charProps.value("UUID").toString().toLower() == wanted)
            {
                charPath = it.key().path();
                break;
            }
        }

        if (charPath.isEmpty())
        {
            emit errorOccurred(QString("%1: characteristic %2 not found").arg(redactedId(), uuid));
            return false;
        }
        m_characteristicPath = charPath;
    }

    QVariantMap options;
    options["type"] = QString(confirm ? "request" : "command");
    if (stop.load()) return false;
    QDBusMessage msg = QDBusMessage::createMethodCall("org.bluez", m_characteristicPath, "org.bluez.GattCharacteristic1", "WriteValue");
    msg << QVariant::fromValue(frame) << options;
    QDBusMessage reply = call(msg, 5000, stop);
    QString errorName = errorMessageName(reply);
    if (!errorName.isEmpty())
    {
        m_characteristicPath.clear();
        emit errorOccurred(QString("%1: WriteValue failed: %2").arg(redactedId(), errorName));
        return false;
    }

    if (stop.load()) return false;
    m_shouldDisconnect = true;
    return true;
}
