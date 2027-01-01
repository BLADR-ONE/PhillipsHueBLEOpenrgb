// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QString>
#include <QByteArray>
#include <QList>
#include <QDBusMessage>
#include <QVariant>
#include <QDBusObjectPath>
#include <QMap>
#include <atomic>

// Wraps a BlueZ device object path, which embeds the bulb's Bluetooth
// address. It deliberately has no implicit conversion to QString and no
// QDebug streaming operator, so printing or logging one fails to compile
// rather than leaking an address at runtime. Call value() only when
// handing the path to D-Bus.
class DevicePath
{
public:
    DevicePath() = default;
    explicit DevicePath(const QString& path) : m_path(path) {}

    const QString& value() const { return m_path; }
    bool isEmpty() const { return m_path.isEmpty(); }

private:
    QString m_path;
};

struct HueBulbInfo
{
    DevicePath path;   // BlueZ device object path — CONTAINS AN ADDRESS; the type makes printing it a compile error
    QString name;   // human-readable bulb name, safe to log
};

class HueBLEDevice : public QObject
{
    Q_OBJECT
public:
    explicit HueBLEDevice(const HueBulbInfo& bulb, QObject* parent = nullptr);
    ~HueBLEDevice() override;

    // Paired devices that advertise the Hue identifier 0000fe0f-0000-1000-8000-00805f9b34fb
    static bool discoverPairedBulbs(QList<HueBulbInfo>* bulbs, const std::atomic<bool>& stop, int limit_ms = 2000);
    static QString redactedId(const DevicePath& path);

    QString name() const;            // cached bulb name, safe to log
    QString redactedId() const;      // e.g. "bulb-4f2a" — SAFE, use this in every message
    bool    isConnected(const std::atomic<bool>& stop);     // reads org.bluez.Device1.Connected

    bool connectToBulb(const std::atomic<bool>& stop);            // blocking; true on success
    void disconnectFromBulb();

    // brightness 1..254; x,y are CIE 1931 in 0.0..1.0
    bool setColour(double x, double y, int brightness, int fade_ds, const std::atomic<bool>& stop, bool confirm);
    bool setTemperature(int mireds, int brightness, int fade_ds, const std::atomic<bool>& stop);
    // effectId is a firmware effect byte (0x01..0x11); speed and brightness are 1..254
    bool setEffect(int effectId, int speed, double x, double y, int brightness, const std::atomic<bool>& stop);
    // The same effects on white light; mireds 153 (cool)..500 (warm)
    bool setWhiteEffect(int effectId, int speed, int mireds, int brightness, const std::atomic<bool>& stop);
    bool setPower(bool on, const std::atomic<bool>& stop, bool confirm);

signals:
    void errorOccurred(const QString& redactedMessage);

private:
    // Writes `frame` to the characteristic with `uuid` under m_devicePath,
    // with or without a response. Errors are reported via errorOccurred() using
    // redactedId() only.
    bool writeCharacteristic(const QString& uuid, const QByteArray& frame, const std::atomic<bool>& stop, bool confirm = true);
    static QDBusMessage call(const QDBusMessage& msg, int limit_ms, const std::atomic<bool>& stop);
    static bool wait(int ms, const std::atomic<bool>& stop);
    static QVariant getProperty(const QString& path, const QString& interfaceName, const QString& propertyName, const std::atomic<bool>& stop, int limit_ms = 2000);
    static bool fetchManagedObjects(QMap<QDBusObjectPath, QMap<QString, QVariantMap>>* objects, const std::atomic<bool>& stop, int limit_ms = 2000);

    QString m_devicePath;
    QString m_name;
    QString m_redactedId;
    QString m_characteristicPath;
    bool m_shouldDisconnect = false;
};
