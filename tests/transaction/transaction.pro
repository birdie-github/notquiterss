QT = core sql testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = transaction-test
SOURCES += test_transaction.cpp
INCLUDEPATH += ../../src
