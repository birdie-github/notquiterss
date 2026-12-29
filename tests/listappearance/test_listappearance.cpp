// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets/delegatewithoutfocus.h"
#include "widgets/listappearance.h"
#include <QPainter>
#include <QStandardItemModel>
#include <QTreeView>
#include <QtTest>

class ListAppearanceTest : public QObject
{
  Q_OBJECT
private slots:
  void initTestCase()
  {
    QApplication::setStyle("Fusion");
    qApp->setStyleSheet("#feedsView_::item, #newsView_::item {min-height: 20px;}");
  }

  void inheritedBrushes()
  {
    QTreeView view;
    view.setObjectName("newsView_");
    QPalette palette = qApp->palette();
    palette.setColor(QPalette::Active, QPalette::AlternateBase, QColor(0, 0, 0, 9));
    palette.setColor(QPalette::Inactive, QPalette::AlternateBase, QColor(255, 255, 255, 15));
    qApp->setPalette(palette);
    view.ensurePolished();
    ListAppearance colors;
    colors.background = "#112233";
    colors.apply(&view);
    for (auto group : {QPalette::Active, QPalette::Inactive})
      QCOMPARE(view.palette().brush(group, QPalette::AlternateBase),
               palette.brush(group, QPalette::AlternateBase));
    colors.alternate = "#0f224466";
    colors.apply(&view);
    QCOMPARE(view.palette().color(QPalette::AlternateBase), QColor(0x22, 0x44, 0x66, 15));
    colors.alternate = "#224466";
    colors.apply(&view);
    QCOMPARE(view.palette().color(QPalette::AlternateBase), QColor("#224466"));
    ListAppearance().apply(&view);
    QVERIFY(view.styleSheet().isEmpty());
    for (auto group : {QPalette::Active, QPalette::Inactive})
      QCOMPARE(view.palette().brush(group, QPalette::AlternateBase),
               palette.brush(group, QPalette::AlternateBase));
  }

  void selectedSemanticColors()
  {
    struct Probe : DelegateWithoutFocus {
      using DelegateWithoutFocus::DelegateWithoutFocus;
      using DelegateWithoutFocus::initStyleOption;
    } delegate(nullptr);
    QStandardItemModel model(1, 1);
    const QModelIndex index = model.index(0, 0);
    model.setData(index, QColor("#aa3300"), Qt::ForegroundRole);
    model.setData(index, QColor("#ffcc55"), Qt::BackgroundRole);
    QStyleOptionViewItem option;
    option.state = QStyle::State_HasFocus;
    delegate.initStyleOption(&option, index);
    QCOMPARE(option.palette.text().color(), QColor("#aa3300"));
    QCOMPARE(option.backgroundBrush.color(), QColor("#ffcc55"));
    option.palette = qApp->palette();
    option.state = QStyle::State_Selected;
    delegate.initStyleOption(&option, index);
    QCOMPARE(option.palette, qApp->palette());
    QCOMPARE(option.backgroundBrush.style(), Qt::NoBrush);
  }

  void hover()
  {
    QStandardItemModel model(4, 2);
    QTreeView view;
    view.setObjectName("newsView_");
    view.setModel(&model);
    view.setHeaderHidden(true);
    view.setAlternatingRowColors(true);
    view.setSelectionBehavior(QTreeView::SelectRows);
    view.setItemDelegate(new DelegateWithoutFocus(&view));
    const QColor label("#fa9933");
    model.setData(model.index(2, 0), label, Qt::BackgroundRole);
    ListAppearance colors;
    colors.background = "#ffffff";
    colors.alternate = "#eeeeee";
    colors.selectedBackground = "#123456";
    colors.tintHoveredRows = true;
    colors.apply(&view);
    view.show();
    view.setCurrentIndex(model.index(3, 0));
    QVERIFY(view.viewport()->testAttribute(Qt::WA_Hover));

    const auto hover = [&](int row, int column = 0) {
      const QPoint point = view.visualRect(model.index(row, column)).center();
      QTest::mouseMove(view.viewport(), point);
      const auto image = view.viewport()->grab().toImage();
      return image.pixelColor(point * image.devicePixelRatio());
    };
    const QColor regular = hover(0);
    QVERIFY(regular.red() < 255);
    QCOMPARE(hover(0, 1), regular);
    const QColor alternate = hover(1);
    QVERIFY(alternate.red() < 238);
    QVERIFY(alternate != regular);
    const QColor tintedLabel = hover(2);
    QVERIFY(tintedLabel != label && tintedLabel.red() > tintedLabel.green());
    QCOMPARE(hover(3), QColor("#123456"));

    // Dark and OLED put the darker stripe on opposite rows. Compare
    // against both resting backgrounds, not just the one under the mouse.
    for (bool oled : {false, true}) {
      colors.background = oled ? "#000000" : "#464546";
      colors.alternate = oled ? "#181818" : "#3a393a";
      colors.selectedBackground = oled ? "#242424" : "#262527";
      colors.apply(&view);
      const int brighter = qMax(qGray(QColor(colors.background).rgb()),
                                qGray(QColor(colors.alternate).rgb()));
      for (int row : {0, 1}) {
        const QColor tinted = hover(row);
        QVERIFY(qGray(tinted.rgb()) >= brighter + 15);
        QVERIFY(tinted.blue() - tinted.red() >= 20);
      }
      QCOMPARE(hover(3), QColor(colors.selectedBackground));
      view.setAlternatingRowColors(false);
      QVERIFY(qGray(hover(0).rgb()) >= qGray(QColor(colors.background).rgb()) + 15);
      view.setAlternatingRowColors(true);
    }
    colors.tintHoveredRows = false;
    colors.apply(&view);
    QCOMPARE(hover(2), label);
    QCOMPARE(hover(0), QColor(Qt::black));
  }

