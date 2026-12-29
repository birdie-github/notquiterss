QT = core gui widgets network xml testlib
greaterThan(QT_MAJOR_VERSION, 5): QT += core5compat
CONFIG += console testcase c++17 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = feeddiscovery-test
SOURCES += test_feeddiscovery.cpp ../../src/feeds/feeddiscovery.cpp \
           ../../src/network/feedurl.cpp ../../src/feeds/update/feedxml.cpp
HEADERS += ../../src/feeds/feeddiscovery.h
INCLUDEPATH += ../../src
PKGCONFIG += libxml-2.0
