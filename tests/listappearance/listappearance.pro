QT = widgets testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = listappearance-test
INCLUDEPATH += ../../src
SOURCES += test_listappearance.cpp \
           ../../src/widgets/appicon.cpp \
           ../../src/widgets/listappearance.cpp \
           ../../src/widgets/delegatewithoutfocus.cpp
