QT = core sql testlib
CONFIG += console testcase c++17 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = pendingdatabase-test
PKGCONFIG += sqlite3
INCLUDEPATH += ../../src
SOURCES += test_pendingdatabase.cpp ../../src/database/pendingdatabase.cpp
SOURCES += ../../src/feeds/feeddeletion.cpp ../../src/feeds/feedcounters.cpp
isEmpty(PYTHON): PYTHON = python3
!system($$shell_quote($$PYTHON) $$shell_quote($$PWD/../../scripts/generate-project.py) --source $$shell_quote($$PWD/../..) --output $$shell_quote($$OUT_PWD/generated)): error("Project metadata generation failed")
INCLUDEPATH += $$OUT_PWD/generated