  void selection()
  {
    QStandardItemModel model(4, 2);
    QTreeView view;
    view.setObjectName("feedsView_");
    view.setLayoutDirection(Qt::LeftToRight);
    view.setModel(&model);
    view.setItemDelegate(new FeedTreeDelegate(&view));
    view.setSelectionMode(QAbstractItemView::ExtendedSelection);
    view.setSelectionBehavior(QAbstractItemView::SelectRows);
    view.setAlternatingRowColors(true);
    view.setHeaderHidden(true);
    view.resize(300, 200);
    ListAppearance colors;
    colors.background = "#eeeeee";
    colors.alternate = "#cccccc";
    colors.selectedText = "#ffffff";
    colors.selectedBackground = "#123456";
    colors.apply(&view);
    view.show();
    auto *selection = view.selectionModel();
    for (int row : {0, 2}) {
      model.setData(model.index(row, 0), QColor("#884422"), Qt::BackgroundRole);
      selection->select(model.index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    selection->setCurrentIndex(model.index(1, 0), QItemSelectionModel::NoUpdate);
    QTest::mouseMove(view.viewport(), view.visualRect(model.index(0, 0)).center());
    const auto sample = [&](int row, int x) {
      const int y = view.visualRect(model.index(row, 0)).center().y();
      const auto image = view.viewport()->grab().toImage();
      return image.pixelColor(QPoint(x, y) * image.devicePixelRatio());
    };
    for (int row : {0, 2}) {
      for (int x : {5, 60, 160}) // indentation and both cells
        QCOMPARE(sample(row, x), QColor("#123456"));
    }
    QCOMPARE(sample(1, 60), QColor("#cccccc"));
    colors.selectedBackground.clear();
    colors.selectedText.clear();
    colors.forceSelection = true;
    colors.apply(&view);
    QCOMPARE(sample(0, 60), qApp->palette().highlight().color());
    QPalette next = qApp->palette();
    next.setColor(QPalette::Highlight, QColor("#336699"));
    qApp->setPalette(next);
    colors.apply(&view);
    QCOMPARE(sample(0, 60), next.highlight().color());
    next.setColor(QPalette::Inactive, QPalette::Highlight, QColor("#557799"));
    qApp->setPalette(next);
    colors.apply(&view);
    for (bool active : {true, false}) {
      QStyleOptionViewItem option;
      option.initFrom(&view);
      option.widget = &view;
      option.rect = QRect(0, 0, 100, 24);
      option.state |= QStyle::State_Selected | QStyle::State_MouseOver;
      option.state.setFlag(QStyle::State_Active, active);
      QImage image(option.rect.size(), QImage::Format_RGB32);
      image.fill(Qt::black);
      QPainter painter(&image);
      view.itemDelegate()->paint(&painter, option, model.index(0, 0));
      painter.end();
      QCOMPARE(image.pixelColor(50, 12), next.color(active ? QPalette::Active : QPalette::Inactive,
                                                   QPalette::Highlight));
    }
    selection->clearSelection();
    QCOMPARE(sample(2, 60), QColor("#884422"));
    view.setAlternatingRowColors(false);
    QCOMPARE(sample(1, 60), QColor("#eeeeee"));
  }
};

QTEST_MAIN(ListAppearanceTest)
#include "test_listappearance.moc"
