# Build without installing Qt5 development packages:
#   make            (uses the extracted Qt5 dev tree in /tmp/qt5root)
#   make QT_ROOT=/usr   (when qtbase5-dev is installed system wide)
QT_ROOT ?= /tmp/qt5root/usr
QT_INC := $(QT_ROOT)/include/x86_64-linux-gnu/qt5
QT_LIBDIR := $(QT_ROOT)/lib/x86_64-linux-gnu
SVG_INC ?= /tmp/svgroot/usr/include/x86_64-linux-gnu/qt5
MOC ?= $(QT_ROOT)/lib/qt5/bin/moc
RCC ?= $(QT_ROOT)/lib/qt5/bin/rcc
CXX ?= g++
CXXFLAGS ?= -O2 -std=c++11 -fPIC -Wall -I$(QT_INC) -I$(SVG_INC) -I$(QT_INC)/QtCore -I$(QT_INC)/QtGui -I$(QT_INC)/QtWidgets -I$(SVG_INC)/QtSvg -Isrc
LDFLAGS ?= /usr/lib/x86_64-linux-gnu/libQt5Widgets.so.5 /usr/lib/x86_64-linux-gnu/libQt5Gui.so.5 /usr/lib/x86_64-linux-gnu/libQt5Svg.so.5 /usr/lib/x86_64-linux-gnu/libQt5Core.so.5

BUILD := build
MOC_HDRS := src/flasher.h src/mainwindow.h
MOC_SRCS := $(patsubst src/%.h,$(BUILD)/moc_%.cpp,$(MOC_HDRS))
OBJECTS := $(BUILD)/main.o $(BUILD)/mainwindow.o $(BUILD)/flasher.o \
           $(BUILD)/rkimage.o $(BUILD)/rkusb.o $(BUILD)/qrc_resources.o \
           $(MOC_SRCS:.cpp=.o)

all: FactoryTool

FactoryTool: $(OBJECTS)
	$(CXX) -o $@ $(OBJECTS) $(LDFLAGS)

$(BUILD)/moc_%.cpp: src/%.h | $(BUILD)
	$(MOC) $< -o $@

$(BUILD)/%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: $(BUILD)/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/qrc_resources.cpp: FactoryTool.qrc $(wildcard vectors/*.svg) | $(BUILD)
	$(RCC) -name resources $< -o $@

clean:
	rm -rf $(BUILD) FactoryTool

.SECONDARY: $(MOC_SRCS) $(BUILD)/qrc_resources.cpp
.PHONY: all clean
