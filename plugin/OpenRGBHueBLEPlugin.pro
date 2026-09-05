QT          += core gui widgets dbus
TEMPLATE     = lib
CONFIG      += plugin silent c++17
TARGET       = OpenRGBHueBLEPlugin
INCLUDEPATH += OpenRGB/ OpenRGB/RGBController OpenRGB/dependencies/json OpenRGB/i2c_smbus
HEADERS     += src/HueBLEDevice.h src/HueColour.h src/OpenRGBHueBLEPlugin.h src/RGBController_HueStub.h src/RGBController_HueBLE.h
SOURCES     += src/HueBLEDevice.cpp src/HueColour.cpp src/OpenRGBHueBLEPlugin.cpp src/RGBController_HueStub.cpp src/RGBController_HueBLE.cpp \
               OpenRGB/RGBController/RGBController.cpp
