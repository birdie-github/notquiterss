QT = core gui testlib
CONFIG += console testcase c++17 link_pkgconfig
CONFIG -= app_bundle
PKGCONFIG += libxml-2.0
TEMPLATE = app
TARGET = articlecontent-test
isEmpty(PYTHON): PYTHON = python3
!system($$shell_quote($$PYTHON) $$shell_quote($$PWD/../../scripts/generate-project.py) --source $$shell_quote($$PWD/../..) --output $$shell_quote($$OUT_PWD/generated)): error("Project metadata generation failed")
INCLUDEPATH += ../../src $$OUT_PWD/generated
SOURCES += test_articlecontent.cpp ../../src/articles/rendering/articlecontent.cpp ../../src/sharing/shareservice.cpp
SOURCES += ../../src/common/common.cpp
