QT = core sql testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = feeddeletion-test
SOURCES += test_feeddeletion.cpp ../../src/feeds/feeddeletion.cpp ../../src/feeds/feedcounters.cpp
SOURCES += ../../src/feeds/feedmove.cpp
INCLUDEPATH += ../../src
