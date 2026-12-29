QT = core sql testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = newsretention-test
SOURCES += test_newsretention.cpp
INCLUDEPATH += ../../src
