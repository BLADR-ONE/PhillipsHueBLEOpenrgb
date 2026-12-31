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
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QVariantMap>

namespace
{
    const char* HUE_IDENTIFIER = "0000fe0f-0000-1000-8000-00805f9b34fb";
    const char* EFFECTS_UUID = "932c32bd-0007-47a2-835a-a8d455b859dd";
    const char* POWER_UUID   = "932c32bd-0002-47a2-835a-a8d455b859dd";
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

    // Reads one property through org.freedesktop.DBus.Properties.Get.
    // That call returns a D-Bus variant wrapping the value, so the inner
    // variant must be unwrapped; reading the outer one yields a default-
    // constructed value for every property. Returns an invalid QVariant
    // if the call fails.
    QVariant getProperty(const QString& objectPath,
                         const QString& interfaceName,
                         const QString& propertyName)
    {
        QDBusInterface props("org.bluez", objectPath, PROPS_IFACE,
                             QDBusConnection::systemBus());
        QDBusMessage reply = props.call("Get", interfaceName, propertyName);
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty())
        {
            return QVariant();
        }
        return qvariant_cast<QDBusVariant>(reply.arguments().at(0)).variant();
    }

    // Calls GetManagedObjects on "/" of org.bluez; false on any failure.
    bool fetchManagedObjects(QMap<QDBusObjectPath, QMap<QString, QVariantMap>>* objects)
    {
        qDBusRegisterMetaType<QMap<QDBusObjectPath, QMap<QString, QVariantMap>>>();

        QDBusInterface manager("org.bluez", "/", MANAGER_IFACE,
                               QDBusConnection::systemBus());
        QDBusMessage reply = manager.call("GetManagedObjects");
        if (reply.type() == QDBusMessage::ErrorMessage)
        {
            return false;
        }
        if (reply.arguments().isEmpty())
        {
            return false;
        }
        QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
        arg >> *objects;
        return true;
    }
}

HueBLEDevice::HueBLEDevice(const DevicePath& devicePath, QObject* parent)
    : QObject(parent)
    , m_devicePath(devicePath.value())
    , m_redactedId("bulb-"
        + QString(QCryptographicHash::hash(devicePath.value().toUtf8(),
            QCryptographicHash::Sha256).toHex().left(4)))
{
    QVariant nameValue = getProperty(m_devicePath, "org.bluez.Device1", "Name");
    if (nameValue.isValid())
    {
        m_name = nameValue.toString();
    }
}

HueBLEDevice::~HueBLEDevice()
{
}

QList<HueBulbInfo> HueBLEDevice::discoverPairedBulbs()
{
    QList<HueBulbInfo> bulbs;

    if (!busAvailable())
    {
        return bulbs;
    }

    QMap<QDBusObjectPath, QMap<QString, QVariantMap>> objects;
    if (!fetchManagedObjects(&objects))
    {
        return bulbs;
    }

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
        bulbs.append(bulb);
    }

    return bulbs;
}

QString HueBLEDevice::name() const
{
    return m_name;
}

QString HueBLEDevice::redactedId() const
{
    return m_redactedId;
}

bool HueBLEDevice::isConnected() const
{
    if (!busAvailable())
    {
        return false;
    }
    QVariant connectedValue = getProperty(m_devicePath, "org.bluez.Device1", "Connected");
    return connectedValue.isValid() && connectedValue.toBool();
}

bool HueBLEDevice::connectToBulb()
{
    if (!busAvailable())
    {
        emit errorOccurred(QString("%1: system bus not available").arg(redactedId()));
        return false;
    }

    QDBusInterface device("org.bluez", m_devicePath, "org.bluez.Device1",
                          QDBusConnection::systemBus());
    device.setTimeout(30000);

    QDBusMessage reply = device.call("Connect");
    QString errorName = errorMessageName(reply);
    if (!errorName.isEmpty())
    {
        emit errorOccurred(QString("%1: Connect failed: %2").arg(redactedId(), errorName));
        return false;
    }

    QVariant connectedValue = getProperty(m_devicePath, "org.bluez.Device1", "Connected");
    if (connectedValue.isValid() && connectedValue.toBool())
    {
        return true;
    }

    emit errorOccurred(QString("%1: connected state not confirmed").arg(redactedId()));
    return false;
}

void HueBLEDevice::disconnectFromBulb()
{
    if (!busAvailable())
    {
        emit errorOccurred(QString("%1: system bus not available").arg(redactedId()));
        return;
    }

    QDBusInterface device("org.bluez", m_devicePath, "org.bluez.Device1",
                          QDBusConnection::systemBus());
    device.setTimeout(30000);

    QDBusMessage reply = device.call("Disconnect");
    QString errorName = errorMessageName(reply);
    if (!errorName.isEmpty())
    {
        emit errorOccurred(QString("%1: Disconnect failed: %2").arg(redactedId(), errorName));
    }
}

