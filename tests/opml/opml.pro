QT = core gui widgets sql testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = opml-test
INCLUDEPATH += ../../src
HEADERS += ../../src/feeds/feedsmodel.h ../../src/feeds/feedsproxymodel.h
SOURCES += test_opml.cpp ../../src/feeds/opml/opmlexporter.cpp \
           ../../src/feeds/feedsmodel.cpp ../../src/feeds/feedsproxymodel.cpp \
           ../../src/feeds/feedhealth.cpp ../../src/feeds/update/feeddate.cpp \
           ../../src/widgets/appicon.cpp
