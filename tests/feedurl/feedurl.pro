QT = core gui widgets network sql xml testlib
equals(QT_MAJOR_VERSION, 6): QT += core5compat
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = feedurl-test
SOURCES += test_feedurl.cpp ../../src/network/feedurl.cpp ../../src/feeds/opml/opmlinput.cpp \
           ../../src/feeds/update/feedxml.cpp
INCLUDEPATH += ../../src
