// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QString>
#include <QByteArray>
#include <QList>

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
    explicit HueBLEDevice(const DevicePath& devicePath, QObject* parent = nullptr);
    ~HueBLEDevice() override;

    // Paired devices that advertise the Hue identifier 0000fe0f-0000-1000-8000-00805f9b34fb
    static QList<HueBulbInfo> discoverPairedBulbs();

    QString name() const;            // cached bulb name, safe to log
    QString redactedId() const;      // e.g. "bulb-4f2a" — SAFE, use this in every message
    bool    isConnected() const;     // reads org.bluez.Device1.Connected

    bool connectToBulb();            // blocking; true on success
    void disconnectFromBulb();

    // brightness 1..254; x,y are CIE 1931 in 0.0..1.0
    bool setColour(double x, double y, int brightness);
    bool setTemperature(int mireds, int brightness);
    // effectId is a firmware effect byte (0x01..0x11); speed and brightness are 1..254
    bool setEffect(int effectId, int speed, double x, double y, int brightness);
    bool setPower(bool on);

signals:
    void errorOccurred(const QString& redactedMessage);

private:
    // Writes `frame` to the characteristic with `uuid` under m_devicePath,
    // write WITH response. Errors are reported via errorOccurred() using
    // redactedId() only.
    bool writeCharacteristic(const QString& uuid, const QByteArray& frame);

    QString m_devicePath;
    QString m_name;
    QString m_redactedId;
};
