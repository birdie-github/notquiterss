QT = core gui widgets testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = wizardbackbutton-test
INCLUDEPATH += ../../src
SOURCES += test_wizardbackbutton.cpp
HEADERS += ../../src/widgets/wizardbackbutton.h
