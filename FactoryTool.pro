# Qt5 project file. Build with: qmake && make
QT += core gui widgets svg
TARGET = FactoryTool
TEMPLATE = app
CONFIG += c++11 release
QMAKE_CXXFLAGS += -fPIC
INCLUDEPATH += src
SOURCES += src/main.cpp \
           src/mainwindow.cpp \
           src/flasher.cpp \
           src/rkimage.cpp \
           src/rkusb.cpp
HEADERS += src/mainwindow.h \
           src/flasher.h \
           src/rkimage.h \
           src/rkusb.h
RESOURCES += FactoryTool.qrc