bool HueBLEDevice::setColour(double x, double y, int brightness)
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
    frame.reserve(12);
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(b));                            // brightness [1,254]
    frame.append(QByteArray::fromHex("0404"));                     // COLOURXY command ID + length
    frame.append(static_cast<char>(x16 & 0xFF));                   // x low byte (LE)
    frame.append(static_cast<char>((x16 >> 8) & 0xFF));            // x high byte
    frame.append(static_cast<char>(y16 & 0xFF));                   // y low byte (LE)
    frame.append(static_cast<char>((y16 >> 8) & 0xFF));            // y high byte

    return writeCharacteristic(EFFECTS_UUID, frame);
}

// Colour temperature is a DIFFERENT mode from xy colour, not a colour value:
// the bulb reports 0xFFFF in the temperature field while in colour mode, and
// 0xFFFF,0xFFFF in the xy field while in white mode. Writing this frame moves
// the bulb into white mode. Command id 0x03 (length 2) replaces the 0x04
// (length 4) xy triple, so the frame is 10 bytes rather than 12.
bool HueBLEDevice::setTemperature(int mireds, int brightness)
{
    int t = qBound(153, mireds, 500);
    int b = qBound(1, brightness, 254);

    quint16 t16 = static_cast<quint16>(t);

    QByteArray frame;
    frame.reserve(10);
    frame.append(QByteArray::fromHex("0101"));                    // ONOFF command ID + length
    frame.append(static_cast<char>(0x01));                         // power on
    frame.append(QByteArray::fromHex("0201"));                     // BRIGHTNESS command ID + length
    frame.append(static_cast<char>(b));                            // brightness [1,254]
    frame.append(QByteArray::fromHex("0302"));                     // TEMPERATURE command ID + length
    frame.append(static_cast<char>(t16 & 0xFF));                   // mireds low byte (LE)
    frame.append(static_cast<char>((t16 >> 8) & 0xFF));            // mireds high byte

    return writeCharacteristic(EFFECTS_UUID, frame);
}

// The effects characteristic dispatches on payload length: this 18-byte frame
// (the 12-byte plain-colour frame plus an effect pair) is what selects
// "colour + effect" rather than the 12-byte plain-colour frame.
bool HueBLEDevice::setEffect(int effectId, int speed, double x, double y, int brightness)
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

    return writeCharacteristic(EFFECTS_UUID, frame);
}

bool HueBLEDevice::setPower(bool on)
{
    QByteArray frame;
    frame.append(static_cast<char>(on ? 0x01 : 0x00));

    return writeCharacteristic(POWER_UUID, frame);
}

// Writes `frame` to the characteristic with `uuid` under m_devicePath
// (write WITH response). Identifies the bulb by redactedId() in every
// error message. The header in section 1 is fixed and has no private
// method declarations, so this helper is declared here (in the .cpp)
// and used only from the two public write paths.
bool HueBLEDevice::writeCharacteristic(const QString& uuid, const QByteArray& frame)
{
    if (!busAvailable())
    {
        emit errorOccurred(QString("%1: system bus not available").arg(redactedId()));
        return false;
    }

    // Connect before snapshotting the object tree: on a cold BlueZ cache
    // (first write after a reboot, or after a re-bond) the GATT tree is not
    // exported until the link is up, and the lookup below would find nothing.
    bool isOn = isConnected();
    if (!isOn)
    {
        QDBusInterface device("org.bluez", m_devicePath, "org.bluez.Device1",
                              QDBusConnection::systemBus());
        device.setTimeout(30000);
        QDBusMessage reply = device.call("Connect");
        QString errorName = errorMessageName(reply);
        if (!errorName.isEmpty())
        {
            emit errorOccurred(QString("%1: Connect failed: %2").arg(redactedId(), errorName));
            return false;
        }
    }

    QMap<QDBusObjectPath, QMap<QString, QVariantMap>> objects;
    if (!fetchManagedObjects(&objects))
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

    QVariantMap options;
    options["type"] = QString("request");   // write WITH response — required
    QDBusInterface chr("org.bluez", charPath, "org.bluez.GattCharacteristic1",
                       QDBusConnection::systemBus());
    chr.setTimeout(20000);
    QDBusMessage reply = chr.call("WriteValue", QVariant::fromValue(frame), options);
    QString errorName = errorMessageName(reply);
    if (!errorName.isEmpty())
    {
        emit errorOccurred(QString("%1: WriteValue failed: %2").arg(redactedId(), errorName));
        return false;
    }

    return true;
}
