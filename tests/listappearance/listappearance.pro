QT = widgets testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = listappearance-test
INCLUDEPATH += ../../src
HEADERS += ../../src/preferences/pages/languagefontspage.h
SOURCES += ../../src/preferences/languagechoices.cpp \
           ../../src/preferences/pages/languagefontspage.cpp \
           test_listappearance.cpp \
           ../../src/widgets/appicon.cpp \
           ../../src/widgets/listappearance.cpp \
           ../../src/widgets/delegatewithoutfocus.cpp
